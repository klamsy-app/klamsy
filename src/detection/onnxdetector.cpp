#include "onnxdetector.h"
#include "detectionselect.h"
#include "modelpack.h"

#include <onnxruntime_cxx_api.h>

#include <QScopeGuard>
#include <QElapsedTimer>
#include <QFile>
#include <QMutex>
#include <QRegularExpression>
#include <QtDebug>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace {

using Config = DetectorConfig;

constexpr int colorChannels = Config::colorChannels;

// Every input is one image: [batch, ...] with a batch of batchSize
constexpr int64_t batchSize = 1;
constexpr size_t batchAxis = 0;
constexpr size_t inputRank = 4;
// Without "tensor" settings, the model's first input and first output are used
constexpr size_t firstInput = 0;
constexpr size_t firstOutput = 0;
// Positions of the input tensor's axes
struct Axes {
    size_t channels, height, width;
};
constexpr Axes nchwAxes{1, 2, 3};
constexpr Axes nhwcAxes{3, 1, 2};

// Output tensors are [batch, rows, values]
constexpr size_t outputRank = 3;
namespace outputAxis {
enum : size_t { batch, rows, values };
}

// A box as centre x, centre y, width, height (Yolo and Detr decoders)
namespace centreBox {
enum : int { x, y, width, height, count };
}
// Yolo with objectness: the column right after the box
constexpr int objectnessColumn = centreBox::count;
// Byte order of a QImage::Format_RGB888 pixel
namespace rgb888 {
enum : int { red, green, blue };
}
// Bilinear sampling at half-pixel centres: pixel i covers [i, i + 1), its centre is i + pixelCentre
constexpr float pixelCentre = 0.5f;
// A row of a Final decoder's output: corners, score, class
namespace finalRow {
enum : int { box0, box1, box2, box3, score, classIndex, count };
}

// Model::backgroundSlot when every logit slot is a class
constexpr int noBackground = -1;
// A classValues entry for an index that "names" leaves out; the index itself is reported
constexpr int noClassValue = -1;
// A score above this is not a confidence: the output is not in the layout the decoder expects
constexpr float scoreCeiling = 1.0001f;

using Detection = DetectorBox;

struct {
    QMutex mutex;
    float iouOverride = -1.f; // <0: use the pack's postprocess.iou
} nmsSettings;

struct Model {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "klamsy"};
    std::unique_ptr<Ort::Session> session;
    Config config;
    std::string inputName;
    std::string boxesName;
    std::string logitsName; // Detr only
    // The input size actually used: the model's own when fixed, else the pack's
    int inputWidth = 0;
    int inputHeight = 0;
    int backgroundSlot = noBackground;
    std::vector<int> classValues; // model class index -> value of the "names" metadata entry, or noClassValue
};

// loaded.mutex is held for a whole model load or inference. setPackDir() only takes selected.mutex,
// so it never waits for one; the next use under loaded.mutex sees the new generation and reloads.
struct LoadedModel {
    QMutex mutex;
    std::unique_ptr<Model> model;
    std::map<QString, std::unique_ptr<Model>> others; // recognizeWith(), by pack folder
    quint64 generation = 0; // selected.generation that model belongs to
    QString lastError;
} loaded;

struct SelectedPack {
    QMutex mutex;
    QString dir; // empty: ModelPack::defaultDir()
    quint64 generation = 0;
} selected;

void fail(const QString &error)
{
    loaded.lastError = error;
    qWarning() << "OnnxDetector:" << error;
}

Axes axesOf(Config::Layout layout)
{
    return layout == Config::Layout::Nhwc ? nhwcAxes : nchwAxes;
}

// "names" metadata looks like {0: '12', 1: '3', ...}; the app stores the value as the class id.
// A model whose names are not numbers ({0: 'person', ...}), or that has no names, reports the
// output index instead.
std::vector<int> parseClassValues(const QString &names)
{
    std::vector<int> values;
    static const QRegularExpression entry(QStringLiteral("(?<index>\\d+)\\s*:\\s*'(?<value>[^']*)'"));
    auto it = entry.globalMatch(names);
    while (it.hasNext()) {
        const auto m = it.next();
        bool indexOk = false;
        const int index = m.captured(u"index").toInt(&indexOk);
        if (!indexOk || index >= DetectorConfig::maxClassIndex)
            continue;
        if (index >= int(values.size()))
            values.resize(index + 1, noClassValue);
        bool ok = false;
        const int value = m.captured(u"value").toInt(&ok);
        values[index] = ok && value >= 0 ? value : index;
    }
    return values;
}

