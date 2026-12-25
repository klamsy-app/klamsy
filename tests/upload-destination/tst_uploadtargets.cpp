// Built twice (see CMakeLists.txt): for a brand that allows every upload target and for one with
// BRAND_UPLOAD_TARGETS "gcp".
#include "brand.h"
#include "dataobject.h"
#include "sqldatamanager.h"
#include "test_aimodelcontroller.h"
#include "uploaddestination.h"
#include "uploadmanager.h"

#include <QImage>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {

const QString pack = QStringLiteral("test-pack");

bool limited()
{
    return *Brand::uploadTargets() != '\0';
}

// The settings an app that allows every target leaves behind.
void saveTarget(const QString &id)
{
    QSettings s;
    const QString root = QStringLiteral("upload/pack/") + pack + QLatin1Char('/');
    s.setValue(root + QStringLiteral("destination"), id);
    s.setValue(root + QStringLiteral("http/fileUrl"), QStringLiteral("https://saved.example.org/photo"));
    s.setValue(root + QStringLiteral("http/annotationUrl"), QStringLiteral("https://saved.example.org/boxes"));
    s.setValue(root + QStringLiteral("http/apiKey"), QStringLiteral("k"));
    s.setValue(root + QStringLiteral("roboflow/dataset"), QStringLiteral("garden-birds"));
    s.setValue(root + QStringLiteral("roboflow/apiKey"), QStringLiteral("k"));
    s.setValue(root + QStringLiteral("huggingface/repo"), QStringLiteral("someone/garden-birds"));
    s.setValue(root + QStringLiteral("huggingface/token"), QStringLiteral("k"));
    s.setValue(QStringLiteral("upload/allowed/saved.example.org"), true);
    s.setValue(QStringLiteral("upload/allowed/huggingface.co"), true);
    s.setValue(QStringLiteral("upload/allowed/api.roboflow.com"), true);
    s.setValue(QStringLiteral("upload/allowed/cloud.example.org"), true);
}

void addTargetRows()
{
    QTest::addColumn<QString>("id");
    QTest::newRow("http") << QStringLiteral("http");
    QTest::newRow("roboflow") << QStringLiteral("roboflow-dataset");
    QTest::newRow("hugging face") << QStringLiteral("huggingface-dataset");
}

} // namespace

