// PermissionsManager.cpp
#include "permissionsmanager.h"

#include <QCoreApplication>
#include <QOperatingSystemVersion>
#include <QPermissions>

#if defined(Q_OS_ANDROID)
#include "javanativeutils.h"
#include <QtCore/private/qandroidextras_p.h>
#include <QFutureWatcher>
#include <QJniObject>
#endif

#if defined(Q_OS_ANDROID)
namespace {
// Android 10 (API 29) brought scoped storage; Android 13 (API 33) replaced the storage
// permissions with READ_MEDIA_IMAGES. Android 14 (API 34) adds partial photo access.
constexpr int scopedStorageAndroid = 10;
constexpr int readMediaImagesAndroid = 13;
constexpr int partialPhotoAccessAndroid = 14;
const QString readMediaImagesPermission = QStringLiteral("android.permission.READ_MEDIA_IMAGES");
const QString readMediaVisualUserSelectedPermission =
    QStringLiteral("android.permission.READ_MEDIA_VISUAL_USER_SELECTED");
}
#endif

PermissionsManager::PermissionsManager(QObject *parent) : QObject(parent)
{
}

void PermissionsManager::setPermissionRequestPending(bool pending)
{
    if (m_permissionRequestPending == pending)
        return;
    m_permissionRequestPending = pending;
    emit permissionRequestPendingChanged();
}

void PermissionsManager::finishPermissionRequest(bool success, const QString &deniedKind)
{
    setPermissionRequestPending(false);
    emit checkAndRequestPermissionFinished(success, deniedKind);
}

void PermissionsManager::finishPhotosPermission(bool success)
{
    emit photosPermissionFinished(success);
}

void PermissionsManager::checkAndRequestPermission()
{
#if defined(Q_OS_ANDROID)
    qDebug() << "[PermissionsManager::checkAndRequestPermission], OS version: "
             << QOperatingSystemVersion::current();

    const QCameraPermission cameraPermission;
    const auto status = qApp->checkPermission(cameraPermission);
    if (status == Qt::PermissionStatus::Granted) {
        qDebug() << "[checkAndRequestPermission CAMERA]: already granted";
        continueAfterCamera(true);
        return;
    }

    qDebug() << "CAMERA permission not granted. Requesting (non-blocking)...";
    setPermissionRequestPending(true);
    qApp->requestPermission(cameraPermission, this, [this](const QPermission &permission) {
        const bool granted = permission.status() == Qt::PermissionStatus::Granted;
        qDebug() << "[checkAndRequestPermission CAMERA] after request:" << granted;
        continueAfterCamera(granted);
    });
#else
    finishPermissionRequest(true, {});
#endif
}

void PermissionsManager::recheckPermission()
{
#if defined(Q_OS_ANDROID)
    const QCameraPermission cameraPermission;
    if (qApp->checkPermission(cameraPermission) != Qt::PermissionStatus::Granted) {
        finishPermissionRequest(false, QStringLiteral("camera"));
        return;
    }
    // Pre-scoped-storage Android still needs legacy storage to save captures.
    if (QOperatingSystemVersion::currentType() == QOperatingSystemVersion::Android
        && QOperatingSystemVersion::current()
            < QOperatingSystemVersion(QOperatingSystemVersion::Android, scopedStorageAndroid, 0)) {
        const auto readStatus =
            QtAndroidPrivate::checkPermission(QStringLiteral("android.permission.READ_EXTERNAL_STORAGE"))
                .result();
        const auto writeStatus =
            QtAndroidPrivate::checkPermission(QStringLiteral("android.permission.WRITE_EXTERNAL_STORAGE"))
                .result();
        if (readStatus != QtAndroidPrivate::Authorized
            || writeStatus != QtAndroidPrivate::Authorized) {
            finishPermissionRequest(false, QStringLiteral("photos"));
            return;
        }
    }
    finishPermissionRequest(true, {});
#else
    finishPermissionRequest(true, {});
#endif
}

void PermissionsManager::checkAndRequestPhotosPermission()
{
#if defined(Q_OS_ANDROID)
    if (QOperatingSystemVersion::currentType() == QOperatingSystemVersion::Android
        && QOperatingSystemVersion::current()
            < QOperatingSystemVersion(QOperatingSystemVersion::Android, scopedStorageAndroid, 0)) {
        const bool granted = checkAndRequestStoragePermissions();
        finishPhotosPermission(granted);
        return;
    }
    if (QOperatingSystemVersion::currentType() == QOperatingSystemVersion::Android
        && QOperatingSystemVersion::current()
            >= QOperatingSystemVersion(QOperatingSystemVersion::Android, readMediaImagesAndroid,
                                       0)) {
        requestReadMediaImagesAsync();
        return;
    }
    finishPhotosPermission(true);
#else
    finishPhotosPermission(true);
#endif
}

void PermissionsManager::continueAfterCamera(bool cameraGranted)
{
#if defined(Q_OS_ANDROID)
    if (!cameraGranted) {
        finishPermissionRequest(false, QStringLiteral("camera"));
        return;
    }
    if (QOperatingSystemVersion::currentType() == QOperatingSystemVersion::Android
        && QOperatingSystemVersion::current()
            < QOperatingSystemVersion(QOperatingSystemVersion::Android, scopedStorageAndroid, 0)) {
        const bool granted = checkAndRequestStoragePermissions();
        qDebug() << "[checkAndRequestPermission WRITE_EXTERNAL_STORAGE/READ_EXTERNAL_STORAGE]: "
                 << granted;
        finishPermissionRequest(granted, granted ? QString() : QStringLiteral("photos"));
        return;
    }
    // Camera alone is enough to start the preview; gallery media permission is separate.
    finishPermissionRequest(true, {});
#else
    Q_UNUSED(cameraGranted);
    finishPermissionRequest(true, {});
#endif
}

