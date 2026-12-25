#include "fingerprintmodel.h"

#include <algorithm>
#include <cmath>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

// Part of every model id. Raise it when inputOf() gives other numbers for the same description.
constexpr int preparationVersion = 1;

constexpr double fullColour = 255.0;
constexpr int sha256HexLength = 64;
constexpr int idLength = 16;

// Bicubic convolution with a = -0.5, Pillow's BICUBIC
constexpr double cubicSharpness = -0.5;
constexpr double cubicReach = 2.0;

double cubic(double x)
{
    constexpr double a = cubicSharpness;
    x = std::abs(x);
    if (x < 1.0)
        return ((a + 2.0) * x - (a + 3.0)) * x * x + 1.0;
    if (x < cubicReach)
        return (((x - 5.0) * x + 8.0) * x - 4.0) * a;
    return 0.0;
}

// Pillow makes whole colours of the result after each direction. That is worth copying: with a box
// of some 25 pixels a model's fingerprint moved by up to 0.08 in cosine without it.
float wholeColour(float colour)
{
    return std::round(std::clamp(colour, 0.0f, float(fullColour)));
}

// The source pixels that make one target pixel
struct Taps {
    int first = 0;
    std::vector<float> weights;
};

// Resizes `side` pixels to `target`. Only the pixels from `offset` to `offset + length` are
// kept: the others are padding, which counts as zero.
std::vector<Taps> tapsFor(int side, int target, int offset, int length)
{
    const double scale = double(side) / target;
    const double widening = std::max(scale, 1.0); // a smaller picture averages all it covers
    const double reach = cubicReach * widening;
    std::vector<Taps> all(target);
    for (int i = 0; i < target; ++i) {
        const double centre = (i + 0.5) * scale;
        const int from = std::max(0, int(centre - reach + 0.5));
        const int to = std::min(side, int(centre + reach + 0.5));
        double sum = 0;
        for (int at = from; at < to; ++at)
            sum += cubic((at + 0.5 - centre) / widening);
        const int keptFrom = std::max(from, offset);
        const int keptTo = std::min(to, offset + length);
        all[i].first = keptFrom - offset;
        for (int at = keptFrom; at < keptTo; ++at)
            all[i].weights.push_back(float(cubic((at + 0.5 - centre) / widening) / sum));
    }
    return all;
}

bool readColour(const QJsonValue &value, FingerprintModel::Colour *colour)
{
    const QJsonArray numbers = value.toArray();
    if (numbers.size() != FingerprintModel::channels)
        return false;
    for (int c = 0; c < FingerprintModel::channels; ++c) {
        if (!numbers[c].isDouble())
            return false;
        (*colour)[size_t(c)] = float(numbers[c].toDouble());
    }
    return true;
}

bool isShare(const QJsonValue &value)
{
    return value.isDouble() && value.toDouble() >= 0 && value.toDouble() <= 1;
}

// Pairs of confidence and chance, both rising
bool readChances(const QJsonValue &value, QList<ExampleMatch::Calibration> *points)
{
    const QJsonArray pairs = value.toArray();
    for (const QJsonValue &entry : pairs) {
        const QJsonArray pair = entry.toArray();
        if (pair.size() != 2 || !pair[0].isDouble() || !isShare(pair[1]))
            return false;
        const ExampleMatch::Calibration point{pair[0].toDouble(), pair[1].toDouble()};
        if (!points->isEmpty()
            && (point.confidence <= points->last().confidence || point.chance < points->last().chance))
            return false;
        points->append(point);
    }
    return !points->isEmpty();
}

bool readScale(const QJsonObject &matching, ExampleMatch::Scale *scale)
{
    const QJsonValue least = matching[QLatin1String("minConfidence")];
    const QJsonValue leastOther = matching[QLatin1String("minOtherConfidence")];
    const QJsonValue lead = matching[QLatin1String("otherProjectLead")];
    if (!isShare(least) || !isShare(leastOther) || !isShare(lead))
        return false;
    scale->otherProjectLead = lead.toDouble();
    scale->minConfidence = least.toDouble();
    scale->minOtherConfidence = leastOther.toDouble();
    return readChances(matching[QLatin1String("chances")], &scale->chances)
           && readChances(matching[QLatin1String("otherChances")], &scale->otherChances);
}

} // namespace

