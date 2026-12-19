#ifndef CLOUDAPI_H
#define CLOUDAPI_H

#include <QString>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include "sharedstructs.h"

class CloudApi : public QObject
{
    Q_OBJECT
public:
    virtual ~CloudApi() {}

    virtual bool uploadBackup(const QString &filePath, const QString &userName) = 0;
    virtual void createUser(const QString& email, const QString& invite, const QString& login, std::function<void(bool, QString, QString)> callback) = 0;
    virtual void sendPin(const QString& email, std::function<void(bool, QString, QString)> callback) = 0;
    virtual void fetchObjectsInfo(std::function<void(bool, QString, QList<ObjectInfo>)> callback) = 0;
    virtual void fetchUserSettings(const QString &userId, std::function<void(bool, const QString&, const QJsonObject&)> callback) = 0;
    virtual void uploadLog(const QString &userId, const QString &filePath, std::function<void(bool, const QString&)> callback) = 0;

protected:
    QNetworkAccessManager* networkManager;

    CloudApi() {
        networkManager = new QNetworkAccessManager();
    }

signals:
    void uploadBackupStarted();
    void uploadBackupFinished(QString);
    void createUserStarted();
    void createUserFinished(QString);
    void sendPinStarted();
    void sendPinFinished(QString);
    void userCreationFinished(bool success, const QString &message, const QString &referral);
    void pinSendingFinished(bool success, const QString &message, const QString &pin);
    void objectsInfoFetched(QList<ObjectInfo> objectsInfo);
    void userSettingsFetched(bool success, const QJsonObject &settings);
};

#endif // CLOUDAPI_H
