#include "googlecloud.h"

#include <QFile>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QIODevice>
#include <QDebug>

#include "cloudconfig.h"

#include <QFile>
#include <QHttpMultiPart>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantMap>
#include <QTimer>

bool GoogleCloud::uploadBackup(const QString &filePath, const QString &userName) {
    qDebug() << "GoogleCloud::uploadBackup: " << filePath;
    qDebug() << "GoogleCloud::uploadBackup: Uploading to Google Cloud";
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Could not open file of DB for reading:" << filePath;
        return false;
    }

    QByteArray fileContent = file.readAll();
    file.close();

    QUrl url = CloudConfig::endpoint(QStringLiteral("database"));
    if (url.isEmpty()) {
        qDebug() << "GoogleCloud::uploadBackup: cloud is not configured";
        return false;
    }
    QNetworkRequest request(url);

    // Set any required headers, e.g., for authentication
    request.setHeader(QNetworkRequest::ContentTypeHeader, QVariant("text/plain"));

    // Add query parameters if needed
    QUrlQuery query;
    query.addQueryItem("username", userName);
    url.setQuery(query);
    request.setUrl(url);

    QNetworkReply* reply = networkManager->post(request, fileContent);
    connect(reply, &QNetworkReply::finished, this, [reply, this, filePath]() {
        qDebug() << "GoogleCloud::uploadBackup inside lambda: " << filePath;
        handleBackupUploadResponse(reply, filePath);
    });

    emit uploadBackupStarted();
    return true;
}
void GoogleCloud::handleBackupUploadResponse(QNetworkReply* reply, const QString& filePath) {
    qDebug() << "GoogleCloud::handleBackupUploadResponse: " << filePath;
    if (!reply) {
        qDebug() << "GoogleCloud::handleBackupUploadResponse reply is null";
        return;
    }
    QString responseString = reply->readAll();
    QJsonDocument jsonResponse = QJsonDocument::fromJson(responseString.toUtf8());
    QJsonObject jsonObject = jsonResponse.object();

    if (reply->error() == QNetworkReply::NoError) {
        // Check for success status in the JSON response
        if (jsonObject["status"].toString() == "Success") {
            // Extract the db_file_name if needed
            QString dbFileName = jsonObject["db_file_name"].toString();
            qDebug() << "Successfully uploaded backup:" << filePath << " | " << dbFileName;
            emit uploadBackupFinished(tr("Success: DB file uploaded successfully. File: ") + dbFileName);
        } else {
            // Handle case where status is not Success but no error from QNetworkReply
            QString errorMessage = tr("Error: ");
            if (jsonObject.contains("type") && jsonObject.contains("message")) {
                errorMessage += jsonObject["type"].toString() + " - " + jsonObject["message"].toString();
            } else {
                errorMessage += tr("Failed to upload backup with network error.");
            }
            qDebug() << "Operation completed but with unexpected response:" << errorMessage;
            emit uploadBackupFinished(tr("Unexpected response: ") + responseString);
        }
    } else {
        // Handle HTTP or network errors
        qDebug() << "Failed to upload backup:" << reply->errorString();

        // Construct an error message from the JSON response
        QString errorMessage = tr("Error: ");
        if (jsonObject.contains("type") && jsonObject.contains("message")) {
            errorMessage += jsonObject["type"].toString() + " - " + jsonObject["message"].toString();
        } else {
            errorMessage += tr("Failed to upload backup with network error.");
        }
        emit uploadBackupFinished(errorMessage);
    }
    reply->deleteLater();
}

void GoogleCloud::createUser(const QString& email, const QString& invite, const QString& login, std::function<void(bool, QString, QString)> callback) {
    qDebug() << "GoogleCloud::createUser";

    const QUrl url = CloudConfig::endpoint(QStringLiteral("createUser"));
    if (url.isEmpty()) {
        callback(false, tr("The cloud is not configured."), "");
        return;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject jsonPayload;
    jsonPayload["email"] = email;
    jsonPayload["password"] = "TODO_GET_RID_OF_PASSWORD"; // Consider securely handling passwords
    jsonPayload["login"] = login;
    jsonPayload["parent_hash"] = invite;
    QJsonDocument jsonDoc(jsonPayload);

    qDebug() << "sending request";

    QNetworkReply* reply = networkManager->post(request, jsonDoc.toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        handleCreateUserResponse(reply, callback);
    });

    qDebug() << "reply = " << reply;
    emit createUserStarted();
}

