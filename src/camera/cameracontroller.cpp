#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QImageReader>
#include <QTransform>
#include <QtConcurrent>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVideoFrame>
#include <QVideoSink>
#include <cmath>

#include "cameracontroller.h"
#include "cameraresolution.h"
#include "fileutils.h"
#include "javanativeutils.h"
#include "uploaddestination.h"

namespace {

// Same Pictures/image_NNNN.jpg scheme QImageCapture uses for an empty captureToFile path.
QString nextImageCaptureJpegPath()
{
    const QStringList dirCandidates = {
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        QDir::homePath(),
        QDir::tempPath(),
    };

    QDir dir;
    for (const QString &path : dirCandidates) {
        if (path.isEmpty())
            continue;
        const QDir candidate(path);
        if (candidate.exists() && QFileInfo(path).isWritable()) {
            dir = candidate;
            break;
        }
    }
    if (dir.path().isEmpty())
        dir = QDir::temp();

    const QString prefix = QStringLiteral("image_");
    const QString extension = QStringLiteral("jpg");
    int lastMediaIndex = 0;
    const auto filesList = dir.entryList({QStringLiteral("%1*.%2").arg(prefix, extension)});
    for (const QString &fileName : filesList) {
        const qsizetype indexSize = fileName.size() - prefix.size() - extension.size() - 1;
        if (indexSize <= 0)
            continue;
        const int mediaIndex = QStringView{fileName}.mid(prefix.size(), indexSize).toInt();
        lastMediaIndex = qMax(lastMediaIndex, mediaIndex);
    }

    const QString indexStr = QStringLiteral("%1").arg(lastMediaIndex + 1, 4, 10, QLatin1Char('0'));
    return dir.absoluteFilePath(prefix + indexStr + QLatin1Char('.') + extension);
}

} // namespace

CameraController::CameraController(QObject *parent)
    : QObject{parent}
{}

void CameraController::setImageQuality(QImageCapture *imageCapture, int quality = QImageCapture::NormalQuality) {
    if (!imageCapture) return;

    // quality is a QImageCapture::Quality value; anything else falls back to normal
    const bool known = quality >= QImageCapture::VeryLowQuality && quality <= QImageCapture::VeryHighQuality;
    imageCapture->setQuality(known ? QImageCapture::Quality(quality) : QImageCapture::NormalQuality);
}

void CameraController::setImageResolution(QImageCapture *imageCapture, const QSize resolution)
{

    qDebug() << "CameraController Setting  image resolution to " << resolution;
    qDebug() << "the current one is  " << imageCapture->resolution();
    if (!imageCapture)
    {
        qDebug() << "Camera is NULL";
        return;
    }
    imageCapture ->setResolution(resolution);
}

QMap<QString, QVector<QSize>> CameraController::convertJsonToCameraResolutionsMap(const QString &jsonString) {
    QMap<QString, QVector<QSize>> cameraResolutionsMap;
    QJsonDocument doc = QJsonDocument::fromJson(jsonString.toUtf8());
    QJsonArray camerasArray = doc.array();

    for (const QJsonValue &cameraValue : camerasArray) {
        QJsonObject cameraObj = cameraValue.toObject();
        QString cameraId = cameraObj["id"].toString();
        QString cameraType = cameraObj["type"].toString() == "front" ? "Front Camera" : "Rear Camera";
        QString key = cameraType + ": " + cameraId;

        QJsonArray resolutionsArray = cameraObj["resolutions"].toArray();
        QVector<QSize> resolutions;
        for (const QJsonValue &resolutionValue : resolutionsArray) {
            QString resolutionStr = resolutionValue.toString();
            QStringList parts = resolutionStr.split('x');
            if (parts.count() == 2) {
                int width = parts.at(1).toInt();
                int height = parts.at(0).toInt();
                resolutions.append(QSize(width, height));
            }
        }
        cameraResolutionsMap[key] = resolutions;
    }

    return cameraResolutionsMap;
}

QSize CameraController::getCameraHighestResolution(QCamera *camera)
{
    return getCameraResolutionForQuality(camera, QStringLiteral("High"));
}

