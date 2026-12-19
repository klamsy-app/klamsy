// PermissionsManager.h
#ifndef PERMISSIONSMANAGER_H
#define PERMISSIONSMANAGER_H

#include <QObject>
#include <QString>

class PermissionsManager : public QObject
{
    Q_OBJECT
    // True while a camera (or legacy storage) permission request is in flight.
    Q_PROPERTY(bool permissionRequestPending READ permissionRequestPending
               NOTIFY permissionRequestPendingChanged)
public:
    explicit PermissionsManager(QObject *parent = nullptr);

    bool permissionRequestPending() const { return m_permissionRequestPending; }

    // Requests camera (and on Android < 10, legacy storage) without blocking the UI
    // thread. Emits checkAndRequestPermissionFinished when done. Does not request
    // READ_MEDIA_IMAGES — that is checkAndRequestPhotosPermission for gallery access.
    Q_INVOKABLE void checkAndRequestPermission();

    // Opens this app's page in the system settings (Android); no-op elsewhere.
    Q_INVOKABLE void openAppSettings();

    // Re-check camera (and on Android < 10, legacy storage) without prompting; used when
    // returning from system settings. Does not require READ_MEDIA_IMAGES.
    Q_INVOKABLE void recheckPermission();

    // Requests gallery/media permission (READ_MEDIA_IMAGES on Android 13+, or legacy
    // storage on older Android). Emits photosPermissionFinished when done.
    Q_INVOKABLE void checkAndRequestPhotosPermission();

private:
    void continueAfterCamera(bool cameraGranted);
    void finishPermissionRequest(bool success, const QString &deniedKind);
    void finishPhotosPermission(bool success);
    void requestReadMediaImagesAsync();
    bool checkAndRequestStoragePermissions();
    void setPermissionRequestPending(bool pending);

    bool m_permissionRequestPending = false;

signals:
    // deniedKind: empty on success; "camera" or "photos" when that permission was denied.
    void checkAndRequestPermissionFinished(bool success, const QString &deniedKind);
    void photosPermissionFinished(bool success);
    void permissionRequestPendingChanged();
};

#endif // PERMISSIONSMANAGER_H
