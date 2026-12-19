#ifndef GOOGLECLOUD_H
#define GOOGLECLOUD_H

#include <QString>

#include "cloudapi.h"

class GoogleCloud : public CloudApi {
    Q_OBJECT
public:
    GoogleCloud() : CloudApi() {} // Constructor
    virtual ~GoogleCloud() {} // Destructor

    bool uploadBackup(const QString &filePath, const QString &userName) override;

    void createUser(const QString& email, const QString& invite, const QString& login, std::function<void(bool, QString, QString)> callback) override;

    void sendPin(const QString& email, std::function<void(bool, QString, QString)> callback) override;

    void fetchObjectsInfo(std::function<void(bool, QString, QList<ObjectInfo>)> callback) override;

    void fetchUserSettings(const QString &userId, std::function<void(bool, const QString&, const QJsonObject&)> callback) override;

    void uploadLog(const QString &userId, const QString &filePath, std::function<void(bool, const QString&)> callback) override;

private:
    void handleBackupUploadResponse(QNetworkReply* reply, const QString& filePath);
    void handleCreateUserResponse(QNetworkReply *reply, std::function<void (bool, QString, QString)> callback);
    void handleSendPinResponse(QNetworkReply *reply, std::function<void (bool, QString, QString)> callback);
    void handleFetchObjectsInfoResponse(QNetworkReply *reply, std::function<void (bool, QString, QList<ObjectInfo>)> callback);
    QList<ObjectInfo> parseObjectsInfo(const QJsonArray& jsonArray);
    void processUserSettingsResponse(QNetworkReply *reply);
    void handleFetchUserSettingsResponse(QNetworkReply *reply, std::function<void(bool, const QString&, const QJsonObject&)> callback);
    void handleUploadLogResponse(QNetworkReply *reply, std::function<void(bool, const QString&)> callback);
};

#endif // GOOGLECLOUD_H