// Where the photo sits in the input tensor, to map boxes back onto the photo
struct Placement {
    int left = 0, top = 0;    // offset of the photo in the input, in input pixels
    int width = 0, height = 0; // size of the photo in the input
    float photoWidth = 0, photoHeight = 0;
    bool stretched = true;

    // Input pixels -> photo pixels
    float toPhotoX(float v) const { return (v - left) * (photoWidth / width); }
    float toPhotoY(float v) const { return (v - top) * (photoHeight / height); }
    float toPhotoWidth(float v) const { return v * (photoWidth / width); }
    float toPhotoHeight(float v) const { return v * (photoHeight / height); }
    // Fractions of the input -> photo pixels. A stretched photo fills the input, so a fraction
    // of the input is the same fraction of the photo.
    float fractionToPhotoX(float f, int inputWidth) const { return stretched ? f * photoWidth : toPhotoX(f * inputWidth); }
    float fractionToPhotoY(float f, int inputHeight) const { return stretched ? f * photoHeight : toPhotoY(f * inputHeight); }
};

Placement placePhoto(const QImage &image, const Model &model)
{
    Placement p;
    p.photoWidth = float(image.width());
    p.photoHeight = float(image.height());
    p.width = model.inputWidth;
    p.height = model.inputHeight;
    if (model.config.input.resize == Config::Resize::Letterbox) {
        const double ratio = std::min(double(model.inputWidth) / image.width(), double(model.inputHeight) / image.height());
        p.width = std::clamp(int(std::lround(image.width() * ratio)), 1, model.inputWidth);
        p.height = std::clamp(int(std::lround(image.height() * ratio)), 1, model.inputHeight);
        p.left = (model.inputWidth - p.width) / 2;
        p.top = (model.inputHeight - p.height) / 2;
        p.stretched = false;
    }
    return p;
}

// Writes normalised colour values into the input tensor
class InputWriter
{
public:
    InputWriter(const Model &model, float *data) : m_data(data), m_input(model.config.input)
    {
        const Axes axes = axesOf(m_input.layout);
        std::array<size_t, inputRank> dims{};
        dims[batchAxis] = size_t(batchSize);
        dims[axes.channels] = colorChannels;
        dims[axes.height] = size_t(model.inputHeight);
        dims[axes.width] = size_t(model.inputWidth);
        // Row-major strides of [batch, a, b, c]
        std::array<size_t, inputRank> strides{};
        size_t stride = 1;
        for (size_t axis = inputRank; axis-- > 0;) {
            strides[axis] = stride;
            stride *= dims[axis];
        }
        m_channelStride = strides[axes.channels];
        m_rowStride = strides[axes.height];
        m_columnStride = strides[axes.width];
        for (int c = 0; c < colorChannels; ++c)
            m_slot[c] = m_input.channels == Config::ChannelOrder::Bgr ? colorChannels - 1 - c : c; // BGR reverses RGB
    }

    // r, g, b in 0..pixelRange
    void set(int x, int y, float r, float g, float b)
    {
        const size_t at = size_t(y) * m_rowStride + size_t(x) * m_columnStride;
        const std::array<float, colorChannels> rgb{r, g, b};
        for (int c = 0; c < colorChannels; ++c) {
            const int slot = m_slot[c];
            m_data[at + size_t(slot) * m_channelStride] = (rgb[c] / Config::pixelRange - m_input.mean[slot]) / m_input.std[slot];
        }
    }

private:
    float *m_data;
    const Config::Input &m_input;
    size_t m_channelStride = 0, m_rowStride = 0, m_columnStride = 0;
    std::array<int, colorChannels> m_slot{}; // tensor channel of red, green, blue
};

