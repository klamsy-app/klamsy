#include "devicefiledeleter.h"

#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QUrl>

#include <optional>
#include <utility>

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

DeviceFileDeleter::DeviceFileDeleter(QObject *parent, std::function<bool(const QString &)> toTrash)
    : QObject(parent)
    , m_toTrash(toTrash ? std::move(toTrash) : [](const QString &path) { return QFile::moveToTrash(path); })
{
#if defined(Q_OS_ANDROID)
    m_systemDeleteReceiver = std::make_unique<SystemDeleteReceiver>(this);
#endif
}

DeviceFileDeleter::~DeviceFileDeleter() = default;

#if defined(Q_OS_ANDROID)
namespace {
QJniObject javaStrings(const QStringList &strings)
{
    QJniEnvironment env;
    jclass stringClass = env->FindClass("java/lang/String");
    jobjectArray array = env->NewObjectArray(strings.size(), stringClass, nullptr);
    for (int i = 0; i < strings.size(); ++i) {
        QJniObject string = QJniObject::fromString(strings.at(i));
        env->SetObjectArrayElement(array, i, string.object<jstring>());
    }
    env->DeleteLocalRef(stringClass);
    return QJniObject::fromLocalRef(array);
}
} // namespace
#endif

QStringList DeviceFileDeleter::notDeletedAfter(const QStringList &paths, const QStringList *javaAnswer)
{
    if (!javaAnswer)
        return paths;
    QStringList still;
    for (const QString &path : paths) {
        if (javaAnswer->contains(path))
            still.append(path);
    }
    return still;
}

bool DeviceFileDeleter::goesToTrash(const QStringList &paths) const
{
#if defined(Q_OS_ANDROID)
    QJniObject activity = androidActivity();
    return activity.isValid()
        && QJniObject::callStaticMethod<jboolean>(mediaDeleteClass, "goesToTrash",
                                                  "(Landroid/content/Context;[Ljava/lang/String;)Z",
                                                  activity.object<jobject>(),
                                                  javaStrings(paths).object<jobjectArray>());
#else
    Q_UNUSED(paths);
    return true;
#endif
}

void DeviceFileDeleter::deleteFiles(const QStringList &paths)
{
    if (m_busy || paths.isEmpty())
        return;
    m_busy = true;
    emit busyChanged();

#if defined(Q_OS_ANDROID)
    QJniObject activity = androidActivity();
    if (!activity.isValid() || !m_systemDeleteReceiver) {
        finish(paths, paths);
        return;
    }
    QJniObject confirmation = QJniObject::callStaticObjectMethod(
        mediaDeleteClass, "begin",
        "(Landroid/content/Context;[Ljava/lang/String;)Landroid/content/IntentSender;",
        activity.object<jobject>(), javaStrings(paths).object<jobjectArray>());

    m_pendingPaths = paths;
    if (!confirmation.isValid()) {
        finishAndroid();
        return;
    }
    // The system dialog asks the user; SystemDeleteReceiver gets its result.
    QtAndroidPrivate::startIntentSender(confirmation, systemDeleteRequestCode,
                                        m_systemDeleteReceiver.get());
#else
    m_refused.clear();
    for (const QString &path : paths) {
        const QString localPath = localPathOf(path);
        if (localPath.isEmpty() || !QFileInfo::exists(localPath))
            continue;
        if (!m_toTrash(localPath))
            m_refused.append(path);
    }
    finish(paths, m_refused);
#endif
}

void DeviceFileDeleter::deleteRefusedForGood()
{
#if !defined(Q_OS_ANDROID)
    if (m_busy || m_refused.isEmpty())
        return;
    const QStringList paths = std::exchange(m_refused, {});
    QStringList notDeleted;
    for (const QString &path : paths) {
        const QString localPath = localPathOf(path);
        if (QFileInfo::exists(localPath) && !QFile::remove(localPath))
            notDeleted.append(path);
    }
    finish(paths, notDeleted);
#endif
}

#if defined(Q_OS_ANDROID)
void DeviceFileDeleter::finishAndroid()
{
    const QStringList paths = m_pendingPaths;
    m_pendingPaths.clear();
    std::optional<QStringList> answer;
    QJniObject activity = androidActivity();
    if (activity.isValid()) {
        const QJniObject still = QJniObject::callStaticObjectMethod(
            mediaDeleteClass, "notDeleted", "(Landroid/content/Context;)[Ljava/lang/String;",
            activity.object<jobject>());
        QJniEnvironment env;
        const auto array = still.object<jobjectArray>();
        if (array) {
            answer.emplace();
            for (jsize i = 0; i < env->GetArrayLength(array); ++i)
                answer->append(QJniObject::fromLocalRef(env->GetObjectArrayElement(array, i)).toString());
        }
    }
    const QStringList notDeleted = notDeletedAfter(paths, answer ? &*answer : nullptr);
    finish(paths, notDeleted);
}
#endif

void DeviceFileDeleter::finish(const QStringList &paths, const QStringList &notDeleted)
{
    m_busy = false;
    emit busyChanged();
    QStringList deleted;
    for (const QString &path : paths) {
        if (!notDeleted.contains(path))
            deleted.append(path);
    }
    emit finished(deleted, notDeleted.size(), m_refused);
}
