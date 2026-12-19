#include "devicefiledeleter.h"

#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QUrl>

#if defined(Q_OS_ANDROID)
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/private/qandroidextras_p.h>

#include "javanativeutils.h"
#endif

namespace {
#if defined(Q_OS_ANDROID)
// Request code for the system delete confirmation started from this class.
constexpr int systemDeleteRequestCode = 0x4b44;

QJniObject androidActivity()
{
    return QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity",
                                              "()Landroid/app/Activity;");
}
#else
QString localPathOf(const QString &path)
{
    const QUrl url(path);
    if (url.isLocalFile())
        return url.toLocalFile();
    return path;
}
#endif
} // namespace

#if defined(Q_OS_ANDROID)
// Gets the result of the system delete confirmation started by DeviceFileDeleter. Android
// calls it on its own thread, so the result is passed to the deleter's thread.
class SystemDeleteReceiver : public QAndroidActivityResultReceiver
{
public:
    explicit SystemDeleteReceiver(DeviceFileDeleter *deleter) : m_deleter(deleter) {}

    void handleActivityResult(int receiverRequestCode, int, const QJniObject &) override
    {
        if (receiverRequestCode != systemDeleteRequestCode)
            return;
        QPointer<DeviceFileDeleter> deleter = m_deleter;
        if (!deleter)
            return;
        QMetaObject::invokeMethod(
            deleter.data(), [deleter]() {
                if (deleter)
                    deleter->finishAndroid();
            },
            Qt::QueuedConnection);
    }

private:
    QPointer<DeviceFileDeleter> m_deleter;
};
#endif

DeviceFileDeleter::DeviceFileDeleter(QObject *parent)
    : QObject(parent)
{
#if defined(Q_OS_ANDROID)
    m_systemDeleteReceiver = std::make_unique<SystemDeleteReceiver>(this);
#endif
}

DeviceFileDeleter::~DeviceFileDeleter() = default;

void DeviceFileDeleter::deleteFiles(const QStringList &paths)
{
    if (m_busy || paths.isEmpty())
        return;
    m_busy = true;
    emit busyChanged();

#if defined(Q_OS_ANDROID)
    QJniObject activity = androidActivity();
    if (!activity.isValid() || !m_systemDeleteReceiver) {
        finish(paths.size(), paths.size());
        return;
    }
    QJniEnvironment env;
    jclass stringClass = env->FindClass("java/lang/String");
    jobjectArray javaPaths = env->NewObjectArray(paths.size(), stringClass, nullptr);
    for (int i = 0; i < paths.size(); ++i) {
        QJniObject javaPath = QJniObject::fromString(paths.at(i));
        env->SetObjectArrayElement(javaPaths, i, javaPath.object<jstring>());
    }
    QJniObject confirmation = QJniObject::callStaticObjectMethod(
        mediaDeleteClass, "begin",
        "(Landroid/content/Context;[Ljava/lang/String;)Landroid/content/IntentSender;",
        activity.object<jobject>(), javaPaths);
    env->DeleteLocalRef(javaPaths);
    env->DeleteLocalRef(stringClass);

    m_pendingTotal = paths.size();
    if (!confirmation.isValid()) {
        finishAndroid();
        return;
    }
    // The system dialog asks the user; SystemDeleteReceiver gets its result.
    QtAndroidPrivate::startIntentSender(confirmation, systemDeleteRequestCode,
                                        m_systemDeleteReceiver.get());
#else
    int notDeleted = 0;
    for (const QString &path : paths) {
        const QString localPath = localPathOf(path);
        if (localPath.isEmpty() || !QFileInfo::exists(localPath))
            continue;
        if (!QFile::remove(localPath))
            ++notDeleted;
    }
    finish(paths.size(), notDeleted);
#endif
}

#if defined(Q_OS_ANDROID)
void DeviceFileDeleter::finishAndroid()
{
    const int total = m_pendingTotal;
    m_pendingTotal = 0;
    QJniObject activity = androidActivity();
    const int notDeleted = activity.isValid()
        ? QJniObject::callStaticMethod<jint>(mediaDeleteClass, "notDeletedCount",
                                             "(Landroid/content/Context;)I",
                                             activity.object<jobject>())
        : total;
    finish(total, notDeleted);
}
#endif

void DeviceFileDeleter::finish(int total, int notDeleted)
{
    m_busy = false;
    emit busyChanged();
    emit finished(qMax(0, total - notDeleted), notDeleted);
}