void GoogleCloud::handleCreateUserResponse(QNetworkReply* reply, std::function<void(bool, QString, QString)> callback) {
    qDebug() << "handleCreateUserResponse...";
    // Ensure the reply is not null and prevent potential access violations
    if (!reply) {
        qDebug() << "GoogleCloud::handleCreateUserResponse reply is null";
        callback(false, "Network reply handleCreateUserResponse is null.", "");
        return;
    }

    qDebug() << "getting json";
    QString responseString = reply->readAll();
    QJsonDocument jsonResponse = QJsonDocument::fromJson(responseString.toUtf8());
    QJsonObject jsonObject = jsonResponse.object();

    if (reply->error() == QNetworkReply::NoError) {

        qDebug() << "reply->error() == QNetworkReply::NoError";
        // Check for success status in the JSON response
        if (jsonObject["status"].toString() == "Success") {
            // Optionally extract additional info from the response if needed
            qDebug() << "Successfully created user.";
            callback(true, "User created successfully.", jsonObject["referral_hash"].toString()); // Invoke callback with success, return referral link for inviting other users
        } else {
            // Handle case where status is not Success
            qDebug() << "Operation completed but with unexpected response:" << responseString;
            callback(false, "Unexpected response: " + responseString, ""); // Invoke callback with failure
        }
    } else {
        // Handle HTTP or network errors
        qDebug() << "Failed to create user:" << reply->errorString();
        // Construct an error message from the JSON response
        QString errorMessage = tr("Error: ");
        if (jsonObject.contains("type") && jsonObject.contains("message")) {
            errorMessage += jsonObject["type"].toString() + " - " + jsonObject["message"].toString();
        } else {
            errorMessage += tr("Failed to create user with network error.");
        }
        emit createUserFinished(errorMessage);
        callback(false, tr("Unexpected response: ") + errorMessage, ""); // Invoke callback with failure
    }
    reply->deleteLater();
}

void GoogleCloud::sendPin(const QString& email, std::function<void(bool, QString, QString)> callback) {
    qDebug() << "GoogleCloud::sendPin";

    const QUrl url = CloudConfig::endpoint(QStringLiteral("sendPin"));
    if (url.isEmpty()) {
        callback(false, tr("The cloud is not configured."), "");
        return;
    }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject jsonPayload;
    jsonPayload["email"] = email;
    QJsonDocument jsonDoc(jsonPayload);

    qDebug() << "sending request for Pin";

    QNetworkReply* reply = networkManager->post(request, jsonDoc.toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        handleSendPinResponse(reply, callback);
    });

    qDebug() << "reply sendPin: " << reply;
    emit sendPinStarted();
}

void GoogleCloud::handleSendPinResponse(QNetworkReply* reply, std::function<void(bool, QString, QString)> callback) {
    qDebug() << "handleSendPinResponse...";
    // Ensure the reply is not null and prevent potential access violations
    if (!reply) {
        qDebug() << "GoogleCloud::handleSendPinResponse reply is null";
        callback(false, "Network reply handleSendPinResponse is null.", "");
        return;
    }

    qDebug() << "getting json";
    QString responseString = reply->readAll();
    QJsonDocument jsonResponse = QJsonDocument::fromJson(responseString.toUtf8());
    QJsonObject jsonObject = jsonResponse.object();

    if (reply->error() == QNetworkReply::NoError) {
        qDebug() << "reply->error() == QNetworkReply::NoError";
        // Check for success status in the JSON response
        if (jsonObject["status"].toString() == "Success") {
            // Optionally extract additional info from the response if needed
            qDebug() << "Successfully got pin.";
            callback(true, "Pin sent successfully.", jsonObject["pin"].toString()); // Invoke callback with success, return referral link for inviting other users
        } else {
            // Handle case where status is not Success
            qDebug() << "Operation completed but with unexpected response:" << responseString;
            callback(false, "Unexpected response: " + responseString, ""); // Invoke callback with failure
        }
    } else {
        // Handle HTTP or network errors
        qDebug() << "Failed to get pin:" << reply->errorString();
        // Construct an error message from the JSON response
        QString errorMessage = tr("Error: ");
        if (jsonObject.contains("type") && jsonObject.contains("message")) {
            errorMessage += jsonObject["type"].toString() + " - " + jsonObject["message"].toString();
        } else {
            errorMessage += tr("Failed to send pin with network error.");
        }
        emit sendPinFinished(errorMessage);
        callback(false, tr("Unexpected response: ") + errorMessage, ""); // Invoke callback with failure
    }
    reply->deleteLater();
}

