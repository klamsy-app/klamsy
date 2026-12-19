#include "settingsmanager.h"
#include "brand.h"
#include "settingsredact.h"

#include <QDebug>
#include <QJsonDocument>

SettingsManager::SettingsManager(QObject* parent) : QObject(parent),
    m_path(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)),
    m_filename("config.ini"),
    m_settings(m_path + "/"+ m_filename,QSettings::IniFormat),
    m_sqlDataManager(nullptr)
{
    connect(this, &SettingsManager::loggingEnabledChanged, this, &SettingsManager::applyLoggingSetting);

    // Settings saved under an earlier group name (WhatsMine, then Remine) in the same config.ini
    // are copied once, so the user stays logged in and keeps their choices. This reaches desktop
    // builds whose config folder does not depend on the executable name (macOS, Linux); Android
    // builds with another application id, and Windows, keep their data in a different folder.
    const QString settingsGroup = QString::fromUtf8(Brand::settingsGroup());
    const QStringList groups = m_settings.childGroups();
    if (!groups.contains(settingsGroup)) {
        for (const QString &oldGroup : {QStringLiteral("WhatsMine"), QStringLiteral("Remine")}) {
            if (!groups.contains(oldGroup))
                continue;
            m_settings.beginGroup(oldGroup);
            const QStringList keys = m_settings.allKeys();
            QVariantMap values;
            for (const QString &key : keys)
                values.insert(key, m_settings.value(key));
            m_settings.endGroup();
            m_settings.beginGroup(settingsGroup);
            for (auto it = values.cbegin(); it != values.cend(); ++it)
                m_settings.setValue(it.key(), it.value());
            m_settings.endGroup();
            break;
        }
    }

    m_settings.beginGroup(settingsGroup);
    // loadSettings() runs before engine.load so members match config.ini before any QML save.
    qDebug() << "SettingsManager initialized, m_path = " << m_path;
}

Settings SettingsManager::getSettings()
{
    Settings settings;
    settings.googleApiKey = m_googleApiKey;
    settings.roboflowApiKey = m_roboflowApiKey;
    settings.googleUrl = m_googleUrl;
    settings.roboflowUrl = m_roboflowUrl;
    settings.offlineMode = m_offlineMode;
    settings.onlineMode = m_onlineMode;
    settings.recognizeOnClick = m_recognizeOnClick;
    settings.usePreview = m_usePreview;
    settings.useFlash = m_useFlash;
    settings.displayOption1 = m_displayOption1;
    settings.displayOption2 = m_displayOption2;

    settings.userName = m_userName;
    settings.userId = m_userId;
    settings.email = m_email;
    settings.firstName = m_firstName;
    settings.lastName = m_lastName;
    settings.loggingEnabled = m_loggingEnabled;
    settings.serviceMode = m_serviceMode;

    settings.imageQuality = m_imageQuality;
    settings.imageHeight = m_imageHeight;
    settings.imageWidth = m_imageWidth;

    settings.userLastLogin = m_userLastLogin;
    settings.userReferralCodeHash =  m_userReferralCodeHash;

    return settings;
}

void SettingsManager::setSettingsFromJson(const QJsonObject& json, bool overrideAll) {
    // Never log raw sync JSON: it can carry API keys and email.
    qDebug() << "Updating settings from JSON object:"
             << QJsonDocument(redactSettingsSyncJson(json)).toJson(QJsonDocument::Compact);

    // Assuming "settings" is nested inside another "settings" object based on your log
    QJsonObject settingsJson = json.value("settings").toObject().value("settings").toObject();

    // Lambda to simplify setting value with override check
    auto setValue = [overrideAll, &settingsJson](const QString& key, auto& setting) {
        if(settingsJson.contains(key)) {
            QJsonObject settingJson = settingsJson.value(key).toObject();
            bool override = settingJson.value("override").toBool();
            if (override || overrideAll) {
                auto value = settingJson.value("value").toVariant();
                using SettingType = typename std::remove_reference<decltype(setting)>::type;
                setting = value.value<SettingType>();
                if (isSecretSettingsKey(key)) {
                    qDebug() << key << "set:" << describeSecretValue(QVariant(setting).toString());
                } else {
                    qDebug() << key << "set to:" << setting;
                }
            }
        }
    };

    // Update each setting
    setValue("googleApiKey", m_googleApiKey);
    setValue("roboflowApiKey", m_roboflowApiKey);
    setValue("googleUrl", m_googleUrl);
    setValue("roboflowUrl", m_roboflowUrl);
    setValue("offlineMode", m_offlineMode);
    setValue("onlineMode", m_onlineMode);
    setValue("recognizeOnClick", m_recognizeOnClick);
    setValue("usePreview", m_usePreview);
    setValue("useFlash", m_useFlash);
    setValue("displayOption1", m_displayOption1);
    setValue("displayOption2", m_displayOption2);
    setValue("userName", m_userName);
    // setValue("userId", m_userId); // Be careful with this if it's not meant to be overridden
    setValue("email", m_email);
    setValue("firstName", m_firstName);
    setValue("lastName", m_lastName);
    setValue("loggingEnabled", m_loggingEnabled);
    if (!m_loggingFeatureEnabled)
        m_loggingEnabled = false;
    setValue("serviceMode", m_serviceMode);
    setValue("imageQuality", m_imageQuality);
    setValue("imageWidth", m_imageWidth);
    setValue("imageHeight", m_imageHeight);
    // For QDateTime, converting from string if necessary
    if(settingsJson.contains("userLastLogin")) {
        QJsonObject userLastLoginJson = settingsJson.value("userLastLogin").toObject();
        bool override = userLastLoginJson.value("override").toBool();
        if (override || overrideAll) {
            QString dateString = userLastLoginJson.value("value").toString();
            m_userLastLogin = QDateTime::fromString(dateString, Qt::ISODate);
            qDebug() << "userLastLogin set to:" << m_userLastLogin;
        }
    }
    setValue("userReferralCodeHash", m_userReferralCodeHash);

    // Save the updated settings
    saveSettings();

    // Emit signal to notify about the updated settings
    emit settingsUpdated(getSettings());
}


