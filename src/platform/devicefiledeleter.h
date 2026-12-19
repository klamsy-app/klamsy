#ifndef DEVICEFILEDELETER_H
#define DEVICEFILEDELETER_H

#include <QObject>
#include <QStringList>

#include <memory>

#if defined(Q_OS_ANDROID)
class SystemDeleteReceiver;
#endif

// Deletes photo files from the device when the user asks for it in the Remove confirmation.
// On desktop each local file is removed. On Android, photos that this app did not create go
// through the system's own delete confirmation (Android 11 and later), so the user confirms
// there too. finished() reports how many files were deleted and how many are still there.
class DeviceFileDeleter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit DeviceFileDeleter(QObject *parent = nullptr);
    ~DeviceFileDeleter() override;

    bool busy() const { return m_busy; }

    // Paths are what the photo strip holds: local paths, file:// or content:// URLs.
    // Ignored while an earlier request is still running.
    Q_INVOKABLE void deleteFiles(const QStringList &paths);

signals:
    void finished(int deletedCount, int notDeletedCount);
    void busyChanged();

private:
    void finish(int total, int notDeleted);
#if defined(Q_OS_ANDROID)
    friend class SystemDeleteReceiver;
    void finishAndroid();

    // Receives the result of the system delete confirmation; lives as long as this object.
    std::unique_ptr<SystemDeleteReceiver> m_systemDeleteReceiver;
    int m_pendingTotal = 0;
#endif

    bool m_busy = false;
};

#endif // DEVICEFILEDELETER_H
