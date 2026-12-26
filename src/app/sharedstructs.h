#ifndef SHAREDSTRUCTS_H
#define SHAREDSTRUCTS_H

#include <QString>
#include <QDateTime>
#include <QJsonObject>

// Photos the app saves
namespace PhotoDefaults {
// JPEG quality runs 0..100, and the default saves at the best
constexpr int minJpegQuality = 0;
constexpr int maxJpegQuality = 100;
// Side, in pixels, of the resized copy of a photo
constexpr int resizedSide = 640;
}

// How many characters of a photo's hash go into its file name
constexpr int fileNameHashChars = 6;

// "Send all updated": photos picked up per run, and how many are sent at a time
constexpr int maxPhotosPerSync = 100;
constexpr int sendBatchSize = 4;
// Larger: each batch is one commit, and the Hub limits how many commits a dataset takes per hour
constexpr int huggingFaceBatchSize = 16;

// Ids of the SendStatus table (SendHistory.SendFileStatus / SendAnnotationStatus)
namespace sendStatus {
enum : int {
    succeeded = 0,
    rescheduled = 1, // failed, to be sent again
    failed = 2,
};
// The comment of an annotation send that succeeded because there was nothing to send
inline const QString nothingToSend = QStringLiteral("No annotations to send");
}

// struct with settings
struct Settings {
    QString googleApiKey;
    QString roboflowApiKey;
    QString googleUrl;
    QString roboflowUrl;
    bool offlineMode {false};
    bool onlineMode {false};
    bool recognizeOnClick {false};
    bool usePreview {false};
    bool useFlash {false};
    bool displayOption1 {false};
    bool displayOption2 {false};

    QString userName;
    int userId = -1;
    QString email;
    QString firstName;
    QString lastName;
    bool loggingEnabled {false};
    bool serviceMode {false};

    float imageQuality {PhotoDefaults::maxJpegQuality};
    int imageWidth {0};
    int imageHeight {0};

    QDateTime userLastLogin;
    QString userReferralCodeHash;

    void fromJson(const QJsonObject& json) {
        qDebug() << "Updating settings from JSON object, keys:" << json.keys();

        googleApiKey = json.value("googleApiKey").toString();
        qDebug() << "googleApiKey set:" << !googleApiKey.isEmpty();

        roboflowApiKey = json.value("roboflowApiKey").toString();
        qDebug() << "roboflowApiKey set:" << !roboflowApiKey.isEmpty();

        googleUrl = json.value("googleUrl").toString();
        qDebug() << "googleUrl set to:" << googleUrl;

        roboflowUrl = json.value("roboflowUrl").toString();
        qDebug() << "roboflowUrl set to:" << roboflowUrl;

        offlineMode = json.value("offlineMode").toBool();
        qDebug() << "offlineMode set to:" << offlineMode;

        onlineMode = json.value("onlineMode").toBool();
        qDebug() << "onlineMode set to:" << onlineMode;

        recognizeOnClick = json.value("recognizeOnClick").toBool();
        qDebug() << "recognizeOnClick set to:" << recognizeOnClick;

        usePreview = json.value("usePreview").toBool();
        qDebug() << "usePreview set to:" << usePreview;

        useFlash = json.value("useFlash").toBool();
        qDebug() << "useFlash set to:" << useFlash;

        displayOption1 = json.value("displayOption1").toBool();
        qDebug() << "displayOption1 set to:" << displayOption1;

        displayOption2 = json.value("displayOption2").toBool();
        qDebug() << "displayOption2 set to:" << displayOption2;

        userName = json.value("userName").toString();
        qDebug() << "userName set:" << !userName.isEmpty();

        userId = json.value("userId").toInt();
        qDebug() << "userId set to:" << userId;

        email = json.value("email").toString();
        qDebug() << "email set:" << !email.isEmpty();

        firstName = json.value("firstName").toString();
        qDebug() << "firstName set to:" << firstName;

        lastName = json.value("lastName").toString();
        qDebug() << "lastName set to:" << lastName;

        loggingEnabled = json.value("loggingEnabled").toBool();
        qDebug() << "loggingEnabled set to:" << loggingEnabled;

        serviceMode = json.value("serviceMode").toBool();
        qDebug() << "serviceMode set to:" << serviceMode;

        imageQuality = static_cast<float>(json.value("imageQuality").toDouble());
        qDebug() << "imageQuality set to:" << imageQuality;

        imageWidth = json.value("imageWidth").toInt();
        qDebug() << "imageWidth set to:" << imageWidth;

        imageHeight = json.value("imageHeight").toInt();
        qDebug() << "imageHeight set to:" << imageHeight;

        userLastLogin = QDateTime::fromString(json.value("userLastLogin").toString(), Qt::ISODate);
        qDebug() << "userLastLogin set to:" << userLastLogin.toString(Qt::ISODate);

        userReferralCodeHash = json.value("userReferralCodeHash").toString();
        qDebug() << "userReferralCodeHash set:" << !userReferralCodeHash.isEmpty();
    }