void GoogleCloud::fetchObjectsInfo(std::function<void(bool, QString, QList<ObjectInfo>)> callback) {
    const QUrl url = CloudConfig::endpoint(QStringLiteral("objectsList"));
    if (url.isEmpty()) {
        callback(false, tr("The cloud is not configured."), {});
        return;
    }
    QNetworkRequest request(url);

    QNetworkReply* reply = networkManager->get(request);

    connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        this->handleFetchObjectsInfoResponse(reply, callback);
    });
}
/*
QList<ObjectInfo> GoogleCloud::parseObjectsInfo(const QString& json) {
    // Implementation depends on your JSON structure
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    // Parse the document into QList<ObjectInfo>
    QList<ObjectInfo> objectsInfo;

    // Example parsing logic
    QJsonArray objectsArray = doc.array();
    QJsonObject jsonObject = doc.object();
    for (const QJsonValue &value : objectsArray) {
        qDebug() << "Current object:" << value;
        QJsonObject obj = value.toObject();
        ObjectInfo info;
        info.objectClass = obj["class"].toInt();
        info.name = obj["name"].toString();
        info.description = obj["description"].toString();
        objectsInfo.append(info);
    }
    qDebug() << "Print objectsArray:";
    for (const ObjectInfo& info : objectsInfo) {
        qDebug() << info.objectClass << ": " << info.name << " - " << info.description;
    }
    return objectsInfo;
}

void GoogleCloud::handleFetchObjectsInfoResponse(QNetworkReply* reply, std::function<void(bool, QString, QList<ObjectInfo>)> callback) {
    if (!reply) {
        callback(false, "Network reply is null.", {});
        return;
    }

    if (reply->error() == QNetworkReply::NoError) {
        QString responseString = reply->readAll();
        QList<ObjectInfo> objectsInfoList = parseObjectsInfo(responseString);

        callback(true, "Objects info fetched successfully.", objectsInfoList);
    } else {
        QString errorString = reply->errorString();
        callback(false, "Failed to fetch objects info: " + errorString, {});
    }

    reply->deleteLater();
}*/

void GoogleCloud::handleFetchObjectsInfoResponse(QNetworkReply* reply, std::function<void(bool, QString, QList<ObjectInfo>)> callback) {
    if (!reply) {
        qDebug() << "GoogleCloud::handleFetchObjectsInfoResponse reply is null";
        callback(false, "No Reply from cloud", {});
        return;
    }

    auto response = reply->readAll();
    QJsonDocument jsonResponse = QJsonDocument::fromJson(response);
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        qDebug() << "Network error:" << reply->errorString();
        callback(false,  "Network error:" + reply->errorString(), {});
        return;
    }

    if (!jsonResponse.isObject()) {
        qDebug() << "Invalid JSON response";
        callback(false, "Invalid JSON response", {});
        return;
    }

    QJsonObject jsonObject = jsonResponse.object();
    QString status = jsonObject["status"].toString();
    if (status != "Success") {
        qDebug() << "Error fetching objects info:" << jsonObject["message"].toString();
        callback(false, "Error fetching objects info: " + jsonObject["message"].toString(), {});
        return;
    }

    // Assuming the payload is a string containing a JSON array
    QString payloadString = jsonObject["payload"].toString();
    QJsonDocument payloadJson = QJsonDocument::fromJson(payloadString.toUtf8());
    if (!payloadJson.isArray()) {
        qDebug() << "Payload is not a valid JSON array";
        callback(false, "Failed to fetch objects info: ", {});
        return;
    }

    // Now parse the JSON array
    QList<ObjectInfo> objectsInfoList = parseObjectsInfo(payloadJson.array());
    callback(true, "Successfully got data", objectsInfoList);
}

