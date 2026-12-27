#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "appfeatures.h"
#include "brand.h"
#include "brandtheme.h"
#include "settingsmanager.h"
#include "settingsredact.h"

namespace {

QStringList *activeDebugSink = nullptr;
QtMessageHandler previousDebugHandler = nullptr;

void sinkDebugMessages(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    if (activeDebugSink && type == QtDebugMsg)
        activeDebugSink->append(msg);
    if (previousDebugHandler)
        previousDebugHandler(type, context, msg);
}

QJsonObject settingsField(const QString &value, bool override = true)
{
    QJsonObject field;
    field.insert(QStringLiteral("override"), override);
    field.insert(QStringLiteral("value"), value);
    return field;
}

QJsonObject syncRootWithSecrets()
{
    QJsonObject inner;
    inner.insert(QStringLiteral("googleApiKey"),
                 settingsField(QStringLiteral("super-secret-google-key-xyz")));
    inner.insert(QStringLiteral("roboflowApiKey"),
                 settingsField(QStringLiteral("rf-token-should-not-leak")));
    inner.insert(QStringLiteral("email"), settingsField(QStringLiteral("user@example.com")));
    inner.insert(QStringLiteral("password"), settingsField(QStringLiteral("pw-should-hide")));
    inner.insert(QStringLiteral("token"), settingsField(QStringLiteral("tok-should-hide")));
    inner.insert(QStringLiteral("secret"), settingsField(QStringLiteral("sec-should-hide")));
    inner.insert(QStringLiteral("apiKey"), settingsField(QStringLiteral("plain-api-key-value")));
    inner.insert(QStringLiteral("monkey"), settingsField(QStringLiteral("chimp-not-a-secret")));
    inner.insert(QStringLiteral("keyboard"), settingsField(QStringLiteral("qwerty-not-a-secret")));
    inner.insert(QStringLiteral("offlineMode"), settingsField(QStringLiteral("false")));
    QJsonObject mid;
    mid.insert(QStringLiteral("settings"), inner);
    QJsonObject root;
    root.insert(QStringLiteral("settings"), mid);
    return root;
}

} // namespace

class TestAppFeatures : public QObject
{
    Q_OBJECT

public:
    static QString settingsIsolationPath()
    {
        return m_settingsIsolationDir.path();
    }

    static void initMain()
    {
        QStandardPaths::setTestModeEnabled(true);
        if (!m_settingsIsolationDir.isValid())
            qFatal("QTemporaryDir for QSettings isolation failed");
        const QString root = m_settingsIsolationDir.path();
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root);
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, root);
        QSettings::setPath(QSettings::NativeFormat, QSettings::SystemScope, root);
    }