// Bilinear resize without antialiasing, sampling at half-pixel centres like torchvision's
// resize(antialias=False). False when the image cannot be read.
bool resizeBilinearHalfPixel(const QImage &image, const Placement &p, InputWriter &out)
{
    struct Tap {
        int i0, i1;
        float f;
    };
    const auto taps = [](int outSize, int inSize) {
        std::vector<Tap> t(outSize);
        const float scale = float(inSize) / outSize;
        for (int o = 0; o < outSize; ++o) {
            const float s = std::max((o + pixelCentre) * scale - pixelCentre, 0.f);
            const int i0 = std::min(int(s), inSize - 1);
            t[o] = {i0, std::min(i0 + 1, inSize - 1), s - i0};
        }
        return t;
    };
    // Camera photos are usually RGB32 already, so this does not copy them.
    const QImage rgb = image.format() == QImage::Format_RGB32 || image.format() == QImage::Format_ARGB32
                           ? image : image.convertToFormat(QImage::Format_RGB32);
    if (rgb.isNull())
        return false;
    const std::vector<Tap> xs = taps(p.width, rgb.width());
    const std::vector<Tap> ys = taps(p.height, rgb.height());
    for (int y = 0; y < p.height; ++y) {
        const auto *top = reinterpret_cast<const QRgb *>(rgb.constScanLine(ys[y].i0));
        const auto *bottom = reinterpret_cast<const QRgb *>(rgb.constScanLine(ys[y].i1));
        const float fy = ys[y].f;
        for (int x = 0; x < p.width; ++x) {
            const QRgb p00 = top[xs[x].i0], p01 = top[xs[x].i1];
            const QRgb p10 = bottom[xs[x].i0], p11 = bottom[xs[x].i1];
            const float fx = xs[x].f;
            const auto mix = [&](int (*channel)(QRgb)) {
                return (1 - fy) * ((1 - fx) * channel(p00) + fx * channel(p01))
                       + fy * ((1 - fx) * channel(p10) + fx * channel(p11));
            };
            out.set(p.left + x, p.top + y, mix(qRed), mix(qGreen), mix(qBlue));
        }
    }
    return true;
}

// Qt's smooth scaling. False when the image cannot be read.
bool resizeSmooth(const QImage &image, const Placement &p, InputWriter &out)
{
    const QImage scaled = image.scaled(p.width, p.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGB888);
    if (scaled.isNull())
        return false;
    for (int y = 0; y < p.height; ++y) {
        const uchar *line = scaled.constScanLine(y);
        for (int x = 0; x < p.width; ++x) {
            const uchar *pixel = line + size_t(x) * colorChannels;
            out.set(p.left + x, p.top + y, pixel[rgb888::red], pixel[rgb888::green], pixel[rgb888::blue]);
        }
    }
    return true;
}

// Fills `input` with the photo as the model expects it. False when the image cannot be read.
bool fillInput(const QImage &image, const Model &model, const Placement &placement, std::vector<float> *input)
{
    InputWriter out(model, input->data());
    const Config::Input &config = model.config.input;
    if (!placement.stretched) {
        for (int y = 0; y < model.inputHeight; ++y)
            for (int x = 0; x < model.inputWidth; ++x)
                out.set(x, y, config.padValue, config.padValue, config.padValue);
    }
    return config.interpolation == Config::Interpolation::BilinearHalfPixel ? resizeBilinearHalfPixel(image, placement, out)
                                                                             : resizeSmooth(image, placement, out);
}

bool isFloat(const Ort::TypeInfo &info)
{
    return info.GetTensorTypeAndShapeInfo().GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
}

std::vector<int64_t> shapeOf(const Ort::TypeInfo &info)
{
    return info.GetTensorTypeAndShapeInfo().GetShape();
}

std::optional<size_t> outputIndex(Ort::Session &session, const std::string &name)
{
    Ort::AllocatorWithDefaultOptions allocator;
    for (size_t i = 0; i < session.GetOutputCount(); ++i) {
        if (session.GetOutputNameAllocated(i, allocator).get() == name)
            return i;
    }
    return std::nullopt;
}

