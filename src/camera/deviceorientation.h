#ifndef DEVICEORIENTATION_H
#define DEVICEORIENTATION_H

#include <QObject>

// Physical device rotation snapped to 0 / 90 / 180 / 270 for camera / photo chrome.
// On Android, an OrientationEventListener feeds rotation; elsewhere it stays 0.
// Portrait lock applies while the camera or photo annotate screen is active on Android.
class DeviceOrientation : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int rotation READ rotation NOTIFY rotationChanged)

public:
    explicit DeviceOrientation(QObject *parent = nullptr);
    ~DeviceOrientation() override;

    int rotation() const { return m_rotation; }

    // Lock the activity to portrait and listen for physical rotation (camera / photo screens).
    Q_INVOKABLE void setCameraActive(bool active);
    // Same lock + listener as setCameraActive; used when either camera or photo is shown.
    Q_INVOKABLE void setPortraitScreen(bool active);

    // Called from JNI when the Java listener snaps to a new angle.
    void applyNativeRotation(int degrees);

    static DeviceOrientation *instance();

signals:
    void rotationChanged();

private:
    void setRotation(int degrees);
    void setPortraitLocked(bool locked);
    void setListening(bool enabled);
    void registerNativeMethods();

    int m_rotation = 0;
    // Last angle while the portrait lock was off; restored when the lock returns.
    int m_savedRotation = 0;
    bool m_cameraActive = false;
    bool m_nativesRegistered = false;

    static DeviceOrientation *s_instance;
};

#endif // DEVICEORIENTATION_H
