#ifndef STARTUPSPLASH_H
#define STARTUPSPLASH_H

#include <QObject>

class QQuickWindow;

// Holds the Android system / window-background splash until the first real screen
// has been painted, then releases it on the next QQuickWindow::frameSwapped.
// Desktop builds no-op the JNI release and still emit released() after frameSwapped.
class StartupSplash : public QObject
{
    Q_OBJECT

public:
    explicit StartupSplash(QObject *parent = nullptr);

    // Arm a one-shot release after the next frame swap of window (ApplicationWindow).
    Q_INVOKABLE void releaseAfterNextFrame(QObject *window);

signals:
    void released();

private:
    void releaseNow();

    bool m_armed = false;
    bool m_released = false;
};

#endif // STARTUPSPLASH_H