QString SettingsManager::googleApiKey() const
{
    qDebug() << "Getting googleApiKey";
    return m_googleApiKey;
}

void SettingsManager::setGoogleApiKey(const QString& googleApiKey)
{
    qDebug() << "Setting googleApiKey";
    if (m_googleApiKey != googleApiKey) {
        m_googleApiKey = googleApiKey;
        emit googleApiKeyChanged();
    }
}

QString SettingsManager::roboflowApiKey() const
{
    qDebug() << "Getting roboflowApiKey";
    return m_roboflowApiKey;
}

void SettingsManager::setRoboflowApiKey(const QString& roboflowApiKey)
{
    qDebug() << "Setting roboflowApiKey";
    if (m_roboflowApiKey != roboflowApiKey) {
        m_roboflowApiKey = roboflowApiKey;
        emit roboflowApiKeyChanged();
    }
}

QString SettingsManager::googleUrl() const
{
    qDebug() << "Getting googleUrl";
    return m_googleUrl;
}

void SettingsManager::setGoogleUrl(const QString& googleUrl)
{
    qDebug() << "Setting googleUrl to" << googleUrl;
    if (m_googleUrl != googleUrl) {
        m_googleUrl = googleUrl;
        emit googleUrlChanged();
    }
}

QString SettingsManager::roboflowUrl() const
{
    qDebug() << "Getting roboflowUrl";
    return m_roboflowUrl;
}

void SettingsManager::setRoboflowUrl(const QString& roboflowUrl)
{
    qDebug() << "Setting roboflowUrl to" << roboflowUrl;
    if (m_roboflowUrl != roboflowUrl) {
        m_roboflowUrl = roboflowUrl;
        emit roboflowUrlChanged();
    }
}

bool SettingsManager::offlineMode() const
{
    qDebug() << "Getting offlineMode";
    return m_offlineMode;
}

void SettingsManager::setOfflineMode(bool offlineMode)
{
    qDebug() << "Setting offlineMode to" << offlineMode;
    if (m_offlineMode != offlineMode) {
        m_offlineMode = offlineMode;
        //emit offlineModeChanged();
    }
}

bool SettingsManager::onlineMode() const
{
    qDebug() << "Getting onlineMode";
    return m_onlineMode;
}

void SettingsManager::setOnlineMode(bool onlineMode)
{
    qDebug() << "Setting onlineMode to" << onlineMode;
    if (m_onlineMode != onlineMode) {
        m_onlineMode = onlineMode;
        //emit onlineModeChanged();
    }
}

bool SettingsManager::recognizeOnClick() const
{
    qDebug() << "Getting recognizeOnClick";
    return m_recognizeOnClick;
}

void SettingsManager::setRecognizeOnClick(bool recognizeOnClick)
{
    qDebug() << "Setting recognizeOnClick to" << recognizeOnClick;
    if (m_recognizeOnClick != recognizeOnClick) {
        m_recognizeOnClick = recognizeOnClick;
        //emit recognizeOnClickChanged();
    }
}

bool SettingsManager::usePreview() const
{
    qDebug() << "Getting usePreview";
    return m_usePreview;
}

