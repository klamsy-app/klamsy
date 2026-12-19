#include "detectorconfig.h"

#include <QJsonArray>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <utility>

namespace {

// Ultralytics' predict() default IoU threshold for non-maximum suppression
constexpr float ultralyticsPredictIou = 0.7f;

// The ImageNet statistics that torchvision-trained models (RF-DETR) normalise with
constexpr std::array<float, DetectorConfig::colorChannels> imageNetMean{0.485f, 0.456f, 0.406f};
constexpr std::array<float, DetectorConfig::colorChannels> imageNetStd{0.229f, 0.224f, 0.225f};

template <typename Enum>
using Names = std::initializer_list<std::pair<const char *, Enum>>;

const Names<DetectorConfig::Layout> layouts{{"nchw", DetectorConfig::Layout::Nchw},
                                             {"nhwc", DetectorConfig::Layout::Nhwc}};
const Names<DetectorConfig::Resize> resizes{{"stretch", DetectorConfig::Resize::Stretch},
                                             {"letterbox", DetectorConfig::Resize::Letterbox}};
const Names<DetectorConfig::Interpolation> interpolations{
    {"smooth", DetectorConfig::Interpolation::Smooth},
    {"bilinear", DetectorConfig::Interpolation::BilinearHalfPixel}};
const Names<DetectorConfig::ChannelOrder> channelOrders{{"rgb", DetectorConfig::ChannelOrder::Rgb},
                                                         {"bgr", DetectorConfig::ChannelOrder::Bgr}};
const Names<DetectorConfig::Decoder> decoders{{"yolo", DetectorConfig::Decoder::Yolo},
                                               {"detr", DetectorConfig::Decoder::Detr},
                                               {"final", DetectorConfig::Decoder::Final}};
const Names<DetectorConfig::BoxLayout> boxLayouts{{"corners", DetectorConfig::BoxLayout::Corners},
                                                   {"centre", DetectorConfig::BoxLayout::Centre}};
const Names<DetectorConfig::BoxUnits> boxUnits{{"pixels", DetectorConfig::BoxUnits::Pixels},
                                                {"fractions", DetectorConfig::BoxUnits::Fractions}};
const Names<DetectorConfig::Selection> selections{{"nms", DetectorConfig::Selection::Nms},
                                                   {"topk", DetectorConfig::Selection::TopK},
                                                   {"none", DetectorConfig::Selection::None}};

// Reads json[key] into *value; absent keys keep the current value. Each returns false and sets
// *error when the value has the wrong type or is out of range.
class Reader
{
public:
    Reader(const QJsonObject &json, const QString &section, QString *error)
        : m_json(json), m_section(section), m_error(error) {}

    template <typename Enum>
    bool choice(const char *key, const Names<Enum> &names, Enum *value)
    {
        const QJsonValue v = m_json.value(QLatin1String(key));
        if (v.isUndefined())
            return true;
        QStringList allowed;
        for (const auto &[name, e] : names) {
            if (v.toString() == QLatin1String(name)) {
                *value = e;
                return true;
            }
            allowed.append(QStringLiteral("\"%1\"").arg(QLatin1String(name)));
        }
        return fail(key, QStringLiteral("must be one of %1").arg(allowed.join(QStringLiteral(", "))));
    }

    bool string(const char *key, QString *value)
    {
        const QJsonValue v = m_json.value(QLatin1String(key));
        if (v.isUndefined())
            return true;
        if (!v.isString() || v.toString().isEmpty())
            return fail(key, QStringLiteral("must be a non-empty string"));
        *value = v.toString();
        return true;
    }

    bool boolean(const char *key, bool *value)
    {
        const QJsonValue v = m_json.value(QLatin1String(key));
        if (v.isUndefined())
            return true;
        if (!v.isBool())
            return fail(key, QStringLiteral("must be true or false"));
        *value = v.toBool();
        return true;
    }

    bool integer(const char *key, int min, int max, int *value)
    {
        const QJsonValue v = m_json.value(QLatin1String(key));
        if (v.isUndefined())
            return true;
        if (!v.isDouble() || v.toDouble() != double(v.toInt()) || v.toInt() < min || v.toInt() > max)
            return fail(key, QStringLiteral("must be an integer from %1 to %2").arg(min).arg(max));
        *value = v.toInt();
        return true;
    }

    // A number in (min, max], or [min, max] when minInclusive
    bool number(const char *key, float min, float max, bool minInclusive, float *value)
    {
        const QJsonValue v = m_json.value(QLatin1String(key));
        if (v.isUndefined())
            return true;
        // Checked on the float that is stored: 1e-50 is a valid double and 0.0f as a float
        const float f = float(v.toDouble(std::nan("")));
        if (!v.isDouble() || !std::isfinite(f) || (minInclusive ? f < min : f <= min) || f > max)
            return fail(key, QStringLiteral("must be a number in %1%2, %3]")
                                 .arg(minInclusive ? QLatin1Char('[') : QLatin1Char('('))
                                 .arg(double(min))
                                 .arg(double(max)));
        *value = f;
        return true;
    }