// Requires loaded.mutex to be held.
std::unique_ptr<Model> loadModel(const QString &packDir)
{
    const QString dir = packDir.isEmpty() ? ModelPack::defaultDir() : packDir;
    QString error;
    const std::optional<ModelPack> pack = ModelPack::load(dir, &error);
    if (!pack) {
        fail(error);
        return nullptr;
    }
    if (pack->cloud) {
        fail(QStringLiteral("the pack's model runs on %1, not on the device").arg(pack->cloud->host()));
        return nullptr;
    }
    QFile file(pack->modelPath);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(QStringLiteral("cannot open %1: %2").arg(file.fileName(), file.errorString()));
        return nullptr;
    }
    const QByteArray bytes = file.readAll();

    auto model = std::make_unique<Model>();
    model->config = pack->detector;
    const Config &config = model->config;
    Ort::SessionOptions options;
    model->session = std::make_unique<Ort::Session>(model->env, bytes.constData(), size_t(bytes.size()), options);
    Ort::Session &session = *model->session;
    Ort::AllocatorWithDefaultOptions allocator;

    // Input: the photo is the only thing the app feeds the model
    if (session.GetInputCount() != 1) {
        fail(QStringLiteral("the model has %1 inputs; the app feeds one, the photo").arg(session.GetInputCount()));
        return nullptr;
    }
    size_t inputIndex = firstInput;
    if (!config.input.tensor.isEmpty()) {
        const std::string wanted = config.input.tensor.toStdString();
        for (inputIndex = 0; inputIndex < session.GetInputCount(); ++inputIndex) {
            if (session.GetInputNameAllocated(inputIndex, allocator).get() == wanted)
                break;
        }
        if (inputIndex == session.GetInputCount()) {
            fail(QStringLiteral("the model has no input \"%1\"").arg(config.input.tensor));
            return nullptr;
        }
    }
    model->inputName = session.GetInputNameAllocated(inputIndex, allocator).get();
    const Ort::TypeInfo inputType = session.GetInputTypeInfo(inputIndex); // owns what inputInfo points to
    const auto inputInfo = inputType.GetTensorTypeAndShapeInfo();
    const auto inputShape = inputInfo.GetShape();
    const Axes axes = axesOf(config.input.layout);
    if (inputInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || inputShape.size() != inputRank
        || (inputShape[axes.channels] > 0 && inputShape[axes.channels] != colorChannels)) {
        fail(QStringLiteral("the model input must be a float tensor with %1 colour channels, laid out as input.layout says")
                 .arg(colorChannels));
        return nullptr;
    }
    model->inputWidth = config.input.width;
    model->inputHeight = config.input.height;
    // A fixed model input dimension wins over the manifest's, each on its own
    const int64_t fixedHeight = inputShape[axes.height], fixedWidth = inputShape[axes.width];
    if ((fixedHeight > 0 && fixedHeight != model->inputHeight) || (fixedWidth > 0 && fixedWidth != model->inputWidth))
        qWarning() << "OnnxDetector: the model input is" << fixedWidth << "x" << fixedHeight
                   << ", not the manifest's" << model->inputWidth << "x" << model->inputHeight;
    if (fixedHeight > 0)
        model->inputHeight = int(fixedHeight);
    if (fixedWidth > 0)
        model->inputWidth = int(fixedWidth);

    // Outputs
    if (config.output.boxes.isEmpty()) {
        model->boxesName = session.GetOutputNameAllocated(firstOutput, allocator).get();
    } else {
        model->boxesName = config.output.boxes.toStdString();
    }
    const std::optional<size_t> boxesIndex = outputIndex(session, model->boxesName);
    if (!boxesIndex) {
        fail(QStringLiteral("the model has no output \"%1\"").arg(config.output.boxes));
        return nullptr;
    }
    const auto boxShape = shapeOf(session.GetOutputTypeInfo(*boxesIndex));
    if (boxShape.size() != outputRank || !isFloat(session.GetOutputTypeInfo(*boxesIndex))) {
        fail(QStringLiteral("the output \"%1\" must be a float tensor with %2 dimensions")
                 .arg(QString::fromStdString(model->boxesName)).arg(outputRank));
        return nullptr;
    }

    if (config.output.decoder == Config::Decoder::Detr) {
        model->logitsName = config.output.logits.toStdString();
        const std::optional<size_t> logitsIndex = outputIndex(session, model->logitsName);
        const auto logitShape = logitsIndex ? shapeOf(session.GetOutputTypeInfo(*logitsIndex)) : std::vector<int64_t>{};
        // Expected: boxes [1, queries, 4] and logits [1, queries, classes]
        if (logitShape.size() != outputRank || !isFloat(session.GetOutputTypeInfo(*logitsIndex))
            || boxShape[outputAxis::values] != centreBox::count
            || (boxShape[outputAxis::rows] > 0 && logitShape[outputAxis::rows] > 0
                && boxShape[outputAxis::rows] != logitShape[outputAxis::rows])) {
            fail(QStringLiteral("a \"detr\" model needs the outputs \"%1\" [1, queries, %2] and \"%3\" [1, queries, classes]")
                     .arg(config.output.boxes).arg(centreBox::count).arg(config.output.logits));
            return nullptr;
        }
        if (config.output.backgroundClass) {
            const int64_t classes = logitShape[outputAxis::values];
            const int background = *config.output.backgroundClass;
            const int64_t slot = background < 0 ? classes + background : background;
            if (classes <= 0 || slot < 0 || slot >= classes) {
                fail(QStringLiteral("backgroundClass %1 is not a logit slot of this model (it has %2)")
                         .arg(background)
                         .arg(classes > 0 ? QString::number(classes) : QStringLiteral("a dynamic number")));
                return nullptr;
            }
            model->backgroundSlot = int(slot);
        }
    } else if (config.output.decoder == Config::Decoder::Final) {
        if (boxShape[outputAxis::values] > 0 && boxShape[outputAxis::values] < finalRow::count) {
            fail(QStringLiteral("a \"final\" model's output needs %1 values per box: x1, y1, x2, y2, score, class")
                     .arg(finalRow::count));
            return nullptr;
        }
    }

    const Ort::ModelMetadata metadata = session.GetModelMetadata();
    if (auto names = metadata.LookupCustomMetadataMapAllocated("names", allocator))
        model->classValues = parseClassValues(QString::fromUtf8(names.get()));

    return model;
}