void SettingsManager::setUsePreview(bool usePreview)
{
    qDebug() << "Setting usePreview to" << usePreview;
    if (m_usePreview != usePreview) {
        m_usePreview = usePreview;
        emit usePreviewChanged();
    }
}

bool SettingsManager::useFlash() const
{
    qDebug() << "Getting useFlash";
    return m_useFlash;
}

void SettingsManager::setUseFlash(bool useFlash)
{
    qDebug() << "Setting useFlash to" << useFlash;
    if (m_useFlash != useFlash) {
        m_useFlash = useFlash;
        emit useFlashChanged();
    }
}

bool SettingsManager::displayOption1() const
{
    qDebug() << "Getting displayOption1";
    return m_displayOption1;
}

void SettingsManager::setDisplayOption1(bool displayOption1)
{
    qDebug() << "Setting displayOption1 to" << displayOption1;
    if (m_displayOption1 != displayOption1) {
        m_displayOption1 = displayOption1;
        emit displayOption1Changed();
    }
}

bool SettingsManager::displayOption2() const
{
    qDebug() << "Getting displayOption2";
    return m_displayOption2;
}

void SettingsManager::setDisplayOption2(bool displayOption2)
{
    qDebug() << "Setting displayOption2 to" << displayOption2;
    if (m_displayOption2 != displayOption2) {
        m_displayOption2 = displayOption2;
        emit displayOption2Changed();
    }
}

QString SettingsManager::userName() const
{
    return m_userName;
}

void SettingsManager::setUserName(const QString& userName)
{
    if (m_userName != userName) {
        m_userName = userName;
        emit userNameChanged();
    }
}

int SettingsManager::userId() const
{
    return m_userId;
}

void SettingsManager::setUserId(const int userId)
{
    if (m_userId != userId) {
        m_userId = userId;
        emit userIdChanged();
    }
}

QString SettingsManager::email() const
{
    return m_email;
}

void SettingsManager::setEmail(const QString& email)
{
    if (m_email != email) {
        m_email = email;
        emit emailChanged();
    }
}

QString SettingsManager::firstName() const
{
    return m_firstName;
}

void SettingsManager::setFirstName(const QString& firstName)
{
    if (m_firstName != firstName) {
        m_firstName = firstName;
        emit firstNameChanged();
    }
}

QString SettingsManager::lastName() const
{
    return m_lastName;
}

void SettingsManager::setLastName(const QString& lastName)
{
    if (m_lastName != lastName) {
        m_lastName = lastName;
        emit lastNameChanged();
    }
}

SqlDataManager* SettingsManager::sqlDataManager() const
{
    return m_sqlDataManager;
}

void SettingsManager::setSqlDataManager(QPointer<SqlDataManager> newSqlDataManager)
{
    if (m_sqlDataManager != newSqlDataManager) {
        m_sqlDataManager = newSqlDataManager;
        //emit sqlDataManagerChanged();
    }
}

QDateTime SettingsManager::userLastLogin() const {
    qDebug() << "SettingsManager::uuserLastLogin = " << m_userLastLogin;
    return m_userLastLogin;
}

void SettingsManager::setUserLastLogin(const QDateTime& value) {
    qDebug() << "SettingsManager::setUserLastLogi New userLastLogin = " << value;
    qDebug() << "m_userLastLogin = " << m_userLastLogin;
    if (m_userLastLogin != value) {
        qDebug() << "m_userLastLogin != value";
        m_userLastLogin = value;
        emit userLastLoginChanged();
    }
}

QString SettingsManager::userReferralCodeHash() const {
    return m_userReferralCodeHash;
}

void SettingsManager::setUserReferralCodeHash(const QString& password) {
    if (m_userReferralCodeHash != password) {
        m_userReferralCodeHash = password;
        emit userReferralCodeHashChanged();
    }
}

