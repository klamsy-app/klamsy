#ifndef CAMERACONTROLLER_H
#define CAMERACONTROLLER_H

#include <QObject>
#include <QImage>
#include <QVariant>
#include <QImageCapture>
#include <QCamera>
#include <QElapsedTimer>
#include <QSize>
#include <QMap>
#include <QMediaDevices>
#include <QVideoFrame>

class QVideoSink;

class CameraController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool saveCaptureInProgress READ saveCaptureInProgress NOTIFY saveCaptureInProgressChanged)
public:
    explicit CameraController(QObject *parent = nullptr);

    bool saveCaptureInProgress() const { return m_saveCaptureBusy; }

signals:
    // url: file:// URL of the cropped capture (the saved capture when ok is false).
    void imageCropped(bool ok, QString url);
    // Local filesystem path of a JPEG written from the viewfinder (empty when ok is false).
    void previewFrameSaved(bool ok, QString path);
    void saveCaptureInProgressChanged();

public slots:
    void setImageQuality(QImageCapture *imageCapture, int quality);
    void setImageResolution(QImageCapture *imageCapture, const QSize resolution);
    QSize getCameraHighestResolution(QCamera *camera);
    // Best still resolution for a quality tier and named frame aspect (4:3, 16:9, 1:1, full).
    // High (uncapped), Medium (long side <= 2560), Low (long side <= 1280).
    QSize getCameraResolutionForQuality(QCamera *camera, const QString &quality,
                                        const QString &aspect = QStringLiteral("4:3"));
    // Center-crop the saved capture to targetAspect (width/height) after EXIF uprighting.
    // deviceRotationDegrees (0/90/180/270) rotates the upright pixels when the activity is
    // portrait-locked so capture follows the physical hold (see cropImageToAspect).
    void cropImageToAspect(const QString &imagePath, qreal targetAspect,
                           int deviceRotationDegrees = 0);
    // Video/preview format on this camera that matches the still resolution (exact size, else
    // same long/short aspect so the viewfinder FOV matches the still).
    QCameraFormat getCameraFormat(QCamera *camera, const QSize resolution) const;
    // Copy the current sink frame for shutter capture. Returns false when no valid frame
    // or a save is already in progress.
    bool takeSinkFrameForCapture(QVideoSink *videoSink, QCamera *camera = nullptr);
    // Orient the taken frame (grab MAD, else frame.rotation), centre-crop to targetAspect,
    // write JPEG quality 95 under Pictures; emits previewFrameSaved.
    // Re-entry while a save is in progress is a no-op (no signal). grabReference is the
    // on-screen grab as a QImage, or null from QML when the grab failed.
    void saveCaptureFromTakenFrame(const QVariant &grabReference, qreal targetAspect,
                                   int deviceRotationDegrees = 0);
    // Debug: log the sink's current frame rotation/mirrored/size at most once per second.
    void logVideoSinkFrameRotation(QVideoSink *videoSink);

private:
    QMap<QString, QVector<QSize>> convertJsonToCameraResolutionsMap(const QString &jsonString);
    void setSaveCaptureBusy(bool busy);

    QElapsedTimer m_frameRotationLogTimer;
    QImage m_pendingSinkImage;
    int m_pendingFrameRotation = 0;
    bool m_pendingFrontCamera = false;
    bool m_havePendingSinkFrame = false;
    bool m_saveCaptureBusy = false;
};

struct ResolutionPair {
    int width;
    int height;

    ResolutionPair(int w, int h) : width(w), height(h) {}

    QString toString() const {
        return QString::number(width) + "x" + QString::number(height);
    }
};


#endif // CAMERACONTROLLER_H
