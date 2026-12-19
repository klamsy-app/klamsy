#ifndef SETTINGSMANAGER_H
#define SETTINGSMANAGER_H

#include <QObject>
#include <QSettings>
#include <QPointer>
#include <QFile>
#include <QStandardPaths>

#include "sharedstructs.h"
#include "sqldatamanager.h"

// Message handler that redirects qDebug, qInfo, qWarning, qCritical, and qFatal output to a file.
static void customMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    qDebug() << "Setting customMessageHandler";
    QFile logFile("log.txt"); // Change the filename or path as needed
    if (!logFile.open(QIODevice::Append | QIODevice::Text))
    {
        qDebug() << "log.txt is not opened";
        return;
    }

    QTextStream out(&logFile);
    out << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz ");
    switch (type) {
    case QtDebugMsg:
        out << "DBG: ";
        break;
    case QtInfoMsg:
        out << "INF: ";
        break;
    case QtWarningMsg:
        out << "WRN: ";
        break;
    case QtCriticalMsg:
        out << "CRT: ";
        break;
    case QtFatalMsg:
        out << "FTL: ";
        break;
    }
    out << context.category << ": " << msg << "\n";
    logFile.flush(); // Make sure the information is written to the file immediately
}

// Do nothing for the messages
static void voidMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg) {
    qDebug() << "Setting voidMessageHandler";
    Q_UNUSED(type)
    Q_UNUSED(context)
    Q_UNUSED(msg)
}


class SettingsManager : public QObject
{
    Q_OBJECT

public:
    explicit SettingsManager(QObject* parent = nullptr);

    Q_INVOKABLE void saveSettings();
    Q_INVOKABLE void loadSettings(bool isFromQml = false);

    Q_PROPERTY(QString googleApiKey READ googleApiKey WRITE setGoogleApiKey NOTIFY googleApiKeyChanged)
    Q_PROPERTY(QString roboflowApiKey READ roboflowApiKey WRITE setRoboflowApiKey NOTIFY roboflowApiKeyChanged)
    Q_PROPERTY(QString googleUrl READ googleUrl WRITE setGoogleUrl NOTIFY googleUrlChanged)
    Q_PROPERTY(QString roboflowUrl READ roboflowUrl WRITE setRoboflowUrl NOTIFY roboflowUrlChanged)

    Q_PROPERTY(bool offlineMode READ offlineMode WRITE setOfflineMode NOTIFY offlineModeChanged)
    Q_PROPERTY(bool onlineMode READ onlineMode WRITE setOnlineMode NOTIFY onlineModeChanged)
    Q_PROPERTY(bool recognizeOnClick READ recognizeOnClick WRITE setRecognizeOnClick NOTIFY recognizeOnClickChanged)
    Q_PROPERTY(bool usePreview READ usePreview WRITE setUsePreview NOTIFY usePreviewChanged)
    Q_PROPERTY(bool useFlash READ useFlash WRITE setUseFlash NOTIFY useFlashChanged)
    Q_PROPERTY(bool displayOption1 READ displayOption1 WRITE setDisplayOption1 NOTIFY displayOption1Changed)
    Q_PROPERTY(bool displayOption2 READ displayOption2 WRITE setDisplayOption2 NOTIFY displayOption2Changed)

    Q_PROPERTY(QString userName READ userName WRITE setUserName NOTIFY userNameChanged)
    Q_PROPERTY(int userId READ userId WRITE setUserId NOTIFY userIdChanged)
    Q_PROPERTY(QString email READ email WRITE setEmail NOTIFY emailChanged)
    Q_PROPERTY(QString firstName READ firstName WRITE setFirstName NOTIFY firstNameChanged)
    Q_PROPERTY(QString lastName READ lastName WRITE setLastName NOTIFY lastNameChanged)

    Q_PROPERTY(bool loggingEnabled READ loggingEnabled WRITE setLoggingEnabled NOTIFY loggingEnabledChanged)
    Q_PROPERTY(bool serviceMode READ serviceMode WRITE setServiceMode NOTIFY serviceModeChanged)


    Q_PROPERTY(int imageQuality READ imageQuality WRITE setImageQuality NOTIFY imageQualityChanged)
    Q_PROPERTY(int imageWidth READ imageWidth WRITE setImageWidth NOTIFY imageSizeChanged)
    Q_PROPERTY(int imageHeight READ imageHeight WRITE setImageHeight NOTIFY imageSizeChanged)

