#include "packmanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

class TestPackManager : public QObject
{
    Q_OBJECT

public:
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

    void resetPackState()
    {
        QSettings().clear();
        QDir(PackManager::installDir()).removeRecursively();
        QDir().mkpath(PackManager::installDir());
    }

    QVariantMap roboflowAnswers(const QString &name, const QString &model, const QString &apiKey) const
    {
        return QVariantMap{{QStringLiteral("service"), QStringLiteral("roboflow")},
                           {QStringLiteral("name"), name},
                           {QStringLiteral("model"), model},
                           {QStringLiteral("apiKey"), apiKey},
                           {QStringLiteral("allowed"), true}};
    }

    QString packIdNamed(PackManager &mgr, const QString &name) const
    {
        for (const QString &id : mgr.packIds()) {
            if (mgr.packInfo(id).value(QStringLiteral("name")).toString() == name)
                return id;
        }
        return {};
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_packmanager"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QVERIFY(QStandardPaths::isTestModeEnabled());
        QSettings probe;
        probe.setValue(QStringLiteral("isolationProbe"), 1);
        probe.sync();
        QVERIFY2(probe.fileName().startsWith(m_settingsIsolationDir.path()),
                 qPrintable(probe.fileName()));
        QVERIFY2(!QFileInfo::exists(QDir::homePath()
                                    + QStringLiteral("/.config/KlamsyTestOrg/tst_packmanager.ini")),
                 "must not write under $HOME");
    }

    void cloudApiKeysArePerPackAndClearedOnReplace()
    {
        resetPackState();
        PackManager mgr;
        const QString nameA = QStringLiteral("Pack A ") + QUuid::createUuid().toString(QUuid::Id128);
        const QString nameB = QStringLiteral("Pack B ") + QUuid::createUuid().toString(QUuid::Id128);
        QVERIFY2(mgr.createCloudPack(roboflowAnswers(nameA, QStringLiteral("project-a/1"),
                                                     QStringLiteral("key-for-a")))
                     .isEmpty(),
                 "create Pack A");
        QVERIFY2(mgr.createCloudPack(roboflowAnswers(nameB, QStringLiteral("project-b/1"),
                                                     QStringLiteral("key-for-b")))
                     .isEmpty(),
                 "create Pack B");

        const QString idA = packIdNamed(mgr, nameA);
        const QString idB = packIdNamed(mgr, nameB);
        QVERIFY(!idA.isEmpty());
        QVERIFY(!idB.isEmpty());
        QCOMPARE(mgr.pack(idA)->cloud->host(), mgr.pack(idB)->cloud->host());
        QCOMPARE(mgr.apiKey(idA), QStringLiteral("key-for-a"));
        QCOMPARE(mgr.apiKey(idB), QStringLiteral("key-for-b"));
        QVERIFY(!QSettings().contains(QStringLiteral("cloud/apiKey/")
                                      + mgr.pack(idA)->cloud->host()));

        QCOMPARE(mgr.removePack(idA), QString());
        QVERIFY(mgr.apiKey(idA).isEmpty());
        QCOMPARE(mgr.apiKey(idB), QStringLiteral("key-for-b"));
        QVERIFY2(mgr.createCloudPack(roboflowAnswers(nameA, QStringLiteral("project-a/1"), QString()))
                     .isEmpty(),
                 "recreate Pack A without a key");
        const QString idA2 = packIdNamed(mgr, nameA);
        QVERIFY(!idA2.isEmpty());
        QVERIFY(mgr.apiKey(idA2).isEmpty());
        QCOMPARE(mgr.apiKey(idB), QStringLiteral("key-for-b"));
    }

    void migratePerHostCloudApiKeysOntoEachPack()
    {
        resetPackState();
        PackManager first;
        const QString nameA = QStringLiteral("Birds A ") + QUuid::createUuid().toString(QUuid::Id128);
        const QString nameB = QStringLiteral("Birds B ") + QUuid::createUuid().toString(QUuid::Id128);
        QVERIFY2(first.createCloudPack(roboflowAnswers(nameA, QStringLiteral("birds-a/1"), QString()))
                     .isEmpty(),
                 "create Birds A");
        QVERIFY2(first.createCloudPack(roboflowAnswers(nameB, QStringLiteral("birds-b/1"), QString()))
                     .isEmpty(),
                 "create Birds B");

        const QString idA = packIdNamed(first, nameA);
        const QString idB = packIdNamed(first, nameB);
        QVERIFY(!idA.isEmpty() && !idB.isEmpty());
        const QString host = first.pack(idA)->cloud->host();
        QCOMPARE(host, first.pack(idB)->cloud->host());

        QSettings().setValue(QStringLiteral("cloud/apiKey/") + host, QStringLiteral("shared-host-key"));

        PackManager migrated;
        QCOMPARE(migrated.apiKey(idA), QStringLiteral("shared-host-key"));
        QCOMPARE(migrated.apiKey(idB), QStringLiteral("shared-host-key"));
        QVERIFY(!QSettings().contains(QStringLiteral("cloud/apiKey/") + host));
    }

    // A legacy key stored under a name equal to a pack id belongs to another host, not that pack
    void legacyKeyNamedLikePackIdIsNotInherited()
    {
        resetPackState();
        PackManager first;
        const QString name = QStringLiteral("Birds C ") + QUuid::createUuid().toString(QUuid::Id128);
        QVERIFY(first.createCloudPack(roboflowAnswers(name, QStringLiteral("birds-c/1"), QString()))
                    .isEmpty());
        const QString id = packIdNamed(first, name);
        QVERIFY(!id.isEmpty());
        QSettings().setValue(QStringLiteral("cloud/apiKey/") + id, QStringLiteral("other-service-key"));

        PackManager migrated;
        QVERIFY(migrated.apiKey(id).isEmpty());
        QVERIFY(!QSettings().contains(QStringLiteral("cloud/apiKey/") + id));
    }

    // An http pack only inherits its own id@host key, never the key saved for the bare host
    void httpPackDoesNotInheritHostKey()
    {
        resetPackState();
        PackManager first;
        const QString name = QStringLiteral("Http D ") + QUuid::createUuid().toString(QUuid::Id128);
        const QString error = first.createCloudPack(QVariantMap{
            {QStringLiteral("service"), QStringLiteral("http")},
            {QStringLiteral("name"), name},
            {QStringLiteral("url"), QStringLiteral("https://shared.example/detect")},
            {QStringLiteral("body"), QStringLiteral("jpeg")},
            {QStringLiteral("responseList"), QStringLiteral("predictions")},
            {QStringLiteral("classNames"), QStringLiteral("a")},
            {QStringLiteral("allowed"), true}});
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QString id = packIdNamed(first, name);
        QVERIFY(!id.isEmpty());
        QSettings().setValue(QStringLiteral("cloud/apiKey/shared.example"),
                             QStringLiteral("other-tenant-key"));

        PackManager migrated;
        QVERIFY(migrated.apiKey(id).isEmpty());

        QSettings().setValue(QStringLiteral("cloud/apiKey/") + id + QStringLiteral("@shared.example"),
                             QStringLiteral("own-key"));
        PackManager again;
        QCOMPARE(again.apiKey(id), QStringLiteral("own-key"));
    }
};

QTemporaryDir TestPackManager::m_settingsIsolationDir;

static void initPackManagerTests()
{
    TestPackManager::initMain();
}
Q_COREAPP_STARTUP_FUNCTION(initPackManagerTests)

QTEST_GUILESS_MAIN(TestPackManager)
#include "tst_packmanager.moc"
