#include "appcheck.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>

namespace AppCheck {
namespace {

QtMessageHandler defaultHandler = nullptr;
QStringList qmlErrors;

// What the QML engine only warns about, though something on screen is then wrong
void keepQmlErrors(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static const char *const errors[] = {"TypeError", "ReferenceError", "Unable to assign",
                                         "non-existent", "is not defined"};
    for (const char *error : errors) {
        if (message.contains(QLatin1String(error))) {
            qmlErrors << message;
            break;
        }
    }
    defaultHandler(type, context, message);
}

// Lets the window finish what it starts on the next turns of the event loop
void settle()
{
    constexpr int settleMs = 17000; // past the splash, which waits 15 s for a camera
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < settleMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

} // namespace

void isolateStorage()
{
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath());
}

void showMessages()
{
    qInstallMessageHandler(nullptr);
    defaultHandler = qInstallMessageHandler(keepQmlErrors);
}

int run(QObject *window)
{
    auto *quickWindow = qobject_cast<QQuickWindow *>(window);
    if (!quickWindow) {
        qCritical("FAIL: the root of Main.qml is not a window");
        return 1;
    }
    settle();

    const QString shot = qEnvironmentVariable("KLAMSY_APP_CHECK_SHOT");
    if (!shot.isEmpty() && !quickWindow->grabWindow().save(shot))
        qWarning("The window was not saved to %s", qPrintable(shot));

    // Taking the app apart at exit is no part of the check
    qInstallMessageHandler(defaultHandler);
    if (!qmlErrors.isEmpty()) {
        qCritical("FAIL: the app started with %d QML errors:\n%s", int(qmlErrors.size()),
                  qPrintable(qmlErrors.join(QLatin1Char('\n'))));
        return 1;
    }
    qInfo("PASS: the app started and showed its window");
    return 0;
}

} // namespace AppCheck
