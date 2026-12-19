#include "startupsplash.h"

#include <QQuickWindow>

#if defined(Q_OS_ANDROID)
#include "javanativeutils.h"
#include <QJniObject>
#endif

StartupSplash::StartupSplash(QObject *parent)
    : QObject(parent)
{
}

void StartupSplash::releaseAfterNextFrame(QObject *window)
{
    if (m_armed || m_released)
        return;
    m_armed = true;

    auto *quick = qobject_cast<QQuickWindow *>(window);
    if (!quick) {
        releaseNow();
        return;
    }

    connect(quick, &QQuickWindow::frameSwapped, this, [this]() { releaseNow(); },
            static_cast<Qt::ConnectionType>(Qt::SingleShotConnection));
}

void StartupSplash::releaseNow()
{
    if (m_released)
        return;
    m_released = true;

#if defined(Q_OS_ANDROID)
    QJniObject::callStaticMethod<void>(splashHoldClass, "release", "()V");
#endif

    emit released();
}
