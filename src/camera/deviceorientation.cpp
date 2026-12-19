#include "deviceorientation.h"

#include <QDebug>
#include <QMetaObject>

#if defined(Q_OS_ANDROID)
#include "javanativeutils.h"
#include <QJniEnvironment>
#include <QJniObject>
#endif

DeviceOrientation *DeviceOrientation::s_instance = nullptr;

DeviceOrientation::DeviceOrientation(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
#if defined(Q_OS_ANDROID)
    registerNativeMethods();
#endif
}

DeviceOrientation::~DeviceOrientation()
{
    if (m_cameraActive) {
        setCameraActive(false);
    }
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

DeviceOrientation *DeviceOrientation::instance()
{
    return s_instance;
}

void DeviceOrientation::setCameraActive(bool active)
{
    setPortraitScreen(active);
}

void DeviceOrientation::setPortraitScreen(bool active)
{
    if (m_cameraActive == active) {
        return;
    }
    qDebug() << "Rotation: setPortraitScreen" << active;
    m_cameraActive = active;
    setPortraitLocked(active);
    setListening(active);
    if (!active) {
        // Remember the holder's angle so chrome can return to it when the lock returns.
        m_savedRotation = m_rotation;
        setRotation(0);
    } else if (m_savedRotation != 0) {
        const int restore = m_savedRotation;
        m_savedRotation = 0;
        setRotation(restore);
    }
}

void DeviceOrientation::applyNativeRotation(int degrees)
{
    setRotation(degrees);
}

void DeviceOrientation::setRotation(int degrees)
{
    const int snapped = ((degrees % 360) + 360) % 360;
    if (snapped != 0 && snapped != 90 && snapped != 180 && snapped != 270) {
        return;
    }
    qDebug() << "Rotation: DeviceOrientation snapped" << snapped << "was" << m_rotation;
    if (m_rotation == snapped) {
        return;
    }
    m_rotation = snapped;
    emit rotationChanged();
}

void DeviceOrientation::setPortraitLocked(bool locked)
{
#if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    if (!activity.isValid()) {
        return;
    }
    QJniObject::callStaticMethod<void>(
        deviceOrientationClass, "setPortraitLocked", "(Landroid/app/Activity;Z)V",
        activity.object<jobject>(), static_cast<jboolean>(locked));
#else
    Q_UNUSED(locked);
#endif
}

void DeviceOrientation::setListening(bool enabled)
{
#if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    if (!activity.isValid()) {
        return;
    }
    QJniObject::callStaticMethod<void>(
        deviceOrientationClass, "setListening", "(Landroid/app/Activity;Z)V",
        activity.object<jobject>(), static_cast<jboolean>(enabled));
#else
    Q_UNUSED(enabled);
#endif
}

#if defined(Q_OS_ANDROID)
static void deviceOrientationNativeRotationChanged(JNIEnv *, jclass, jint degrees)
{
    DeviceOrientation *self = DeviceOrientation::instance();
    if (!self) {
        return;
    }
    const int value = static_cast<int>(degrees);
    QMetaObject::invokeMethod(self, [self, value]() { self->applyNativeRotation(value); },
                              Qt::QueuedConnection);
}
#endif

void DeviceOrientation::registerNativeMethods()
{
#if defined(Q_OS_ANDROID)
    if (m_nativesRegistered) {
        return;
    }
    QJniEnvironment env;
    JNINativeMethod methods[] = {
        {"nativeRotationChanged", "(I)V",
         reinterpret_cast<void *>(deviceOrientationNativeRotationChanged)},
    };
    env.registerNativeMethods(deviceOrientationClass, methods, 1);
    m_nativesRegistered = true;
#endif
}