QList<ObjectInfo> GoogleCloud::parseObjectsInfo(const QJsonArray& jsonArray) {
    QList<ObjectInfo> objectsInfoList;

    for (const QJsonValue &value : jsonArray) {
        QJsonObject obj = value.toObject();
        ObjectInfo info;
        info.objectClass = obj["class"].toInt();
        info.name = obj["name"].toString();
        info.description = obj["description"].toString();
        objectsInfoList.append(info);
    }

    return objectsInfoList;
}

void GoogleCloud::fetchUserSettings(const QString &userId, std::function<void(bool, const QString&, const QJsonObject&)> callback) {
    const QUrl url = CloudConfig::endpoint(QStringLiteral("userSettings"));
    if (url.isEmpty()) {
        callback(false, tr("The cloud is not configured."), {});
        return;
    }
    QNetworkRequest request(url);

    // Assuming you send userId as a part of the URL or in headers/body as per your API requirements
    // Modify this part as needed to fit your API design
    QJsonObject json;
    json["userId"] = userId;
    QJsonDocument doc(json);
    QByteArray data = doc.toJson();

    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply* reply = networkManager->post(request, data);

    connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        this->handleFetchUserSettingsResponse(reply, callback);
    });
}

void GoogleCloud::handleFetchUserSettingsResponse(QNetworkReply *reply, std::function<void(bool, const QString&, const QJsonObject&)> callback) {
    if (!reply) {
        qDebug() << "GoogleCloud::handleFetchUserSettingsResponse reply is null";
        callback(false, "No Reply from cloud", {});
        return;
    }

    if (reply->error() == QNetworkReply::NoError) {
        QByteArray responseBytes = reply->readAll();
        QJsonDocument jsonDoc = QJsonDocument::fromJson(responseBytes);
        QJsonObject jsonObj = jsonDoc.object();

        // Extract the "message" field from the JSON object
        QString message = jsonObj.value("message").toString();

        callback(true, message, jsonObj);
    } else {
        // In case of error, the errorString is used as the message
        callback(false, reply->errorString(), QJsonObject());
    }

    reply->deleteLater();
}

// TODO make upload File common function and use it for DB and Log, others, use endpoints as e.g. enums values that can be sent to the function
void GoogleCloud::uploadLog(const QString &userId, const QString &filePath, std::function<void(bool, const QString&)> callback) {
    qDebug() << "GoogleCloud::uploadLog: " << filePath;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Could not open file of LOG for reading:" << filePath;
        callback(false, "Could not open file of LOG for reading:" + filePath);
    }

    QByteArray fileContent = file.readAll();
    file.close();

    QUrl url = CloudConfig::endpoint(QStringLiteral("uploadLog"));
    if (url.isEmpty()) {
        callback(false, tr("The cloud is not configured."));
        return;
    }
    QNetworkRequest request(url);

    request.setHeader(QNetworkRequest::ContentTypeHeader, QVariant("text/plain"));

    QUrlQuery query;
    query.addQueryItem("username", userId);
    url.setQuery(query);
    request.setUrl(url);

    QNetworkReply* reply = networkManager->post(request, fileContent);

    connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        this->handleUploadLogResponse(reply, callback);
    });
}

void GoogleCloud::handleUploadLogResponse(QNetworkReply *reply, std::function<void(bool, const QString&)> callback) {
    if (!reply) {
        qDebug() << "GoogleCloud::handleUploadLogResponse reply is null";
        callback(false, "No Reply from cloud");
        return;
    }

    if (reply->error() == QNetworkReply::NoError) {
        QByteArray responseBytes = reply->readAll();
        QJsonDocument jsonDoc = QJsonDocument::fromJson(responseBytes);
        QJsonObject jsonObj = jsonDoc.object();

        // Extract the "message" field from the JSON object
        QString message = jsonObj.value("message").toString();

        callback(true, message);
    } else {
        // In case of error, the errorString is used as the message
        callback(false, reply->errorString());
    }

    reply->deleteLater();
}
