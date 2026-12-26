#ifndef DEVICEFILEDELETER_H
#define DEVICEFILEDELETER_H

#include <QObject>
#include <QStringList>

#include <functional>
#include <memory>

#if defined(Q_OS_ANDROID)
class SystemDeleteReceiver;
#endif

// Takes photo files off the device when the user asks for it: to the trash where there is one.
// On Android, photos that this app did not create go through the system's own confirmation
// (Android 11 and later), so the user confirms there too. finished() names the files that are
// gone and counts those still there; nothing else may be forgotten about a photo before it.
// A desktop disk may have no trash: finished() then also names the files the trash refused, and
// only deleteRefusedForGood(), once the user agrees, removes them.
class DeviceFileDeleter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    // `toTrash`, if given, moves a desktop file to the trash in place of QFile::moveToTrash()
    explicit DeviceFileDeleter(QObject *parent = nullptr, std::function<bool(const QString &)> toTrash = {});
    ~DeviceFileDeleter() override;

    bool busy() const { return m_busy; }

    // The files still there after a system request: those Java named, or all of them when it
    // gave no answer (nullptr), so that nothing is forgotten about a file that may be there
    static QStringList notDeletedAfter(const QStringList &paths, const QStringList *javaAnswer);

    // Paths are what the photo strip holds: local paths, file:// or content:// URLs.
    // Ignored while an earlier request is still running.
    Q_INVOKABLE void deleteFiles(const QStringList &paths);
    // Removes what the last deleteFiles() could not move to the trash. They cannot be brought back
    Q_INVOKABLE void deleteRefusedForGood();
    // Whether these files can be brought back from the device's trash afterwards
    Q_INVOKABLE bool goesToTrash(const QStringList &paths) const;

signals:
    void finished(const QStringList &deleted, int notDeletedCount, const QStringList &refusedByTrash);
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

    std::function<bool(const QString &)> m_toTrash;
    QStringList m_refused;
    bool m_busy = false;
};

#endif // DEVICEFILEDELETER_H
