#ifndef DEVICEFILEDELETER_H
#define DEVICEFILEDELETER_H

#include <QObject>
#include <QStringList>

#include <memory>

#if defined(Q_OS_ANDROID)
class SystemDeleteReceiver;
#endif

// Takes photo files off the device when the user asks for it: to the trash where there is one.
// On Android, photos that this app did not create go through the system's own confirmation
// (Android 11 and later), so the user confirms there too. finished() names the files that are
// gone and counts those still there; nothing else may be forgotten about a photo before it.
class DeviceFileDeleter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit DeviceFileDeleter(QObject *parent = nullptr);
    ~DeviceFileDeleter() override;

    bool busy() const { return m_busy; }

    // The files still there after a system request: those Java named, or all of them when it
    // gave no answer (nullptr), so that nothing is forgotten about a file that may be there
    static QStringList notDeletedAfter(const QStringList &paths, const QStringList *javaAnswer);

    // Paths are what the photo strip holds: local paths, file:// or content:// URLs.
    // Ignored while an earlier request is still running.
    Q_INVOKABLE void deleteFiles(const QStringList &paths);
    // Whether these files can be brought back from the device's trash afterwards
    Q_INVOKABLE bool goesToTrash(const QStringList &paths) const;

signals:
    void finished(const QStringList &deleted, int notDeletedCount);
    void busyChanged();

private:
    void finish(const QStringList &paths, const QStringList &notDeleted);
#if defined(Q_OS_ANDROID)
    friend class SystemDeleteReceiver;
    void finishAndroid();

    // Receives the result of the system delete confirmation; lives as long as this object.
    std::unique_ptr<SystemDeleteReceiver> m_systemDeleteReceiver;
    QStringList m_pendingPaths;
#endif

    bool m_busy = false;
};

#endif // DEVICEFILEDELETER_H