#if defined(Q_OS_ANDROID)
void PermissionsManager::requestReadMediaImagesAsync()
{
    const auto already = QtAndroidPrivate::checkPermission(readMediaImagesPermission);
    // checkPermission's future is typically ready immediately; still avoid blocking .result()
    // on the request path below.
    auto *checkWatcher = new QFutureWatcher<QtAndroidPrivate::PermissionResult>(this);
    connect(checkWatcher, &QFutureWatcher<QtAndroidPrivate::PermissionResult>::finished, this,
            [this, checkWatcher]() {
                const auto status = checkWatcher->result();
                checkWatcher->deleteLater();
                if (status == QtAndroidPrivate::Authorized) {
                    qDebug() << "READ_MEDIA_IMAGES already granted";
                    finishPhotosPermission(true);
                    return;
                }
                // Android 14+: "Selected photos" grants READ_MEDIA_VISUAL_USER_SELECTED only.
                if (QOperatingSystemVersion::current()
                    >= QOperatingSystemVersion(QOperatingSystemVersion::Android,
                                               partialPhotoAccessAndroid, 0)) {
                    const auto selected =
                        QtAndroidPrivate::checkPermission(readMediaVisualUserSelectedPermission)
                            .result();
                    if (selected == QtAndroidPrivate::Authorized) {
                        qDebug() << "READ_MEDIA_VISUAL_USER_SELECTED already granted";
                        finishPhotosPermission(true);
                        return;
                    }
                }
                qDebug() << "READ_MEDIA_IMAGES permission Denied. Requesting (non-blocking)...";
                auto *reqWatcher = new QFutureWatcher<QtAndroidPrivate::PermissionResult>(this);
                connect(reqWatcher, &QFutureWatcher<QtAndroidPrivate::PermissionResult>::finished,
                        this, [this, reqWatcher]() {
                            bool granted = reqWatcher->result() == QtAndroidPrivate::Authorized;
                            reqWatcher->deleteLater();
                            if (!granted
                                && QOperatingSystemVersion::current()
                                    >= QOperatingSystemVersion(QOperatingSystemVersion::Android,
                                                               partialPhotoAccessAndroid, 0)) {
                                granted = QtAndroidPrivate::checkPermission(
                                              readMediaVisualUserSelectedPermission)
                                              .result()
                                    == QtAndroidPrivate::Authorized;
                            }
                            qDebug() << "READ_MEDIA_IMAGES after request:" << granted;
                            finishPhotosPermission(granted);
                        });
                reqWatcher->setFuture(QtAndroidPrivate::requestPermission(readMediaImagesPermission));
            });
    checkWatcher->setFuture(already);
}
#else
void PermissionsManager::requestReadMediaImagesAsync()
{
}
#endif

void PermissionsManager::openAppSettings()
{
#if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    if (!activity.isValid()) {
        qDebug() << "openAppSettings: no Activity";
        return;
    }
    QJniObject context = activity.callObjectMethod("getApplicationContext",
                                                   "()Landroid/content/Context;");
    if (!context.isValid()) {
        qDebug() << "openAppSettings: no Context";
        return;
    }
    QJniObject::callStaticMethod<void>(
        fileUtilsClass,
        "openApplicationSettings",
        "(Landroid/content/Context;)V",
        context.object<jobject>());
#endif
}

bool PermissionsManager::checkAndRequestStoragePermissions()
{
    bool granted = true;
#if defined(Q_OS_ANDROID)
    qDebug() << "[PermissionsManager::checkAndRequestStoragePermissions]";

    auto writePermission =
        QtAndroidPrivate::checkPermission(QString("android.permission.READ_EXTERNAL_STORAGE")).result();
    if (writePermission != QtAndroidPrivate::Authorized) {
        qDebug() << "READ_EXTERNAL_STORAGE permission Denied. Requesting...";
        writePermission =
            QtAndroidPrivate::requestPermission(QString("android.permission.READ_EXTERNAL_STORAGE"))
                .result();
        if (writePermission == QtAndroidPrivate::Denied) {
            qDebug() << "READ_EXTERNAL_STORAGE permission Denied after request.";
            granted = false;
        }
    }

    if (granted) {
        auto readPermission =
            QtAndroidPrivate::checkPermission(QString("android.permission.WRITE_EXTERNAL_STORAGE"))
                .result();
        if (readPermission != QtAndroidPrivate::Authorized) {
            qDebug() << "WRITE_EXTERNAL_STORAGE permission Denied. Requesting...";
            readPermission = QtAndroidPrivate::requestPermission(
                                 QString("android.permission.WRITE_EXTERNAL_STORAGE"))
                                 .result();
            if (readPermission == QtAndroidPrivate::Denied) {
                qDebug() << "WRITE_EXTERNAL_STORAGE permission Denied after request.";
                granted = false;
            }
        }
    }

    qDebug() << "Storage permissions granted:" << granted;
#endif
    return granted;
}