QSize CameraController::getCameraResolutionForQuality(QCamera *camera, const QString &quality,
                                                      const QString &aspect)
{
    if (!camera)
        return QSize();

    qDebug() << "Current camera format resolution: " << camera->cameraFormat().resolution()
             << "quality:" << quality << "aspect:" << aspect;

    const QString jsonResolutions = getCameraResolutionsAndTypesNative();
    const QMap<QString, QVector<QSize>> cameraResolutionsMap =
            convertJsonToCameraResolutionsMap(jsonResolutions);

    const QCameraDevice &cameraDevice = camera->cameraDevice();
    QVector<QSize> resolutions = cameraResolutionsMap.value(cameraDevice.description());
    if (resolutions.isEmpty() && !cameraResolutionsMap.isEmpty()) {
        // JNI keys look like "Rear Camera: 0"; Qt's description() often does not match.
        const QString id = QString::fromUtf8(cameraDevice.id());
        const bool front = cameraDevice.position() == QCameraDevice::FrontFace;
        const QString prefix = front ? QStringLiteral("Front Camera: ")
                                     : QStringLiteral("Rear Camera: ");
        resolutions = cameraResolutionsMap.value(prefix + id);
        if (resolutions.isEmpty()) {
            for (auto it = cameraResolutionsMap.constBegin();
                 it != cameraResolutionsMap.constEnd(); ++it) {
                if (it.key().startsWith(prefix)) {
                    resolutions = it.value();
                    break;
                }
            }
        }
    }
    const bool fromNativeList = !resolutions.isEmpty();

    // Desktop / devices without the JNI list: fall back to the active device's video formats
    // and keep the legacy square-then-9:16 preference.
    if (!fromNativeList) {
        const auto formats = cameraDevice.videoFormats();
        for (const QCameraFormat &format : formats)
            resolutions.append(format.resolution());
        return CameraResolution::pickPreferredResolutionLegacy(
                resolutions, CameraResolution::maxLongSideForQuality(quality));
    }

    return CameraResolution::pickPreferredResolution(
            resolutions, CameraResolution::maxLongSideForQuality(quality), aspect);
}

void CameraController::cropImageToAspect(const QString &imagePath, qreal targetAspect,
                                         int deviceRotationDegrees)
{
    auto v = QtConcurrent::run([=]() {
        QImageReader orientationReader(imagePath);
        const QImageIOHandler::Transformations exifTransform = orientationReader.transformation();
        const QSize storedSize = orientationReader.size();
        qDebug() << "Rotation: EXIF transformation" << int(exifTransform)
                 << "deviceRotation" << deviceRotationDegrees << imagePath;
        qDebug() << "Cropping capture to aspect" << targetAspect << "deviceRotation"
                 << deviceRotationDegrees << imagePath;

        // A portrait hold with no EXIF turn and a still already in the frame's aspect needs
        // no pixel change: keep the file and skip the 12 MP decode and JPEG re-encode.
        const int holdRot = ((deviceRotationDegrees % 360) + 360) % 360;
        if (holdRot == 0 && exifTransform == QImageIOHandler::TransformationNone
            && storedSize.isValid()) {
            const CameraResolution::CropSize wholeCheck = CameraResolution::cropSizeForAspect(
                    storedSize.width(), storedSize.height(), targetAspect, 0);
            if (CameraResolution::cropKeepsWholeImage(wholeCheck)) {
                qDebug() << "Crop skipped: still already matches the frame aspect" << storedSize;
                emit imageCropped(true, FileUtils::localFileUrl(imagePath));
                return;
            }
        }

        QImage image = UploadDestination::readImageUpright(imagePath);
        if (image.isNull()) {
            qWarning() << "Failed to load image for cropping:" << imagePath;
            emit imageCropped(false, FileUtils::localFileUrl(imagePath));
            return;
        }

        // Qt's Android camera tags JPEG EXIF from the display rotation. With the camera
        // activity locked to portrait, that stays 0 even when the phone is held sideways,
        // so readImageUpright yields a portrait-upright buffer. Rotate by the physical
        // device snap (0/90/180/270) so a sideways hold becomes a landscape upright image
        // before the aspect crop; the mismatch rule below then inverts the portrait-shaped
        // on-screen frame aspect into a landscape 4:3 / 16:9 crop.
        const int rot = ((deviceRotationDegrees % 360) + 360) % 360;
        if (rot == 90 || rot == 180 || rot == 270) {
            QTransform transform;
            transform.rotate(rot);
            image = image.transformed(transform, Qt::SmoothTransformation);
        }

        const int srcW = image.width();
        const int srcH = image.height();
        qDebug() << "Upright image dimensions (WxH):" << srcW << "x" << srcH;

        // Pixels are already rotated; invert the portrait-locked frame aspect for a
        // sideways hold, then centre-crop with rotation 0 so dimensions are not swapped again.
        qreal frameAspect = targetAspect;
        if (rot == 90 || rot == 270)
            frameAspect = (targetAspect > 0.05) ? (1.0 / targetAspect) : targetAspect;
        const CameraResolution::CropSize crop =
                CameraResolution::cropSizeForAspect(srcW, srcH, frameAspect, 0);

        const int cropW = crop.width;
        const int cropH = crop.height;
        const int topLeftX = (srcW - cropW) / 2;
        const int topLeftY = (srcH - cropH) / 2;
        QImage cropped = image.copy(topLeftX, topLeftY, cropW, cropH);
        qDebug() << "Cropped image dimensions (WxH):" << cropped.width() << "x" << cropped.height();

        const bool saved = cropped.save(imagePath);
        qDebug() << "Cropped image saved:" << saved << "to path:" << imagePath;
        emit imageCropped(saved, FileUtils::localFileUrl(imagePath));
    });
}