private:
    static QTemporaryDir m_settingsIsolationDir;

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_appfeatures"));
        QSettings::setDefaultFormat(QSettings::IniFormat);

        QVERIFY2(QStandardPaths::isTestModeEnabled(),
                 "QStandardPaths test mode must be enabled before touching config.ini");
        const QString isolation = settingsIsolationPath();
        QVERIFY2(!isolation.isEmpty() && QDir(isolation).exists(),
                 "QSettings isolation temp dir must exist");
        QSettings probe;
        probe.setValue(QStringLiteral("isolationProbe"), 1);
        probe.sync();
        const QString settingsFile = probe.fileName();
        QVERIFY2(settingsFile.startsWith(isolation),
                 qPrintable(QStringLiteral(
                     "QSettings file '%1' must be under isolation dir '%2'")
                                .arg(settingsFile, isolation)));
        const QString homeIni = QDir::homePath()
                                + QStringLiteral("/.config/KlamsyTestOrg/tst_appfeatures.ini");
        QVERIFY2(!QFileInfo::exists(homeIni),
                 qPrintable(QStringLiteral(
                     "QSettings must not write under $HOME: found '%1'").arg(homeIni)));
    }

    void simpleAllowList()
    {
        const auto f = AppFeatures::forProfile(QStringLiteral("simple"));
        QVERIFY(f.packEditing);
        QVERIFY(!f.packAdding);
        QVERIFY(!f.serviceMenu);
        QVERIFY(!f.logging);
        QVERIFY(f.localExport);
        QVERIFY(f.cloudSync);
    }

    void fullAllOn()
    {
        const auto f = AppFeatures::forProfile(QStringLiteral("full"));
        QVERIFY(f.packEditing);
        QVERIFY(f.packAdding);
        QVERIFY(f.serviceMenu);
        QVERIFY(f.logging);
        QVERIFY(f.localExport);
        QVERIFY(f.cloudSync);
    }

    void cloudSyncFollowsConfig()
    {
        AppFeatures withCloud(QStringLiteral("simple"), true);
        QVERIFY(withCloud.cloudSync());
        AppFeatures noCloud(QStringLiteral("simple"), false);
        QVERIFY(!noCloud.cloudSync());
        // Without a cloud config the person's own targets still work
        QVERIFY(noCloud.sending());
        BrandServices onlyOurs;
        onlyOurs.ownTargets = false;
        AppFeatures nothingToSendTo(QStringLiteral("simple"), false, nullptr, onlyOurs);
        QVERIFY(!nothingToSendTo.sending());
    }

    void servicesFollowBrand()
    {
        const QString full = QStringLiteral("full");
        AppFeatures all(full, true);
        QVERIFY(all.cloudPackAdding() && all.backupUpload() && all.classListSync()
                && all.settingsSync() && all.logUpload());

        BrandServices services;
        services.cloudPacks = services.backup = services.userSettings = services.log = false;
        AppFeatures limited(full, true, nullptr, services);
        QVERIFY(!limited.cloudPackAdding() && !limited.backupUpload() && !limited.settingsSync()
                && !limited.logUpload());
        QVERIFY(limited.packAdding() && limited.classListSync() && limited.cloudSync());

        AppFeatures noCloud(full, false);
        QVERIFY(noCloud.cloudPackAdding());
        QVERIFY(!noCloud.backupUpload() && !noCloud.classListSync() && !noCloud.settingsSync()
                && !noCloud.logUpload());
        AppFeatures simple(QStringLiteral("simple"), true);
        QVERIFY(!simple.cloudPackAdding() && !simple.logUpload() && simple.backupUpload());
    }

    void loggingForcedOffWhenFeatureDisabled()
    {
        const QString logPath = QStringLiteral("log.txt");
        const auto fileLoggingActive = [&]() -> bool {
            QFile::remove(logPath);
            qWarning("tst_appfeatures probe for file-logging handler");
            return QFileInfo::exists(logPath);
        };

        SettingsManager settings;
        // Feature on: enabling logging installs the file-logging message handler.
        settings.setLoggingFeatureEnabled(true);
        settings.setLoggingEnabled(true);
        QCOMPARE(settings.loggingEnabled(), true);
        QVERIFY2(fileLoggingActive(),
                 "enabling logging must install the file-logging message handler");

        settings.setLoggingFeatureEnabled(false);
        settings.setLoggingEnabled(true);
        // Three gates: public getter, raw stored member (getSettings), and applied handler.
        QCOMPARE(settings.loggingEnabled(), false);
        QCOMPARE(settings.getSettings().loggingEnabled, false);
        QVERIFY2(!fileLoggingActive(),
                 "file-logging message handler must not stay installed when the feature is off");

        // Server override must not turn logging on when the feature is off.
        QJsonObject value;
        value.insert(QStringLiteral("override"), true);
        value.insert(QStringLiteral("value"), true);
        QJsonObject inner;
        inner.insert(QStringLiteral("loggingEnabled"), value);
        QJsonObject mid;
        mid.insert(QStringLiteral("settings"), inner);
        QJsonObject root;
        root.insert(QStringLiteral("settings"), mid);
        settings.setSettingsFromJson(root, true);
        QCOMPARE(settings.loggingEnabled(), false);
        QCOMPARE(settings.getSettings().loggingEnabled, false);
        QVERIFY2(!fileLoggingActive(),
                 "file-logging message handler must stay off after a server override");
        QFile::remove(logPath);
    }

    void saveSettingsBeforeLoadDoesNotOverwriteConfigIni()
    {
        const QString configPath =
            QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
            + QStringLiteral("/config.ini");
        QFile configFile(configPath);
        const QByteArray previous = configFile.exists() && configFile.open(QIODevice::ReadOnly)
            ? configFile.readAll()
            : QByteArray();
        if (configFile.isOpen())
            configFile.close();

        {
            QSettings disk(configPath, QSettings::IniFormat);
            disk.beginGroup(QString::fromUtf8(Brand::settingsGroup()));
            disk.setValue(QStringLiteral("userName"), QStringLiteral("kept-user"));
            disk.setValue(QStringLiteral("email"), QStringLiteral("kept@example.com"));
            disk.setValue(QStringLiteral("googleApiKey"), QStringLiteral("kept-key"));
            disk.sync();
        }

        SettingsManager settings;
        settings.saveSettings();

        {
            QSettings disk(configPath, QSettings::IniFormat);
            disk.beginGroup(QString::fromUtf8(Brand::settingsGroup()));
            QCOMPARE(disk.value(QStringLiteral("userName")).toString(),
                     QStringLiteral("kept-user"));
            QCOMPARE(disk.value(QStringLiteral("email")).toString(),
                     QStringLiteral("kept@example.com"));
            QCOMPARE(disk.value(QStringLiteral("googleApiKey")).toString(),
                     QStringLiteral("kept-key"));
        }

        if (previous.isEmpty()) {
            QFile::remove(configPath);
        } else if (configFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            configFile.write(previous);
            configFile.close();
        }
    }

    void secretSettingsKeysMatchNarrowly()
    {
        QVERIFY(isSecretSettingsKey(QStringLiteral("apiKey")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("googleApiKey")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("roboflowApiKey")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("password")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("token")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("secret")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("email")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("userName")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("firstName")));
        QVERIFY(isSecretSettingsKey(QStringLiteral("lastName")));
        QVERIFY(!isSecretSettingsKey(QStringLiteral("monkey")));
        QVERIFY(!isSecretSettingsKey(QStringLiteral("keyboard")));
        QVERIFY(!isSecretSettingsKey(QStringLiteral("offlineMode")));
    }

    void redactSettingsSyncJsonHidesSecretsKeepsOrdinaryKeys()
    {
        const QJsonObject redacted = redactSettingsSyncJson(syncRootWithSecrets());
        const QByteArray logged =
            QJsonDocument(redacted).toJson(QJsonDocument::Compact);
        QVERIFY(!logged.contains("super-secret-google-key-xyz"));
        QVERIFY(!logged.contains("rf-token-should-not-leak"));
        QVERIFY(!logged.contains("user@example.com"));
        QVERIFY(!logged.contains("pw-should-hide"));
        QVERIFY(!logged.contains("tok-should-hide"));
        QVERIFY(!logged.contains("sec-should-hide"));
        QVERIFY(!logged.contains("plain-api-key-value"));
        QVERIFY(logged.contains("chimp-not-a-secret"));
        QVERIFY(logged.contains("qwerty-not-a-secret"));
        QVERIFY(logged.contains("set, length"));
    }

    // Values nested under a secret key (objects, arrays) and personal fields are redacted too
    void redactSettingsSyncJsonHidesNestedSecretsAndPersonalFields()
    {
        const QJsonObject json{
            {QStringLiteral("googleApiKey"),
             QJsonObject{{QStringLiteral("value"),
                          QJsonObject{{QStringLiteral("key"), QStringLiteral("nested-key-hide")}}}}},
            {QStringLiteral("apiKeys"), QJsonArray{QStringLiteral("array-key-hide")}},
            {QStringLiteral("userName"),
             QJsonObject{{QStringLiteral("value"), QStringLiteral("someone@mail.example")}}},
            {QStringLiteral("firstName"), QStringLiteral("first-name-hide")},
            {QStringLiteral("imageWidth"), 1024}};
        const QByteArray logged =
            QJsonDocument(redactSettingsSyncJson(json)).toJson(QJsonDocument::Compact);
        QVERIFY(!logged.contains("nested-key-hide"));
        QVERIFY(!logged.contains("array-key-hide"));
        QVERIFY(!logged.contains("someone@mail.example"));
        QVERIFY(!logged.contains("first-name-hide"));
        QVERIFY(logged.contains("1024"));
    }

    // setSettingsFromJson must not print API keys, email, or other secret values.
    void settingsSyncLogsContainNoSecretValues()
    {
        QStringList logs;
        activeDebugSink = &logs;
        previousDebugHandler = qInstallMessageHandler(sinkDebugMessages);

        SettingsManager settings;
        settings.setSettingsFromJson(syncRootWithSecrets(), true);

        qInstallMessageHandler(previousDebugHandler);
        activeDebugSink = nullptr;
        previousDebugHandler = nullptr;

        const QString joined = logs.join(QLatin1Char('\n'));
        QVERIFY2(!joined.contains(QStringLiteral("super-secret-google-key-xyz")),
                 qPrintable(joined));
        QVERIFY2(!joined.contains(QStringLiteral("rf-token-should-not-leak")),
                 qPrintable(joined));
        QVERIFY2(!joined.contains(QStringLiteral("user@example.com")),
                 qPrintable(joined));
        QVERIFY2(!joined.contains(QStringLiteral("pw-should-hide")),
                 qPrintable(joined));
        QVERIFY2(!joined.contains(QStringLiteral("plain-api-key-value")),
                 qPrintable(joined));
        // Ordinary fields still appear; presence/length markers are fine.
        QVERIFY2(joined.contains(QStringLiteral("chimp-not-a-secret"))
                     || joined.contains(QStringLiteral("set, length")),
                 qPrintable(joined));
    }

    // Settings has no annotation-editor toggle; class pick uses "What is it?" on label tap.
    void settingsHasNoAnnotationEditorToggle()
    {
        SettingsManager settings;
        QVERIFY2(settings.metaObject()->indexOfProperty("openAnnotationEditor") < 0,
                 "openAnnotationEditor Q_PROPERTY must not exist");
        QVERIFY2(settings.metaObject()->indexOfMethod("openAnnotationEditor()") < 0,
                 "openAnnotationEditor getter must not exist");
    }

    // Older theme.json used "bear"; load it, warn, and apply the value as mascot.
    void brandThemeHonoursObsoleteBearKey()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("theme-bear.json"));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            // Written as concatenated pieces so moc does not see a brace-heavy raw string.
            const QByteArray json =
                "{\"font\":{\"family\":\"Nunito\",\"files\":[\"resources/fonts/nunito/Nunito-Variable.ttf\"]},"
                "\"bear\":false,"
                "\"radii\":{\"small\":8,\"control\":14,\"card\":20,\"sheet\":28},"
                "\"colors\":{\"light\":{},\"dark\":{}},"
                "\"detectionColors\":[\"#F2B544\"]}";
            f.write(json);
        }

        QStringList warnings;
        activeDebugSink = &warnings;
        previousDebugHandler = qInstallMessageHandler(
            [](QtMsgType type, const QMessageLogContext &context, const QString &msg) {
                if (activeDebugSink && type == QtWarningMsg)
                    activeDebugSink->append(msg);
                if (previousDebugHandler)
                    previousDebugHandler(type, context, msg);
            });

        BrandTheme theme;
        QVERIFY(theme.loadFromFile(path));
        QCOMPARE(theme.mascot(), false);

        qInstallMessageHandler(previousDebugHandler);
        activeDebugSink = nullptr;
        previousDebugHandler = nullptr;

        const QString joined = warnings.join(QLatin1Char('\n'));
        QVERIFY2(joined.contains(QStringLiteral("bear")), qPrintable(joined));
        QVERIFY2(joined.contains(QStringLiteral("mascot")), qPrintable(joined));
        QVERIFY2(joined.contains(QStringLiteral("theme-bear.json")), qPrintable(joined));
    }
};

QTemporaryDir TestAppFeatures::m_settingsIsolationDir;

static void initAppFeaturesTests()
{
    TestAppFeatures::initMain();
}
Q_COREAPP_STARTUP_FUNCTION(initAppFeaturesTests)

QTEST_MAIN(TestAppFeatures)
#include "tst_appfeatures.moc"