std::optional<FingerprintModel> FingerprintModel::load(const QString &dir, QString *error)
{
    const auto refuse = [&](const QString &why) {
        *error = QStringLiteral("%1 in %2: %3").arg(descriptionFile(), dir, why);
        return std::nullopt;
    };
    QFile file(QDir(dir).filePath(descriptionFile()));
    if (!file.open(QIODevice::ReadOnly))
        return refuse(file.errorString());
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject())
        return refuse(parseError.error == QJsonParseError::NoError ? QStringLiteral("not an object")
                                                                   : parseError.errorString());
    const QJsonObject root = document.object();
    const QJsonObject input = root[QLatin1String("input")].toObject();

    FingerprintModel model;
    const QString name = root[QLatin1String("model")].toString();
    if (name.isEmpty() || QFileInfo(name).fileName() != name)
        return refuse(QStringLiteral("\"model\" must name a file in the same folder"));
    model.modelPath = QDir(dir).filePath(name);
    if (!QFile::exists(model.modelPath))
        return refuse(QStringLiteral("there is no file %1").arg(name));

    model.sha256 = root[QLatin1String("sha256")].toString().toLatin1().toLower();
    if (model.sha256.size() != sha256HexLength || QByteArray::fromHex(model.sha256).toHex() != model.sha256)
        return refuse(QStringLiteral("\"sha256\" must be the checksum of the model file"));

    model.inputSize = input[QLatin1String("size")].toInt();
    if (model.inputSize < 1 || model.inputSize > maxInputSize)
        return refuse(QStringLiteral("\"input.size\" must be from 1 to %1").arg(maxInputSize));
    if (!readColour(input[QLatin1String("mean")], &model.mean) || !readColour(input[QLatin1String("std")], &model.std)
        || !readColour(input[QLatin1String("pad")], &model.pad))
        return refuse(QStringLiteral("\"input\" needs \"mean\", \"std\" and \"pad\", three numbers each"));
    if (std::any_of(model.std.cbegin(), model.std.cend(), [](float value) { return !(value > 0); }))
        return refuse(QStringLiteral("\"input.std\" must be above 0"));

    model.output = root[QLatin1String("output")].toString();
    if (!readScale(root[QLatin1String("matching")].toObject(), &model.scale))
        return refuse(QStringLiteral("\"matching\" needs \"minConfidence\", \"minOtherConfidence\", \"otherProjectLead\", and \"chances\" and "
                                     "\"otherChances\" that rise"));

    // Made from what counts and not written by hand, so that it cannot be forgotten
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(model.sha256);
    hash.addData(QJsonDocument(QJsonObject{{QStringLiteral("input"), input},
                                          {QStringLiteral("output"), model.output},
                                          {QStringLiteral("preparation"), preparationVersion}})
                     .toJson(QJsonDocument::Compact));
    model.id = QString::fromLatin1(hash.result().toHex().left(idLength));
    return model;
}

std::vector<float> FingerprintModel::inputOf(const QImage &photo, const QRectF &box) const
{
    if (!std::isfinite(box.x()) || !std::isfinite(box.y()) || !std::isfinite(box.width()) || !std::isfinite(box.height()))
        return {};
    // Limited to the photo before the rounding, so that no number is too large for a pixel
    const QRectF inside = box.normalized().intersected(QRectF(photo.rect()));
    if (inside.isEmpty())
        return {};
    const int left = int(inside.left());
    const int top = int(inside.top());
    const int width = std::max(1, qRound(inside.right()) - left);
    const int height = std::max(1, qRound(inside.bottom()) - top);
    const QImage part = photo.copy(left, top, width, height).convertToFormat(QImage::Format_RGB32);
    if (part.isNull())
        return {};

    // With the padding colour taken off, the padding is zero and needs no pixels of its own
    const int side = std::max(width, height);
    const std::vector<Taps> across = tapsFor(side, inputSize, (side - width) / 2, width);
    const std::vector<Taps> down = tapsFor(side, inputSize, (side - height) / 2, height);

    const size_t plane = size_t(inputSize) * size_t(inputSize);
    std::vector<float> rows(size_t(height) * size_t(inputSize) * channels, 0.0f);
    for (int y = 0; y < height; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(part.constScanLine(y));
        float *out = rows.data() + size_t(y) * size_t(inputSize) * channels;
        for (int x = 0; x < inputSize; ++x, out += channels) {
            const Taps &taps = across[size_t(x)];
            for (size_t i = 0; i < taps.weights.size(); ++i) {
                const QRgb pixel = line[size_t(taps.first) + i];
                out[0] += taps.weights[i] * (float(qRed(pixel)) - pad[0]);
                out[1] += taps.weights[i] * (float(qGreen(pixel)) - pad[1]);
                out[2] += taps.weights[i] * (float(qBlue(pixel)) - pad[2]);
            }
            for (int c = 0; c < channels; ++c)
                out[c] = wholeColour(out[c] + pad[size_t(c)]) - pad[size_t(c)];
        }
    }

    std::vector<float> input(plane * channels);
    for (int y = 0; y < inputSize; ++y) {
        const Taps &taps = down[size_t(y)];
        for (int x = 0; x < inputSize; ++x) {
            for (size_t c = 0; c < channels; ++c) {
                float sum = pad[c];
                for (size_t i = 0; i < taps.weights.size(); ++i)
                    sum += taps.weights[i] * rows[((size_t(taps.first) + i) * size_t(inputSize) + size_t(x)) * channels + c];
                const float colour = wholeColour(sum) / float(fullColour);
                input[c * plane + size_t(y) * size_t(inputSize) + size_t(x)] = (colour - mean[c]) / std[c];
            }
        }
    }
    return input;
}