QCameraFormat CameraController::getCameraFormat(QCamera *camera, QSize resolution) const
{
    qDebug() << "QCameraFormat getCameraFormat" << resolution;
    if (!camera || !resolution.isValid())
        return QCameraFormat();

    const auto formats = camera->cameraDevice().videoFormats();
    for (const auto &format : formats) {
        if (format.resolution() == resolution) {
            qDebug() << "matched resolution" << format.resolution();
            return format;
        }
    }

    // Still JPEG sizes and preview sizes often differ; keep the same long/short aspect so
    // PreserveAspectCrop on the viewfinder shows the same field of view as the still.
    const double targetRatio = CameraResolution::longOverShort(resolution);
    QCameraFormat best;
    qint64 bestArea = -1;
    for (const auto &format : formats) {
        const QSize formatSize = format.resolution();
        if (std::abs(CameraResolution::longOverShort(formatSize) - targetRatio) > 0.06)
            continue;
        const qint64 area = qint64(formatSize.width()) * formatSize.height();
        if (area > bestArea) {
            bestArea = area;
            best = format;
        }
    }
    if (bestArea >= 0) {
        qDebug() << "matched aspect format" << best.resolution();
        return best;
    }
    qDebug() << "return default";
    return QCameraFormat();
}

void CameraController::setSaveCaptureBusy(bool busy)
{
    if (m_saveCaptureBusy == busy)
        return;
    m_saveCaptureBusy = busy;
    emit saveCaptureInProgressChanged();
}

bool CameraController::takeSinkFrameForCapture(QVideoSink *videoSink, QCamera *camera)
{
    // Locked: do not replace an in-flight capture's frame or start a second save.
    if (m_saveCaptureBusy)
        return false;

    m_havePendingSinkFrame = false;
    m_pendingSinkImage = QImage();
    m_pendingFrameRotation = 0;
    m_pendingFrontCamera = false;

    if (!videoSink)
        return false;
    const QVideoFrame frame = videoSink->videoFrame();
    if (!frame.isValid())
        return false;
    QImage image = frame.toImage();
    if (image.isNull())
        return false;

    if (camera) {
        const QCameraDevice device = camera->cameraDevice();
        m_pendingFrontCamera = device.position() == QCameraDevice::FrontFace;
    }
    m_pendingFrameRotation = static_cast<int>(frame.rotation());
    m_pendingSinkImage = image;
    m_havePendingSinkFrame = true;
    qDebug() << "Capture: sink frame taken"
             << "size" << image.size()
             << "frame.rotation" << m_pendingFrameRotation
             << "front" << m_pendingFrontCamera
             << "frame.mirrored" << frame.mirrored();
    return true;
}