void SettingsManager::saveSettings()
{
    if (!m_settingsLoaded) {
        qWarning() << "SettingsManager::saveSettings refused: settings not loaded yet";
        return;
    }
    qDebug() << "Saving settings";
    m_settings.setValue("roboflowApiKey", m_roboflowApiKey);
    m_settings.setValue("roboflowUrl", m_roboflowUrl);
    m_settings.setValue("googleApiKey", m_googleApiKey);
    m_settings.setValue("googleUrl", m_googleUrl);
    m_settings.setValue("offlineMode", m_offlineMode);
    qDebug() << "saving settings offlineMode = " << m_offlineMode;
    m_settings.setValue("onlineMode", m_onlineMode);
    qDebug() << "saving settings onlineMode = " << m_onlineMode;
    m_settings.setValue("recognizeOnClick", m_recognizeOnClick);
    qDebug() << "saving settings recognizeOnClick = " << m_recognizeOnClick;
    m_settings.setValue("usePreview", m_usePreview);
    qDebug() << "saving settings usePreview = " << m_usePreview;
    m_settings.setValue("useFlash", m_useFlash);
    qDebug() << "saving settings useFlash = " << m_useFlash;

    m_settings.setValue("displayOption1", m_displayOption1);
    m_settings.setValue("displayOption2", m_displayOption2);

    m_settings.setValue("userName", m_userName);
    m_settings.setValue("userId", m_userId);
    qDebug() << "saving settings userId = " << m_userId;
    m_settings.setValue("email", m_email);
    m_settings.setValue("userLastLogin", m_userLastLogin);
    qDebug() << "saved settings userLastLogin = " << m_userLastLogin;
    m_settings.setValue("firstName", m_firstName);
    qDebug() << "saving settings firstName:" << describeSecretValue(m_firstName);
    m_settings.setValue("lastName", m_lastName);
    qDebug() << "saving settings lastName:" << describeSecretValue(m_lastName);
    m_settings.setValue("loggingEnabled", m_loggingEnabled);
    qDebug() << "saving settings loggingEnabled = " << m_loggingEnabled;
    m_settings.setValue("serviceMode", m_serviceMode);
    qDebug() << "saving settings serviceMode = " << m_serviceMode;
    m_settings.setValue("imageQuality", m_imageQuality);
    qDebug() << "saving settings imageQuality = " << m_imageQuality;
    m_settings.setValue("imageWidth", m_imageWidth);
    qDebug() << "saving settings imageWidth = " << m_imageWidth;
    m_settings.setValue("imageHeight", m_imageHeight);
    qDebug() << "saving settings imageHeight = " << m_imageHeight;
    m_settings.setValue("userReferralCodeHash", m_userReferralCodeHash);
    qDebug() << "saving settings userReferralCodeHash set:" << !m_userReferralCodeHash.isEmpty();

    // No Users row until a real account name exists (startup saveSettings with empty userName).
    if (!m_userName.trimmed().isEmpty() && m_sqlDataManager) {
        UserRecord userRecord;
        userRecord.userName = m_userName;
        userRecord.email = m_email;
        userRecord.firstName = m_firstName;
        userRecord.lastName = m_lastName;

        qDebug() << "running SQL, selecting the user";
        UserRecord existingUser = m_sqlDataManager->selectUser(m_userName);

        if (Q_UNLIKELY(existingUser.userName.isEmpty())) {
            qDebug() << "insert userRecord";
            m_sqlDataManager->insertUser(userRecord);
        } else {
            qDebug() << "update userRecord when profile fields changed";
            userRecord.userId = existingUser.userId;
            if (existingUser.email != m_email || existingUser.firstName != m_firstName
                || existingUser.lastName != m_lastName) {
                m_sqlDataManager->updateUser(userRecord);
            }
        }
    }
    qDebug() << "Saving settings";
    auto settings = getSettings();
    qDebug() << "emitting settings saveSettings";
    emit settingsUpdated(settings);
}

void SettingsManager::loadSettings(bool isFromQml)
{
    qDebug() << "Loading settings";
    m_roboflowApiKey = m_settings.value("roboflowApiKey").toString();
    m_roboflowUrl = m_settings.value("roboflowUrl").toString();
    m_googleApiKey = m_settings.value("googleApiKey").toString();
    m_googleUrl = m_settings.value("googleUrl").toString();
    m_offlineMode = m_settings.value("offlineMode").toBool();
    m_onlineMode = m_settings.value("onlineMode").toBool();
    m_recognizeOnClick = m_settings.value("recognizeOnClick").toBool();
    m_usePreview = m_settings.value("usePreview").toBool();
    m_useFlash = m_settings.value("useFlash").toBool();
    m_displayOption1 = m_settings.value("displayOption1").toBool();
    m_displayOption2 = m_settings.value("displayOption2").toBool();

    m_userName = m_settings.value("userName").toString();
    m_userId = m_settings.value("userId").toInt();
    m_email = m_settings.value("email").toString();
    m_firstName = m_settings.value("firstName").toString();
    m_lastName = m_settings.value("lastName").toString();
    m_loggingEnabled = m_settings.value("loggingEnabled", false).toBool();
    if (!m_loggingFeatureEnabled)
        m_loggingEnabled = false;
    m_serviceMode = m_settings.value("serviceMode", false).toBool();

    m_imageQuality = m_settings.value("imageQuality", PhotoDefaults::maxJpegQuality).toFloat();
    m_imageWidth = m_settings.value("imageWidth", PhotoDefaults::resizedSide).toInt();
    m_imageHeight = m_settings.value("imageHeight", PhotoDefaults::resizedSide).toInt();

    m_userLastLogin = m_settings.value("userLastLogin", QDateTime()).toDateTime();
    qDebug() << "SettingsManager::loadSettings m_userLastLogin = " << m_userLastLogin;
    m_userReferralCodeHash = m_settings.value("userReferralCodeHash", "").toString();
    m_settingsLoaded = true;

    emit googleApiKeyChanged();
    emit googleUrlChanged();
    emit roboflowUrlChanged();
    emit roboflowApiKeyChanged();
    emit offlineModeChanged();
    emit onlineModeChanged();
    emit recognizeOnClickChanged();
    emit usePreviewChanged();
    emit useFlashChanged();
    emit displayOption1Changed();
    emit displayOption2Changed();

    emit userNameChanged();
    emit userIdChanged();
    emit emailChanged();
    emit firstNameChanged();
    emit lastNameChanged();
    emit loggingEnabledChanged(isFromQml);
    // emit seviceModeChanged(); no need to emit

    emit imageQualityChanged();
    emit imageSizeChanged();

    emit userLastLoginChanged();

    auto settings = getSettings();
    qDebug() << "emitting settings saveSettings";
    emit settingsUpdated(settings);
    emit userReferralCodeHashChanged();
}