int classValueOf(const Model &model, int index)
{
    return index >= 0 && index < int(model.classValues.size()) && model.classValues[index] != noClassValue
               ? model.classValues[index] : index;
}

// A box from corners in photo pixels, clamped to the photo
Detection fromCorners(float left, float top, float right, float bottom, const Placement &p, float score, int classValue,
                      int classIndex)
{
    left = std::clamp(left, 0.f, p.photoWidth);
    right = std::clamp(right, 0.f, p.photoWidth);
    top = std::clamp(top, 0.f, p.photoHeight);
    bottom = std::clamp(bottom, 0.f, p.photoHeight);
    return {(left + right) / 2, (top + bottom) / 2, right - left, bottom - top, score, classValue, classIndex};
}

// A box from its centre and size in photo pixels; one that reaches past the photo (into a
// letterbox's padding, say) is clamped to it
Detection fromCentre(float x, float y, float width, float height, const Placement &p, float score, int classValue,
                     int classIndex)
{
    const bool inside = x - width / 2 >= 0 && y - height / 2 >= 0 && x + width / 2 <= p.photoWidth
                        && y + height / 2 <= p.photoHeight;
    if (inside)
        return {x, y, width, height, score, classValue, classIndex};
    return fromCorners(x - width / 2, y - height / 2, x + width / 2, y + height / 2, p, score, classValue, classIndex);
}

struct Decoded {
    std::vector<Detection> candidates;
    size_t rows = 0; // boxes or queries the model output
    QString error;
};

// Yolo: one row per box of centre x, y, width, height in input pixels, [objectness,] class
// scores. Keeps a box whose best score is at or above the confidence threshold.
Decoded decodeYolo(const Model &model, Ort::Value &output, const Placement &p)
{
    Decoded result;
    const Config::Output &config = model.config.output;
    const auto shape = output.GetTensorTypeAndShapeInfo().GetShape();
    const int64_t attributes = shape[config.attributesFirst ? outputAxis::rows : outputAxis::values];
    const int64_t boxes = shape[config.attributesFirst ? outputAxis::values : outputAxis::rows];
    const int firstScore = config.objectness ? objectnessColumn + 1 : centreBox::count;
    if (attributes <= firstScore || boxes < 0) {
        result.error = QStringLiteral("the \"yolo\" output has %1 values per box; it needs at least %2")
                           .arg(attributes).arg(firstScore + 1);
        return result;
    }
    result.rows = size_t(boxes);
    const float *out = output.GetTensorData<float>();
    const auto at = [&](int64_t attribute, int64_t box) {
        return config.attributesFirst ? out[size_t(attribute) * size_t(boxes) + size_t(box)]
                                      : out[size_t(box) * size_t(attributes) + size_t(attribute)];
    };
    const float threshold = model.config.postprocess.confidence;
    for (int64_t b = 0; b < boxes; ++b) {
        int bestClass = -1;
        float bestScore = 0.f;
        for (int64_t c = firstScore; c < attributes; ++c) {
            const float score = at(c, b);
            if (score > bestScore) {
                bestScore = score;
                bestClass = int(c - firstScore);
            }
        }
        if (config.objectness)
            bestScore *= at(objectnessColumn, b);
        if (!(bestScore >= threshold)) // also drops NaN
            continue;
        if (bestScore > scoreCeiling) {
            result.error = QStringLiteral("the \"yolo\" decoder found a score of %1: the output is not in this layout; "
                                          "check output.attributesFirst and output.objectness").arg(double(bestScore));
            return result;
        }
        result.candidates.push_back(fromCentre(p.toPhotoX(at(centreBox::x, b)), p.toPhotoY(at(centreBox::y, b)),
                                               p.toPhotoWidth(at(centreBox::width, b)), p.toPhotoHeight(at(centreBox::height, b)), p,
                                               bestScore, classValueOf(model, bestClass), bestClass));
    }
    return result;
}

