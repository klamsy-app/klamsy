#ifndef CAMERARESOLUTION_H
#define CAMERARESOLUTION_H

#include <QImage>
#include <QSize>
#include <QString>
#include <QTransform>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

// Pure still-resolution and crop-size helpers shared by CameraController and unit tests.
namespace CameraResolution {

inline int longSideOf(const QSize &size)
{
    return qMax(size.width(), size.height());
}

inline int shortSideOf(const QSize &size)
{
    return qMin(size.width(), size.height());
}

inline int maxLongSideForQuality(const QString &quality)
{
    const QString q = quality.trimmed();
    if (q.compare(QStringLiteral("Medium"), Qt::CaseInsensitive) == 0)
        return 2560;
    if (q.compare(QStringLiteral("Low"), Qt::CaseInsensitive) == 0)
        return 1280;
    return -1; // High / unknown: no cap
}

inline double longOverShort(const QSize &size)
{
    const int shortSide = shortSideOf(size);
    if (shortSide <= 0)
        return 0.0;
    return static_cast<double>(longSideOf(size)) / static_cast<double>(shortSide);
}

// Named frame aspects match by long/short so portrait and landscape listings both work.
inline bool matchesNamedAspect(const QSize &size, const QString &aspect)
{
    const QString a = aspect.trimmed().toLower();
    const double ratio = longOverShort(size);
    if (a == QLatin1String("1:1"))
        return std::abs(ratio - 1.0) < 0.03;
    if (a == QLatin1String("16:9"))
        return std::abs(ratio - (16.0 / 9.0)) < 0.06;
    if (a == QLatin1String("4:3"))
        return std::abs(ratio - (4.0 / 3.0)) < 0.06;
    return false;
}

// Legacy desktop / no-JNI preference: largest square, else largest 9:16, else largest area.
inline QSize pickPreferredResolutionLegacy(QVector<QSize> resolutions, int maxLongSide)
{
    if (resolutions.isEmpty())
        return QSize();

    if (maxLongSide > 0) {
        QVector<QSize> capped;
        capped.reserve(resolutions.size());
        for (const QSize &resolution : resolutions) {
            if (longSideOf(resolution) <= maxLongSide)
                capped.append(resolution);
        }
        if (!capped.isEmpty())
            resolutions = capped;
    }

    std::sort(resolutions.begin(), resolutions.end(), [](const QSize &a, const QSize &b) {
        return a.width() * a.height() > b.width() * b.height();
    });

    QSize maxSquareResolution;
    QSize fallbackResolution;
    constexpr double portraitAspectRatio = 9.0 / 16.0;

    for (const QSize &resolution : resolutions) {
        const double aspectRatio = static_cast<double>(resolution.width()) / resolution.height();
        if (resolution.width() == resolution.height()) {
            maxSquareResolution = resolution;
            break;
        }
        if (qFuzzyCompare(aspectRatio, portraitAspectRatio)) {
            if (!fallbackResolution.isValid()
                || resolution.width() * resolution.height()
                       > fallbackResolution.width() * fallbackResolution.height()) {
                fallbackResolution = resolution;
            }
        }
    }

    if (maxSquareResolution.isValid())
        return maxSquareResolution;
    if (fallbackResolution.isValid())
        return fallbackResolution;
    return resolutions.first();
}

// Still size for a named viewfinder aspect. 1:1 uses the largest 4:3 (centre-cropped later).
// Full uses the largest size under the quality cap so the still can share that stream aspect.
inline QSize pickPreferredResolution(QVector<QSize> resolutions, int maxLongSide,
                                     const QString &aspect)
{
    if (resolutions.isEmpty())
        return QSize();

    if (maxLongSide > 0) {
        QVector<QSize> capped;
        capped.reserve(resolutions.size());
        for (const QSize &resolution : resolutions) {
            if (longSideOf(resolution) <= maxLongSide)
                capped.append(resolution);
        }
        if (!capped.isEmpty())
            resolutions = capped;
    }

    std::sort(resolutions.begin(), resolutions.end(), [](const QSize &a, const QSize &b) {
        return a.width() * a.height() > b.width() * b.height();
    });

    const QString a = aspect.trimmed().toLower();
    if (a == QLatin1String("full") || a.isEmpty())
        return resolutions.first();

    const QString matchAspect =
            (a == QLatin1String("1:1")) ? QStringLiteral("4:3") : a;

    for (const QSize &resolution : resolutions) {
        if (matchesNamedAspect(resolution, matchAspect))
            return resolution;
    }
    return resolutions.first();
}

struct CropSize {
    int width = 0;
    int height = 0;
    int imageWidth = 0;
    int imageHeight = 0;
};

// Same orientation and centre-crop rules as CameraController::cropImageToAspect, without I/O.
inline CropSize cropSizeForAspect(int uprightWidth, int uprightHeight, qreal targetAspect,
                                  int deviceRotationDegrees)
{
    int srcW = uprightWidth;
    int srcH = uprightHeight;
    const int rot = ((deviceRotationDegrees % 360) + 360) % 360;
    if (rot == 90 || rot == 270)
        qSwap(srcW, srcH);

    constexpr qreal minAspect = 0.05;
    qreal aspect = (targetAspect > minAspect) ? targetAspect : 1.0;
    if (rot == 90 || rot == 270)
        aspect = 1.0 / aspect;

    const bool imagePortrait = srcH > srcW;
    const bool imageLandscape = srcW > srcH;
    if ((imagePortrait && aspect > 1.0) || (imageLandscape && aspect < 1.0))
        aspect = 1.0 / aspect;

    const qreal srcAspect = static_cast<qreal>(srcW) / static_cast<qreal>(srcH);
    int cropW = srcW;
    int cropH = srcH;
    if (srcAspect > aspect) {
        cropW = qMax(1, static_cast<int>(std::lround(srcH * aspect)));
        cropH = srcH;
    } else if (srcAspect < aspect) {
        cropW = srcW;
        cropH = qMax(1, static_cast<int>(std::lround(srcW / aspect)));
    }

    return {cropW, cropH, srcW, srcH};
}

// True when the centre crop keeps the whole image (within one pixel of rounding), so the
// file can stay as it is instead of being decoded, cropped and re-encoded.
inline bool cropKeepsWholeImage(const CropSize &crop)
{
    return std::abs(crop.width - crop.imageWidth) <= 1
            && std::abs(crop.height - crop.imageHeight) <= 1;
}

inline QImage applyRotationAndMirror(const QImage &source, int rotationDegrees, bool mirror,
                                     Qt::TransformationMode mode = Qt::FastTransformation)
{
    QImage out = source;
    const int rot = ((rotationDegrees % 360) + 360) % 360;
    if (rot == 90 || rot == 180 || rot == 270) {
        QTransform transform;
        transform.rotate(rot);
        out = out.transformed(transform, mode);
    }
    if (mirror)
        out = out.mirrored(/*horizontal=*/true, /*vertical=*/false);
    return out;
}

// Scale with KeepAspectRatioByExpanding and centre-crop to target (VideoOutput PreserveAspectCrop).
inline QImage coverCentreCrop(const QImage &source, const QSize &target)
{
    if (source.isNull() || !target.isValid() || target.width() <= 0 || target.height() <= 0)
        return {};
    const QImage scaled = source.scaled(target, Qt::KeepAspectRatioByExpanding, Qt::FastTransformation);
    if (scaled.isNull())
        return {};
    const int x = qMax(0, (scaled.width() - target.width()) / 2);
    const int y = qMax(0, (scaled.height() - target.height()) / 2);
    return scaled.copy(x, y, target.width(), target.height());
}

// Mean absolute difference over RGB (or grayscale) samples; images must be the same size.
inline qint64 meanAbsDiff(const QImage &a, const QImage &b)
{
    if (a.isNull() || b.isNull() || a.size() != b.size())
        return std::numeric_limits<qint64>::max();

    const QImage left = a.convertToFormat(QImage::Format_RGB32);
    const QImage right = b.convertToFormat(QImage::Format_RGB32);
    const int w = left.width();
    const int h = left.height();
    if (w <= 0 || h <= 0)
        return std::numeric_limits<qint64>::max();

    qint64 sum = 0;
    const qint64 pixels = qint64(w) * qint64(h);
    for (int y = 0; y < h; ++y) {
        const auto *rowA = reinterpret_cast<const QRgb *>(left.constScanLine(y));
        const auto *rowB = reinterpret_cast<const QRgb *>(right.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb ca = rowA[x];
            const QRgb cb = rowB[x];
            sum += qAbs(qRed(ca) - qRed(cb))
                    + qAbs(qGreen(ca) - qGreen(cb))
                    + qAbs(qBlue(ca) - qBlue(cb));
        }
    }
    return sum / (pixels * 3);
}

struct OrientationPick {
    int rotationDegrees = 0;
    bool mirrored = false;
    qint64 score = std::numeric_limits<qint64>::max();
    // Four rotation scores (and four mirrored when tryMirror), for logging.
    QString scoresLog;
};

// A candidate replaces the preferred orientation only when its score is lower by at least
// this many levels (mean absolute difference, 0..255) ...
constexpr qint64 orientationMinScoreGain = 3;
// ... and by at least this share of the preferred score. Plain or dark scenes score almost the
// same at every angle; there the preferred (sensor) orientation stays.
constexpr qint64 orientationMinGainPercent = 20;
constexpr int noPreferredRotation = -1;

// Downscale each 0/90/180/270 (and mirrored when tryMirror) candidate to the grab size and
// pick the smallest mean absolute pixel difference. grab must be non-null. When
// preferredRotation is 0/90/180/270, that candidate is kept unless another one scores clearly
// lower (see orientationMinScoreGain / orientationMinGainPercent).
inline OrientationPick pickOrientationByGrab(const QImage &source, const QImage &grab,
                                             bool tryMirror,
                                             int preferredRotation = noPreferredRotation,
                                             bool preferredMirrored = false)
{
    OrientationPick best;
    if (source.isNull() || grab.isNull())
        return best;

    const QSize grabSize = grab.size();
    // Score on a downscaled copy so full-res shutter stays under the jpeg-saved budget.
    const int grabLong = qMax(grabSize.width(), grabSize.height());
    const int srcLong = qMax(source.width(), source.height());
    QImage scoreSource = source;
    if (grabLong > 0 && srcLong > grabLong * 2) {
        scoreSource = source.scaled(QSize(grabLong * 2, grabLong * 2),
                                    Qt::KeepAspectRatio, Qt::FastTransformation);
    }

    const QImage grabRgb = grab.convertToFormat(QImage::Format_RGB32);
    QStringList parts;
    constexpr int rotations[] = {0, 90, 180, 270};

    OrientationPick preferred;
    auto consider = [&](int rotationDegrees, bool mirrored) {
        const QImage oriented = applyRotationAndMirror(scoreSource, rotationDegrees, mirrored);
        const QImage candidate = coverCentreCrop(oriented, grabSize);
        const qint64 score = meanAbsDiff(candidate, grabRgb);
        const QString label = mirrored
                ? QStringLiteral("m%1").arg(rotationDegrees)
                : QString::number(rotationDegrees);
        parts.append(QStringLiteral("%1=%2").arg(label).arg(score));
        if (rotationDegrees == preferredRotation && mirrored == preferredMirrored) {
            preferred.score = score;
            preferred.rotationDegrees = rotationDegrees;
            preferred.mirrored = mirrored;
        }
        if (score < best.score) {
            best.score = score;
            best.rotationDegrees = rotationDegrees;
            best.mirrored = mirrored;
        }
    };

    for (int rotationDegrees : rotations)
        consider(rotationDegrees, false);
    if (tryMirror) {
        for (int rotationDegrees : rotations)
            consider(rotationDegrees, true);
    }
    if (preferred.score != std::numeric_limits<qint64>::max()) {
        const qint64 gain = preferred.score - best.score;
        const bool clearlyBetter = gain >= orientationMinScoreGain
                && gain * 100 >= preferred.score * orientationMinGainPercent;
        if (!clearlyBetter)
            best = preferred;
    }
    best.scoresLog = parts.join(QLatin1Char(' '));
    return best;
}

// Centre-crop an already-oriented buffer to targetAspect (deviceRotationDegrees = 0).
inline QImage centreCropToAspect(const QImage &oriented, qreal targetAspect)
{
    if (oriented.isNull())
        return {};
    const CropSize crop = cropSizeForAspect(oriented.width(), oriented.height(), targetAspect, 0);
    const int topLeftX = (oriented.width() - crop.width) / 2;
    const int topLeftY = (oriented.height() - crop.height) / 2;
    return oriented.copy(topLeftX, topLeftY, crop.width, crop.height);
}

} // namespace CameraResolution

#endif // CAMERARESOLUTION_H