    Q_PROPERTY(QDateTime userLastLogin READ userLastLogin WRITE setUserLastLogin NOTIFY userLastLoginChanged)
    Q_PROPERTY(QString userReferralCodeHash READ userReferralCodeHash WRITE setUserReferralCodeHash NOTIFY userReferralCodeHashChanged)


signals:
    void googleApiKeyChanged();
    void roboflowApiKeyChanged();
    void googleUrlChanged();
    void roboflowUrlChanged();
    void offlineModeChanged();
    void onlineModeChanged();
    void recognizeOnClickChanged();
    void usePreviewChanged();
    void useFlashChanged();
    void displayOption1Changed();
    void displayOption2Changed();
    void settingsUpdated(const Settings&);
    void userNameChanged();
    void userIdChanged();
    void emailChanged();
    void firstNameChanged();
    void lastNameChanged();
    void loggingEnabledChanged(bool isFromQml);
    void serviceModeChanged();
    void imageQualityChanged();
    void imageSizeChanged();
    void userLastLoginChanged();
    void userReferralCodeHashChanged();

private:
    QString m_path ;
    QString m_filename;
    QSettings m_settings;
    QString m_googleApiKey = "777";
    QString m_roboflowApiKey;
    QString m_googleUrl;
    QString m_roboflowUrl; // e.g. "https://detect.roboflow.com/<project>/<version>?api_key="
    bool m_offlineMode = false;
    bool m_onlineMode = false;
    bool m_recognizeOnClick = false;
    bool m_usePreview = false;
    bool m_useFlash = false;
    bool m_displayOption1 = false;
    bool m_displayOption2 = false;
    QString m_userName;
    int m_userId;
    QString m_email;
    QString m_firstName;
    QString m_lastName;
    bool m_loggingEnabled = false;
    bool m_loggingFeatureEnabled = true;
    bool m_serviceMode = false;
    int m_imageQuality = PhotoDefaults::maxJpegQuality;
    int m_imageWidth = PhotoDefaults::resizedSide;
    int m_imageHeight = PhotoDefaults::resizedSide;
    QDateTime m_userLastLogin;
    QString m_userReferralCodeHash;
    bool m_settingsLoaded = false;

    //QSettings * p_settings;

    void applyLoggingSetting();
public slots:
    QString googleApiKey() const;
    void setGoogleApiKey(const QString& googleApiKey);

    QString roboflowApiKey() const;
    void setRoboflowApiKey(const QString& roboflowApiKey);

    QString googleUrl() const;
    void setGoogleUrl(const QString& googleUrl);

    QString roboflowUrl() const;
    void setRoboflowUrl(const QString& roboflowUrl);

    bool offlineMode() const;
    void setOfflineMode(bool offlineMode);

    bool onlineMode() const;
    void setOnlineMode(bool onlineMode);

    bool recognizeOnClick() const;
    void setRecognizeOnClick(bool recognizeOnClick);

    bool usePreview() const;
    void setUsePreview(bool usePreview);

    bool useFlash() const;
    void setUseFlash(bool useFlash);

    bool displayOption1() const;
    void setDisplayOption1(bool displayOption1);

    bool displayOption2() const;
    void setDisplayOption2(bool displayOption2);

    QString userName() const;
    void setUserName(const QString& userName);

    int userId() const;
    void setUserId(const int userId);

    QString email() const;
    void setEmail(const QString& email);

    QString firstName() const;
    void setFirstName(const QString& firstName);

    QString lastName() const;
    void setLastName(const QString& lastName);

    SqlDataManager* sqlDataManager() const;
    void setSqlDataManager(QPointer<SqlDataManager> newSqlDataManager);

    bool loggingEnabled() const;
    void setLoggingEnabled(bool enabled);
    // When false (brand profile simple), stored/server true is ignored and logging stays off.
    void setLoggingFeatureEnabled(bool enabled);

    bool serviceMode() const;
    void setServiceMode(bool enabled);

    int imageQuality() const;
    void setImageQuality(int quality);

    int imageWidth() const;
    void setImageWidth(int width);

    int imageHeight() const;
    void setImageHeight(int height);

    QDateTime userLastLogin() const;
    void setUserLastLogin(const QDateTime &value);

    QString userReferralCodeHash() const;
    void setUserReferralCodeHash(const QString &password);
public:
    Settings getSettings();
    void setSettingsFromJson(const QJsonObject& json, bool overrideAll);

    QPointer<SqlDataManager> m_sqlDataManager;

};

#endif // SETTINGSMANAGER_H