// Detr: boxes [1, queries, 4] of centre x, y, width, height as fractions of the input, logits
// [1, queries, classes]; the score is the logit's sigmoid. As in rfdetr, every (query, class)
// pair scoring strictly above the threshold is a candidate.
Decoded decodeDetr(const Model &model, Ort::Value &boxOutput, Ort::Value &logitOutput, const Placement &p)
{
    Decoded result;
    const auto boxShape = boxOutput.GetTensorTypeAndShapeInfo().GetShape();
    const auto logitShape = logitOutput.GetTensorTypeAndShapeInfo().GetShape();
    if (boxShape.size() != outputRank || logitShape.size() != outputRank
        || boxShape[outputAxis::rows] != logitShape[outputAxis::rows] || boxShape[outputAxis::values] != centreBox::count) {
        result.error = QStringLiteral("the \"detr\" model returned outputs of an unexpected shape");
        return result;
    }
    const int queries = int(logitShape[outputAxis::rows]);
    const int classes = int(logitShape[outputAxis::values]);
    result.rows = size_t(queries);
    const float *boxes = boxOutput.GetTensorData<float>();
    const float *logits = logitOutput.GetTensorData<float>();
    const float threshold = model.config.postprocess.confidence;
    // sigmoid(logit) > threshold exactly when logit > log(t / (1 - t)); the margin keeps
    // rounding from dropping a score the exact comparison below would keep.
    constexpr float logitMargin = 1e-3f;
    const float logitThreshold = std::log(threshold / (1 - threshold)) - logitMargin;
    for (int q = 0; q < queries; ++q) {
        const float *box = boxes + size_t(q) * centreBox::count;
        for (int c = 0; c < classes; ++c) {
            const float logit = logits[size_t(q) * classes + c];
            if (c == model.backgroundSlot || !(logit > logitThreshold))
                continue;
            const float score = 1.f / (1.f + std::exp(-logit));
            if (!(score > threshold))
                continue;
            const float halfWidth = box[centreBox::width] / 2, halfHeight = box[centreBox::height] / 2;
            result.candidates.push_back(fromCorners(p.fractionToPhotoX(box[centreBox::x] - halfWidth, model.inputWidth),
                                                    p.fractionToPhotoY(box[centreBox::y] - halfHeight, model.inputHeight),
                                                    p.fractionToPhotoX(box[centreBox::x] + halfWidth, model.inputWidth),
                                                    p.fractionToPhotoY(box[centreBox::y] + halfHeight, model.inputHeight), p,
                                                    score, classValueOf(model, c), c));
        }
    }
    return result;
}

// Final: rows of four box numbers (corners or centre and size, in input pixels or fractions of
// the input), score, class index. Keeps a row at or above the confidence threshold.
Decoded decodeFinal(const Model &model, Ort::Value &output, const Placement &p)
{
    Decoded result;
    const auto shape = output.GetTensorTypeAndShapeInfo().GetShape();
    if (shape[outputAxis::values] < finalRow::count) {
        result.error = QStringLiteral("the \"final\" output has %1 values per box; it needs %2")
                           .arg(shape[outputAxis::values]).arg(finalRow::count);
        return result;
    }
    const size_t values = size_t(shape[outputAxis::values]);
    result.rows = size_t(shape[outputAxis::rows]);
    const float *out = output.GetTensorData<float>();
    const float threshold = model.config.postprocess.confidence;
    for (size_t r = 0; r < result.rows; ++r) {
        const float *row = out + r * values;
        if (!(row[finalRow::score] >= threshold)) // also drops NaN
            continue;
        if (row[finalRow::score] > scoreCeiling || !(row[finalRow::classIndex] >= 0 && row[finalRow::classIndex] < DetectorConfig::maxClassIndex)) {
            result.error = QStringLiteral("the \"final\" decoder found a score of %1 and class %2: the output is not in "
                                          "this layout (four box numbers, score, class)")
                               .arg(double(row[finalRow::score])).arg(double(row[finalRow::classIndex]));
            return result;
        }
        const int classIndex = int(std::lround(row[finalRow::classIndex]));
        // To corners, in the output's units, then to photo pixels
        float left = row[finalRow::box0], top = row[finalRow::box1], right = row[finalRow::box2], bottom = row[finalRow::box3];
        if (model.config.output.box == Config::BoxLayout::Centre) {
            const float cx = row[finalRow::box0], cy = row[finalRow::box1], w = row[finalRow::box2], h = row[finalRow::box3];
            left = cx - w / 2;
            top = cy - h / 2;
            right = cx + w / 2;
            bottom = cy + h / 2;
        }
        const bool fractions = model.config.output.units == Config::BoxUnits::Fractions;
        const auto x = [&](float v) { return fractions ? p.fractionToPhotoX(v, model.inputWidth) : p.toPhotoX(v); };
        const auto y = [&](float v) { return fractions ? p.fractionToPhotoY(v, model.inputHeight) : p.toPhotoY(v); };
        result.candidates.push_back(fromCorners(x(left), y(top), x(right), y(bottom), p, row[finalRow::score],
                                                classValueOf(model, classIndex), classIndex));
    }
    return result;
}