bool SettingsManager::loggingEnabled() const
{
    return m_loggingFeatureEnabled && m_loggingEnabled;
}

void SettingsManager::setLoggingEnabled(bool enabled)
{
    if (!m_loggingFeatureEnabled)
        enabled = false;
    if (m_loggingEnabled != enabled) {
        m_loggingEnabled = enabled;
        emit loggingEnabledChanged(false);
    }
}

void SettingsManager::setLoggingFeatureEnabled(bool enabled)
{
    if (m_loggingFeatureEnabled == enabled)
        return;
    m_loggingFeatureEnabled = enabled;
    if (!enabled && m_loggingEnabled) {
        m_loggingEnabled = false;
        emit loggingEnabledChanged(false);
    }
}

bool SettingsManager::serviceMode() const
{
    return m_serviceMode;
}

void SettingsManager::setServiceMode(bool enabled)
{
    if (m_serviceMode != enabled) {
        m_serviceMode = enabled;
        emit serviceModeChanged();
        // Here you could call the function to toggle the message handler
    }
}

void SettingsManager::applyLoggingSetting() {
    qDebug() << "[SettingsManager::applyLoggingSetting]";
    // In release builds, we want to control logging more strictly to avoid leaking sensitive information
    // or cluttering the user's console with unnecessary debug messages.
#ifndef QT_DEBUG
    if (m_loggingEnabled) {
        // If logging is enabled, install the custom message handler that logs messages to a file.
        // This allows for collecting logs for troubleshooting without displaying them to the end user.
        qInstallMessageHandler(customMessageHandler);
    } else {
        // If logging is disabled, install a message handler that does nothing (voidMessageHandler),
        // effectively suppressing all log messages. This is useful for production environments where
        // you want to minimize output and reduce noise.
        qInstallMessageHandler(voidMessageHandler);
    }
#else
    // In debug builds, we generally want more verbose logging for development and troubleshooting purposes.
    if (m_loggingEnabled) {
        // If logging is enabled, install the custom message handler to log messages to a file.
        // This is similar to the release behavior but is typically used for capturing detailed logs during development.
        qInstallMessageHandler(customMessageHandler);
    } else {
        // If logging is disabled, restore the default Qt message handler by passing 0 to qInstallMessageHandler.
        // This allows log messages to be printed to the console, which is the default behavior and useful for
        // immediate debugging feedback without persisting the logs to a file.
        qInstallMessageHandler(0);
    }
#endif
}

int SettingsManager::imageQuality() const {
    return m_imageQuality;
}

void SettingsManager::setImageQuality(int quality) {
    if (m_imageQuality != quality) {
        m_imageQuality = quality;
        emit imageQualityChanged();
    }
}

int SettingsManager::imageWidth() const {
    return m_imageWidth;
}

void SettingsManager::setImageWidth(int width) {
    if (m_imageWidth != width) {
        m_imageWidth = width;
        emit imageSizeChanged();
    }
}

int SettingsManager::imageHeight() const {
    return m_imageHeight;
}

void SettingsManager::setImageHeight(int height) {
    if (m_imageHeight != height) {
        m_imageHeight = height;
        emit imageSizeChanged();
    }
}