    bool triple(const char *key, bool positive, std::array<float, DetectorConfig::colorChannels> *value)
    {
        const QJsonValue v = m_json.value(QLatin1String(key));
        if (v.isUndefined())
            return true;
        const QJsonArray a = v.toArray();
        bool ok = v.isArray() && a.size() == DetectorConfig::colorChannels;
        for (int i = 0; ok && i < a.size(); ++i) {
            const float f = float(a[i].toDouble());
            ok = a[i].isDouble() && std::isfinite(f) && (!positive || f > 0);
        }
        if (!ok)
            return fail(key, positive ? QStringLiteral("must be %1 positive numbers").arg(DetectorConfig::colorChannels)
                                      : QStringLiteral("must be %1 numbers").arg(DetectorConfig::colorChannels));
        for (int i = 0; i < a.size(); ++i)
            (*value)[i] = float(a[i].toDouble());
        return true;
    }

private:
    bool fail(const char *key, const QString &what)
    {
        *m_error = QStringLiteral("%1%2 %3").arg(m_section, QLatin1String(key), what);
        return false;
    }

    const QJsonObject m_json;
    const QString m_section;
    QString *m_error;
};

// The section `key` of the manifest. A key the section does not know is an error, so that a
// typo ("confidance") does not silently leave the preset's value in place.
bool sectionObject(const QJsonObject &manifest, const char *key, std::initializer_list<const char *> known,
                   QJsonObject *section, QString *error)
{
    const QJsonValue v = manifest.value(QLatin1String(key));
    if (!v.isUndefined() && !v.isObject()) {
        *error = QStringLiteral("\"%1\" must be an object").arg(QLatin1String(key));
        return false;
    }
    *section = v.toObject();
    for (const QString &name : section->keys()) {
        const bool isKnown = std::any_of(known.begin(), known.end(), [&](const char *k) { return name == QLatin1String(k); });
        if (!isKnown) {
            QStringList allowed;
            for (const char *k : known)
                allowed.append(QLatin1String(k));
            *error = QStringLiteral("%1.%2 is not a setting; %1 has %3").arg(QLatin1String(key), name, allowed.join(QStringLiteral(", ")));
            return false;
        }
    }
    return true;
}

}

std::optional<DetectorConfig> DetectorConfig::formatPreset(const QString &format)
{
    DetectorConfig config;
    // YOLOv9, YOLO11, YOLO12 and YOLO26 exported by Ultralytics have YOLOv8's output layout
    for (const char *name : {"yolov8", "yolov9", "yolo11", "yolo12", "yolo26"}) {
        if (format == QLatin1String(name))
            return config;
    }
    if (format == QStringLiteral("yolov5")) {
        config.output.attributesFirst = false;
        config.output.objectness = true;
        return config;
    }
    if (format == QStringLiteral("rfdetr")) {
        config.input.interpolation = Interpolation::BilinearHalfPixel;
        config.input.mean = imageNetMean;
        config.input.std = imageNetStd;
        config.output.decoder = Decoder::Detr;
        config.output.boxes = QStringLiteral("dets");
        config.output.logits = QStringLiteral("labels");
        config.postprocess.selection = Selection::TopK;
        return config;
    }
    if (format == QStringLiteral("final") || format == QStringLiteral("yolov10")) {
        config.output.decoder = Decoder::Final;
        config.postprocess.selection = Selection::None;
        return config;
    }
    if (format == QStringLiteral("rtdetr")) {
        // RT-DETR exported by Ultralytics: [1, 300, 6] of centre x, y, width, height as fractions of the
        // input, score, class; the photo stretched to the input size
        config.input.interpolation = Interpolation::BilinearHalfPixel;
        config.output.decoder = Decoder::Final;
        config.output.box = BoxLayout::Centre;
        config.output.units = BoxUnits::Fractions;
        // The export keeps several queries that found the same box; Ultralytics' own predict drops them
        // with its default per-class NMS
        config.postprocess.selection = Selection::Nms;
        config.postprocess.iou = ultralyticsPredictIou;
        config.postprocess.classAgnostic = false;
        return config;
    }
    return std::nullopt;
}