// Frees the models of a pack selection that has since changed, and returns the active folder.
// Requires loaded.mutex to be held.
QString dropStaleModels()
{
    QMutexLocker lock(&selected.mutex);
    if (selected.generation != loaded.generation) {
        loaded.model.reset();
        loaded.others.clear();
        loaded.lastError.clear();
        loaded.generation = selected.generation;
    }
    return selected.dir;
}

// Requires loaded.mutex to be held.
bool ensureModelLoaded()
{
    const QString dir = dropStaleModels();
    if (loaded.model)
        return true;
    try {
        loaded.model = loadModel(dir);
    } catch (const Ort::Exception &e) {
        fail(QStringLiteral("failed to load the model: %1").arg(QString::fromUtf8(e.what())));
    }
    if (loaded.model)
        loaded.lastError.clear();
    return bool(loaded.model);
}

// The boxes a loaded model finds. Requires loaded.mutex to be held.
QList<QVariantMap> detect(const Model &model, const QImage &image, float iouOverride, qint64 loadMs)
{
    QElapsedTimer timer;
    timer.start();
    const Axes axes = axesOf(model.config.input.layout);
    std::array<int64_t, inputRank> inputShape{};
    inputShape[batchAxis] = batchSize;
    inputShape[axes.channels] = colorChannels;
    inputShape[axes.height] = model.inputHeight;
    inputShape[axes.width] = model.inputWidth;
    std::vector<float> input(size_t(batchSize) * colorChannels * size_t(model.inputWidth) * size_t(model.inputHeight));
    if (image.isNull()) {
        qWarning() << "OnnxDetector: cannot read the image";
        return {};
    }
    const Placement placement = placePhoto(image, model);
    if (!fillInput(image, model, placement, &input)) {
        qWarning() << "OnnxDetector: cannot read the image";
        return {};
    }
    const qint64 preprocessMs = timer.restart();

    Decoded decoded;
    qint64 runMs = 0;
    try {
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        Ort::Value tensor = Ort::Value::CreateTensor<float>(memory, input.data(), input.size(), inputShape.data(),
                                                            inputShape.size());
        const std::array<const char *, 1> inputNames{model.inputName.c_str()};
        std::vector<const char *> outputNames{model.boxesName.c_str()};
        if (model.config.output.decoder == Config::Decoder::Detr)
            outputNames.push_back(model.logitsName.c_str());
        auto outputs = model.session->Run(Ort::RunOptions{nullptr}, inputNames.data(), &tensor, inputNames.size(),
                                          outputNames.data(), outputNames.size());
        runMs = timer.restart();

        if (outputs[0].GetTensorTypeAndShapeInfo().GetShape().size() != outputRank) {
            decoded.error = QStringLiteral("the model returned an output of an unexpected shape");
        } else {
            switch (model.config.output.decoder) {
            case Config::Decoder::Yolo:
                decoded = decodeYolo(model, outputs[0], placement);
                break;
            case Config::Decoder::Detr:
                decoded = decodeDetr(model, outputs[0], outputs[1], placement);
                break;
            case Config::Decoder::Final:
                decoded = decodeFinal(model, outputs[0], placement);
                break;
            }
        }
    } catch (const Ort::Exception &e) {
        // Reported like a load error, so the app says recognition failed instead of showing no boxes
        fail(QStringLiteral("recognition failed: %1").arg(QString::fromUtf8(e.what())));
        return {};
    }
    if (!decoded.error.isEmpty()) {
        fail(decoded.error);
        return {};
    }

    const std::vector<Detection> kept = selectDetections(std::move(decoded.candidates), decoded.rows,
                                                         model.config.postprocess, iouOverride);
    QList<QVariantMap> predictions;
    for (const Detection &d : kept) {
        predictions.append({{"x", d.x}, {"y", d.y}, {"width", d.width}, {"height", d.height},
                            {"confidence", d.confidence}, {"class", d.classValue}});
    }
    qDebug() << "OnnxDetector:" << predictions.size() << "detections; ms: load" << loadMs
             << "preprocess" << preprocessMs << "run" << runMs << "postprocess" << timer.elapsed();
    return predictions;
}

} // namespace