class TestUploadTargets : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadTargets"));
    }

    void init() { QSettings().clear(); }

    void aProjectsSettingsStayItsOwn()
    {
        const QString model = QStringLiteral("model");
        const QString keys = QStringLiteral("upload/pack/%1/roboflow/apiKey");
        QSettings().setValue(QStringLiteral("upload/pack/model/destination"), QStringLiteral("none"));
        QSettings().setValue(QStringLiteral("upload/pack/model/imageQuality"), 90);
        QSettings().setValue(keys.arg(model), QStringLiteral("secret"));
        UploadManager mgr;
        mgr.ensureProjectSettings(QStringLiteral("project-1"), model);
        mgr.ensureProjectSettings(QStringLiteral("project-2"), model);
        // The key is referred to, not copied
        QVERIFY(!QSettings().contains(keys.arg(QStringLiteral("project-1"))));
        QCOMPARE(mgr.packSettingsSnapshot(QStringLiteral("project-1")).roboflowApiKey, QStringLiteral("secret"));

        mgr.setEditingPackId(QStringLiteral("project-1"));
        mgr.setImageQuality(50);
        mgr.setPhotoSize(QStringLiteral("1024"));
        QVERIFY(!QSettings().contains(keys.arg(QStringLiteral("project-1"))));
        for (const QString &other : {model, QStringLiteral("project-2")}) {
            QCOMPARE(mgr.imageQualityForPack(other), 90);
            QCOMPARE(mgr.photoSizeForPack(other), QStringLiteral("original"));
        }
        // What is sent from a project goes by that project's settings, whatever model made the boxes
        mgr.setProjectKey(QStringLiteral("project-1"));
        QCOMPARE(mgr.imageQualityForPack(model), 50);
        mgr.setProjectKey(QStringLiteral("project-2"));
        QCOMPARE(mgr.imageQualityForPack(model), 90);
        mgr.setProjectKey(QString());
        QCOMPARE(mgr.imageQualityForPack(model), 90);

        mgr.ensureProjectSettings(QStringLiteral("project-3"), QString());
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("project-3")), QStringLiteral("none"));
        mgr.forgetProjectSettings(QStringLiteral("project-1"));
        QCOMPARE(mgr.imageQualityForPack(QStringLiteral("project-1")), 100);
    }

    void anHttpKeyFollowsOnlyTheSameServer_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("key");
        QTest::newRow("same server") << "https://keys.example/other/path" << "secret";
        QTest::newRow("default port written out") << "https://keys.example:443/up" << "secret";
        QTest::newRow("other port") << "https://keys.example:8443/up" << "";
        QTest::newRow("other scheme") << "http://keys.example/up" << "";
        QTest::newRow("other host") << "https://other.example/up" << "";
    }

    void anHttpKeyFollowsOnlyTheSameServer()
    {
        QFETCH(QString, url);
        QFETCH(QString, key);
        QSettings().setValue(QStringLiteral("upload/pack/model/destination"), "none");
        QSettings().setValue(QStringLiteral("upload/pack/model/http/fileUrl"), "https://keys.example/up");
        QSettings().setValue(QStringLiteral("upload/pack/model/http/apiKey"), "secret");
        UploadManager mgr;
        mgr.ensureProjectSettings(QStringLiteral("project-1"), QStringLiteral("model"));
        QSettings().setValue(QStringLiteral("upload/pack/project-1/http/fileUrl"), url);
        QCOMPARE(mgr.packSettingsSnapshot(QStringLiteral("project-1")).httpApiKey, key);
    }

    void aFailureDoesNotKeepTheQueryOfTheAddress()
    {
        const QString comment = UploadDestination::uploadFailureComment(
            QNetworkReply::ContentNotFoundError,
            QStringLiteral("Error transferring https://api.example/up?api_key=secret&name=a.jpg - server replied: no"),
            false, 404);
        QCOMPARE(comment, QStringLiteral("Error transferring https://api.example/up - server replied: no"));
    }

    void settingsOfferOnlyAllowedTargets()
    {
        QStringList shown;
        for (const QVariant &row : UploadManager().destinations())
            shown.append(row.toMap().value(QStringLiteral("id")).toString());
        const QStringList all{QStringLiteral("none"), QStringLiteral("gcp"), QStringLiteral("http"),
                              QStringLiteral("roboflow-dataset"),
                              QStringLiteral("huggingface-dataset")};
        QCOMPARE(shown, limited() ? all.first(2) : all);
    }

    // Roboflow and Hugging Face need no cloud config, only a brand that allows them
    void ownKeyTargetsNeedNoCloud()
    {
        const QStringList ids = UploadDestination::availableIds();
        QCOMPARE(ids.contains(QStringLiteral("roboflow-dataset")), !limited());
        QCOMPARE(ids.contains(QStringLiteral("huggingface-dataset")), !limited());
        QCOMPARE(UploadDestination::hasOwnKeyTarget(), !limited());
    }

    void ownCloudStaysAvailable()
    {
        saveTarget(QStringLiteral("gcp"));
        UploadManager mgr;
        QVERIFY(mgr.packUploadSetUp(pack));
        QCOMPARE(mgr.cannotSendPackStatus(pack, QStringLiteral("user")).value(QStringLiteral("code")),
                 QStringLiteral("Ok"));
    }

    void savedTargetIsUsedOnlyWhenAllowed_data() { addTargetRows(); }
    void savedTargetIsUsedOnlyWhenAllowed()
    {
        QFETCH(QString, id);
        saveTarget(id);
        UploadManager mgr;
        QCOMPARE(mgr.destinationIdForPack(pack), limited() ? QStringLiteral("none") : id);
        QCOMPARE(mgr.packUploadSetUp(pack), !limited());
        QCOMPARE(mgr.cannotSendPackStatus(pack, QStringLiteral("user")).value(QStringLiteral("code")),
                 limited() ? QStringLiteral("NotSetUp") : QStringLiteral("Ok"));

        // Another pack's Send row must not offer it either.
        bool offered = false;
        for (const QVariant &row : mgr.destinationChoicesForPack(
                 QStringLiteral("other"), 1, {pack, QStringLiteral("other")}, {}, QString()))
            offered = offered || row.toMap().value(QStringLiteral("destinationId")) == id;
        QCOMPARE(offered, !limited());

        mgr.setDestinationIdForPack(QStringLiteral("other"), id);
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("other")),
                 limited() ? QStringLiteral("none") : id);
    }

    void globalTargetOfOldVersionsIsUsedOnlyWhenAllowed()
    {
        QSettings().setValue(QStringLiteral("upload/destination"), QStringLiteral("http"));
        QSettings().setValue(QStringLiteral("upload/http/fileUrl"),
                             QStringLiteral("https://saved.example.org/photo"));
        UploadManager mgr;
        mgr.migrateInstalledPacks({pack});
        QCOMPARE(mgr.destinationIdForPack(pack),
                 limited() ? QStringLiteral("none") : QStringLiteral("http"));
    }

    void settingsWithForbiddenTargetBuildNoRequest_data() { addTargetRows(); }
    void settingsWithForbiddenTargetBuildNoRequest()
    {
        QFETCH(QString, id);
        saveTarget(QStringLiteral("gcp"));
        UploadManager mgr;
        UploadManager::PackSettings settings = mgr.packSettingsSnapshot(pack);
        settings.destinationId = id; // past the check made when settings are read
        const auto destination = mgr.sharedDestinationFromSettings(settings);
        QVERIFY(destination);
        QCOMPARE(destination->id(), limited() ? QStringLiteral("none") : id);
        QCOMPARE(mgr.cannotSendReasonForSettings(settings, QStringLiteral("user")),
                 limited() ? UploadDestination::CannotSendReason::NotSetUp
                           : UploadDestination::CannotSendReason::Ok);
    }

    // Hugging Face sends through its own uploader, not the request this test counts
    void sendRunPostsOnlyToAllowedTarget_data()
    {
        QTest::addColumn<QString>("id");
        QTest::newRow("http") << QStringLiteral("http");
        QTest::newRow("roboflow") << QStringLiteral("roboflow-dataset");
    }
    void sendRunPostsOnlyToAllowedTarget()
    {
        QFETCH(QString, id);
        saveTarget(id);
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.setEditingPackId(pack);
        controller.setUploadManager(&mgr);

        const QString photo = m_dir.filePath(QStringLiteral("photo.jpg"));
        QImage image(4, 3, QImage::Format_RGB32);
        image.fill(Qt::gray);
        QVERIFY(image.save(photo));
        const QString hash = QStringLiteral("photohash");
        FileRecord file;
        file.fileName = QStringLiteral("photo.jpg");
        file.fileHash = hash;
        const int fileId = sql.addFile(file);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = hash;
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        controller.beginSendRun({});
        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photo).toString(), hash, false);
        QCOMPARE(controller.postedUploads.size(), limited() ? 0 : 1);
    }

private:
    QTemporaryDir m_dir;
};

QTEST_GUILESS_MAIN(TestUploadTargets)
#include "tst_uploadtargets.moc"