std::optional<DetectorConfig> DetectorConfig::fromManifest(const QJsonObject &manifest, QString *error)
{
    const QJsonValue formatValue = manifest.value(QStringLiteral("format"));
    if (!formatValue.isUndefined() && !formatValue.isString()) {
        *error = QStringLiteral("\"format\" must be a string");
        return std::nullopt;
    }
    const QString format = formatValue.toString(QStringLiteral("yolov8"));
    std::optional<DetectorConfig> config = formatPreset(format);
    if (!config) {
        *error = QStringLiteral("unsupported format \"%1\"; supported: \"yolov8\", \"yolo11\", \"yolo26\", \"yolov5\", "
                                "\"rfdetr\", \"final\"").arg(format);
        return std::nullopt;
    }

    QJsonObject input, output, postprocess, thresholds;
    if (!sectionObject(manifest, "input",
                       {"tensor", "layout", "width", "height", "resize", "interpolation", "padValue", "channels", "mean", "std"},
                       &input, error)
        || !sectionObject(manifest, "output",
                          {"decoder", "boxes", "logits", "attributesFirst", "objectness", "backgroundClass", "box", "units"}, &output, error)
        || !sectionObject(manifest, "postprocess",
                          {"confidence", "selection", "iou", "classAgnostic", "maxDetections", "containment"},
                          &postprocess, error)
        || !sectionObject(manifest, "thresholds", {"confidence", "iou"}, &thresholds, error))
        return std::nullopt;

    Input &in = config->input;
    Reader i(input, QStringLiteral("input."), error);
    if (!i.string("tensor", &in.tensor) || !i.choice("layout", layouts, &in.layout)
        || !i.integer("width", 1, maxInputSize, &in.width) || !i.integer("height", 1, maxInputSize, &in.height)
        || !i.choice("resize", resizes, &in.resize) || !i.choice("interpolation", interpolations, &in.interpolation)
        || !i.number("padValue", 0, pixelRange, true, &in.padValue)
        || !i.choice("channels", channelOrders, &in.channels) || !i.triple("mean", false, &in.mean)
        || !i.triple("std", true, &in.std))
        return std::nullopt;

    Output &out = config->output;
    const Decoder presetDecoder = out.decoder;
    Reader o(output, QStringLiteral("output."), error);
    if (!o.choice("decoder", decoders, &out.decoder) || !o.string("boxes", &out.boxes)
        || !o.string("logits", &out.logits) || !o.boolean("attributesFirst", &out.attributesFirst)
        || !o.boolean("objectness", &out.objectness) || !o.choice("box", boxLayouts, &out.box)
        || !o.choice("units", boxUnits, &out.units))
        return std::nullopt;
    // The preset's tensor names belong to the preset's decoder: with another decoder they are
    // the manifest's to name
    if (out.decoder != presetDecoder) {
        if (!output.contains(QStringLiteral("boxes")))
            out.boxes.clear();
        if (!output.contains(QStringLiteral("logits")))
            out.logits.clear();
    }
    // "backgroundClass" at the top of the manifest is the older spelling
    for (const auto &[json, section] : {std::pair{manifest, QString()}, std::pair{output, QStringLiteral("output.")}}) {
        int background = 0;
        const bool present = json.contains(QStringLiteral("backgroundClass"));
        if (!Reader(json, section, error).integer("backgroundClass", std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), &background))
            return std::nullopt;
        if (present)
            out.backgroundClass = background;
    }

    // "thresholds" is the older spelling of postprocess.confidence and postprocess.iou
    Postprocess &post = config->postprocess;
    for (const auto &[json, section] : {std::pair{thresholds, QStringLiteral("thresholds.")},
                                        std::pair{postprocess, QStringLiteral("postprocess.")}}) {
        Reader p(json, section, error);
        if (!p.number("confidence", 0, 1, false, &post.confidence) || !p.number("iou", 0, 1, false, &post.iou))
            return std::nullopt;
    }
    Reader p(postprocess, QStringLiteral("postprocess."), error);
    if (!p.choice("selection", selections, &post.selection) || !p.boolean("classAgnostic", &post.classAgnostic)
        || !p.integer("maxDetections", 0, std::numeric_limits<int>::max(), &post.maxDetections)
        || !p.number("containment", 0, 1, true, &post.containment))
        return std::nullopt;

    if (out.decoder == Decoder::Detr && (out.boxes.isEmpty() || out.logits.isEmpty())) {
        *error = QStringLiteral("a \"detr\" decoder needs output.boxes and output.logits");
        return std::nullopt;
    }
    if (out.backgroundClass && out.decoder != Decoder::Detr) {
        *error = QStringLiteral("only a \"detr\" decoder has a backgroundClass");
        return std::nullopt;
    }
    if ((output.contains(QStringLiteral("box")) || output.contains(QStringLiteral("units"))) && out.decoder != Decoder::Final) {
        *error = QStringLiteral("only a \"final\" decoder has output.box and output.units");
        return std::nullopt;
    }
    if (out.objectness && out.decoder != Decoder::Yolo) {
        *error = QStringLiteral("only a \"yolo\" decoder has output.objectness");
        return std::nullopt;
    }
    return config;
}