void CameraController::saveCaptureFromTakenFrame(const QVariant &grabValue, qreal targetAspect,
                                                 int deviceRotationDegrees)
{
    // QML passes null when the grab failed; that and any other non-image value mean no grab
    const QImage grabReference = grabValue.canConvert<QImage>() ? grabValue.value<QImage>() : QImage();
    // Locked: re-entry must not emit failure or clear another capture's result.
    if (m_saveCaptureBusy) {
        qDebug() << "Capture: save already in progress";
        return;
    }
    if (!m_havePendingSinkFrame || m_pendingSinkImage.isNull()) {
        qDebug() << "Capture: no preview frame";
        emit previewFrameSaved(false, QString());
        return;
    }

    const QImage source = m_pendingSinkImage;
    const int frameRotation = m_pendingFrameRotation;
    const bool frontCamera = m_pendingFrontCamera;
    m_havePendingSinkFrame = false;
    m_pendingSinkImage = QImage();
    setSaveCaptureBusy(true);

    auto future = QtConcurrent::run([this, source, grabReference, targetAspect,
                                     deviceRotationDegrees, frameRotation, frontCamera]() {
        QImage oriented;
        const int frameRot = ((frameRotation % 360) + 360) % 360;
        if (!grabReference.isNull()) {
            // frame.rotation is the tie-breaker: plain or dark scenes keep it.
            const CameraResolution::OrientationPick pick =
                    CameraResolution::pickOrientationByGrab(source, grabReference, frontCamera,
                                                            frameRot, frontCamera);
            qDebug() << "Capture: orient scores" << pick.scoresLog
                     << "chosen" << pick.rotationDegrees
                     << (pick.mirrored ? "mirrored" : "plain");
            oriented = CameraResolution::applyRotationAndMirror(
                    source, pick.rotationDegrees, pick.mirrored, Qt::SmoothTransformation);
        } else {
            // No grab: use frame.rotation only (do not add sensor orientation).
            oriented = CameraResolution::applyRotationAndMirror(
                    source, frameRot, frontCamera, Qt::SmoothTransformation);
            qDebug() << "Capture: orient fallback frame.rotation" << frameRot
                     << "front" << frontCamera;
            Q_UNUSED(deviceRotationDegrees);
        }

        bool saved = false;
        QString path;
        if (oriented.isNull()) {
            qDebug() << "Capture: no preview frame";
        } else {
            // Centre-crop to the viewfinder aspect (same rules as cropImageToAspect at rot 0).
            // Orientation already matches the on-screen grab, so no device-hold turn here.
            QImage toSave = CameraResolution::centreCropToAspect(oriented, targetAspect);
            if (toSave.isNull())
                toSave = oriented;

            path = nextImageCaptureJpegPath();
            constexpr int jpegQuality = 95;
            saved = toSave.save(path, "JPG", jpegQuality);
            if (saved) {
                qDebug() << "Capture: preview frame saved" << path
                         << "size" << toSave.size();
            } else {
                qDebug() << "Capture: preview frame save failed" << path;
                path.clear();
            }
        }
        QMetaObject::invokeMethod(this, [this, saved, path]() {
            setSaveCaptureBusy(false);
            emit previewFrameSaved(saved, path);
        }, Qt::QueuedConnection);
    });
    Q_UNUSED(future);
}

void CameraController::logVideoSinkFrameRotation(QVideoSink *videoSink)
{
    constexpr qint64 minIntervalMs = 1000;
    if (m_frameRotationLogTimer.isValid() && m_frameRotationLogTimer.elapsed() < minIntervalMs)
        return;
    m_frameRotationLogTimer.restart();

    if (!videoSink) {
        qDebug() << "Rotation: videoSink frame (no sink)";
        return;
    }
    const QVideoFrame frame = videoSink->videoFrame();
    if (!frame.isValid()) {
        qDebug() << "Rotation: videoSink frame invalid";
        return;
    }
    qDebug() << "Rotation: videoSink frame rotation" << int(frame.rotation())
             << "mirrored" << frame.mirrored()
             << "size" << frame.size();
}