    QString toString() const {
        QString settingsStr;
        QTextStream stream(&settingsStr);

        stream << "Settings: {"
               << "\ngoogleApiKey: [REDACTED]"
               << ",\nroboflowApiKey: [REDACTED]"
               << ",\ngoogleUrl: " << googleUrl
               << ",\nroboflowUrl: " << roboflowUrl
               << ",\nofflineMode: " << (offlineMode ? "true" : "false")
               << ",\nonlineMode: " << (onlineMode ? "true" : "false")
               << ",\nrecognizeOnClick: " << (recognizeOnClick ? "true" : "false")
               << ",\nusePreview: " << (usePreview ? "true" : "false")
               << ",\nuseFlash: " << (useFlash ? "true" : "false")
               << ",\ndisplayOption1: " << (displayOption1 ? "true" : "false")
               << ",\ndisplayOption2: " << (displayOption2 ? "true" : "false")
               << ",\nuserName: " << userName
               << ",\nuserId: " << userId
               << ",\nemail: " << email
               << ",\nfirstName: " << firstName
               << ",\nlastName: " << lastName
               << ",\nloggingEnabled: " << (loggingEnabled ? "true" : "false")
               << ",\nserviceMode: " << (serviceMode ? "true" : "false")
               << ",\nimageQuality: " << imageQuality
               << ",\nimageWidth: " << imageWidth
               << ",\nimageHeight: " << imageHeight
               << ",\nuserLastLogin: " << userLastLogin.toString(Qt::ISODate)
               << ",\nuserReferralCodeHash: [REDACTED]" // Consider security for sensitive data
               << "\n}";

        return settingsStr;
    }

};

struct UserRecord {
    int userId = -1;
    QString userName;
    QString email;
    QString firstName;
    QString lastName;
    QString lastAction;
    QString firstAction;
};

struct FileRecord {
    int fileID = -1;
    int userID = -1;
    QString fileName;
    QString fileHash;
    QDateTime updateDate;
};

struct AnnotationRecord {
    int annotationID = -1;
    int userID = -1;
    int fileID = -1;
    QString annotationName;
    QString annotationXML;
    QDateTime updateDate;
    QString packID; // the model pack the annotation was made with; empty: made before packs could be switched, so with the built-in pack
};

struct FileHistoryRecord {
    int userID = -1;
    int fileID = -1;
    QString action;
    QDateTime actionDate;
};

struct AnnotationsHistoryRecord {
    int userID = -1;
    int annotationID = -1;
    QString action;
    QDateTime actionDate;
};

struct ObjectInfo {
    int objectClass = -1;
    QString name;
    QString description;
};

struct SendHistoryRecord {
    int sendID;
    int fileID;
    QString fileHash;
    QString sendFileName;
    QDateTime sendFileDate;
    int sendFileStatus;
    QString sendFileComment;
    QDateTime sendAnnotationDate;
    int sendAnnotationStatus;
    QString sendAnnotationComment;

    SendHistoryRecord() : sendID(-1), fileID(-1), sendFileStatus(-1), sendAnnotationStatus(-1) {}

    QString toString() const {
        return QString("SendID: %1, FileID: %2, FileHash: '%3', SendFileName: '%4', SendFileDate: '%5', SendFileStatus: %6, "
                       "SendFileComment: '%7', SendAnnotationDate: '%8', SendAnnotationStatus: %9, SendAnnotationComment: '%10'")
            .arg(sendID)
            .arg(fileID)
            .arg(fileHash)
            .arg(sendFileName)
            .arg(sendFileDate.toString(Qt::ISODate))
            .arg(sendFileStatus)
            .arg(sendFileComment)
            .arg(sendAnnotationDate.toString(Qt::ISODate))
            .arg(sendAnnotationStatus)
            .arg(sendAnnotationComment);
    }
};

#endif // SHAREDSTRUCTS_H