namespace OnnxDetector {

void setPackDir(const QString &dir)
{
    QMutexLocker lock(&selected.mutex);
    selected.dir = dir;
    ++selected.generation;
}

void setNmsIouOverride(float iou)
{
    QMutexLocker lock(&nmsSettings.mutex);
    nmsSettings.iouOverride = (std::isfinite(iou) && iou > 0.f && iou <= 1.f) ? iou : -1.f;
}

QString lastError()
{
    QMutexLocker lock(&loaded.mutex);
    return loaded.lastError;
}

void preload()
{
    QMutexLocker lock(&loaded.mutex);
    QElapsedTimer timer;
    timer.start();
    if (ensureModelLoaded())
        qDebug() << "OnnxDetector: model loaded in" << timer.elapsed() << "ms";
}

void release()
{
    QMutexLocker lock(&loaded.mutex);
    loaded.model.reset();
    loaded.others.clear();
}

void keepOnly(const QStringList &dirs)
{
    QMutexLocker lock(&loaded.mutex);
    for (auto it = loaded.others.begin(); it != loaded.others.end();)
        it = dirs.contains(it->first) ? std::next(it) : loaded.others.erase(it);
}

quint64 packGeneration()
{
    QMutexLocker lock(&selected.mutex);
    return selected.generation;
}

QList<QVariantMap> recognizeImage(const QImage &image, RunInfo *info)
{
    QMutexLocker lock(&loaded.mutex);
    // Filled on every return, still under loaded.mutex
    struct Report {
        RunInfo *info;
        ~Report()
        {
            if (info) {
                info->generation = loaded.generation;
                info->error = loaded.lastError;
            }
        }
    } report{info};
    QElapsedTimer timer;

    timer.start();
    if (!ensureModelLoaded())
        return {};
    loaded.lastError.clear(); // the model is loaded; an earlier run's failure is not this run's
    const qint64 loadMs = timer.restart();

    float iouOverride = -1.f;
    {
        QMutexLocker lock(&nmsSettings.mutex);
        iouOverride = nmsSettings.iouOverride;
    }
    return detect(*loaded.model, image, iouOverride, loadMs);
}

QList<QVariantMap> recognizeDownTo(const QImage &image, float lowest)
{
    QMutexLocker lock(&loaded.mutex);
    if (!ensureModelLoaded())
        return {};
    loaded.lastError.clear();
    float iouOverride = -1.f;
    {
        QMutexLocker settingsLock(&nmsSettings.mutex);
        iouOverride = nmsSettings.iouOverride;
    }
    // The mutex is held: no other run sees the lowered limit
    float &limit = loaded.model->config.postprocess.confidence;
    const float ofPack = limit;
    limit = qMin(ofPack, lowest);
    // Also put back when the run throws, as out of memory on a large photo
    const auto restore = qScopeGuard([&limit, ofPack]() { limit = ofPack; });
    return detect(*loaded.model, image, iouOverride, 0);
}

QList<QVariantMap> recognizeWith(const QString &dir, const QImage &image, QString *error,
                                 std::optional<float> lowest)
{
    QMutexLocker lock(&loaded.mutex);
    dropStaleModels();
    // The active pack's error is not this pack's, and stays as it was
    const QString activeError = std::exchange(loaded.lastError, QString());
    QElapsedTimer timer;
    timer.start();

    std::unique_ptr<Model> &model = loaded.others[dir];
    if (!model) {
        try {
            model = loadModel(dir);
        } catch (const Ort::Exception &e) {
            fail(QStringLiteral("failed to load the model: %1").arg(QString::fromUtf8(e.what())));
        }
    }
    float iouOverride = -1.f;
    {
        QMutexLocker settingsLock(&nmsSettings.mutex);
        iouOverride = nmsSettings.iouOverride;
    }
    QList<QVariantMap> predictions;
    if (model) {
        // The mutex is held: no other run sees the lowered limit
        float &limit = model->config.postprocess.confidence;
        const float ofPack = limit;
        if (lowest)
            limit = qMin(ofPack, *lowest);
        const auto restore = qScopeGuard([&limit, ofPack]() { limit = ofPack; });
        predictions = detect(*model, image, iouOverride, timer.restart());
    }
    if (error)
        *error = loaded.lastError;
    loaded.lastError = activeError;
    return predictions;
}

} // namespace OnnxDetector
