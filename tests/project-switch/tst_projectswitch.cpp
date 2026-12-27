#include "dataobject.h"
#include "packmanager.h"
#include "projectstore.h"
#include "sqldatamanager.h"

#include <QPainter>
#include <QSqlDatabase>
#include <QJsonDocument>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include "cloudconfig.h"
#include "fake_hub.h"
#include "stand_in.h"
#include "uploadmanager.h"
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QSemaphore>
#include <QTest>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QSqlError>

#include <memory>

QStringList &modelRuns(); // stub_deps.cpp
extern std::atomic_int cloudPhotosSent;
extern std::atomic_bool cloudHeld;
extern QSemaphore cloudAnswer;

namespace {

constexpr int photoWidth = 640;
constexpr int photoHeight = 480;
const QString photoHash = QStringLiteral("switchedphoto");

// One box, told apart from the others by where it is
QVariantList box(int left)
{
    return {QVariantMap{{QStringLiteral("x"), left + 20}, {QStringLiteral("y"), 60},
                        {QStringLiteral("width"), 40}, {QStringLiteral("height"), 40},
                        {QStringLiteral("confidence"), 1.0}, {QStringLiteral("class"), QStringLiteral("0")}}};
}

// The app as far as boxes and projects go: started again, it reads the same database and settings
struct App
{
    PackManager packs;
    SqlDataManager sql;
    DataController data;

    explicit App(const QString &databasePath)
        : sql(databasePath)
        , data(&sql)
    {
        data.setPackManager(&packs);
    }

    bool start(const QString &backupDir, const QString &photo)
    {
        QString error;
        if (!sql.initialize() || !ProjectStore::migrate(sql.database(), data.projectPacks(), backupDir, &error)) {
            qWarning() << error;
            return false;
        }
        data.restoreProject();
        return data.addOpenedImage(photo, photoWidth, photoHeight, photoHash).has_value();
    }
};

} // namespace

// The photos of the built-in pack go to the address the person typed, or to Roboflow
void useStandIn(UploadManager &mgr, LoopController &controller, StandIn &server, const QString &packId,
                const QString &uploadKey, Flavour flavour)
{
    server.flavour = flavour;
    mgr.migrateInstalledPacks({packId});
    mgr.ensureProjectSettings(uploadKey, packId);
    mgr.setProjectKey(uploadKey);
    mgr.setEditingPackId(uploadKey);
    controller.setUploadManager(&mgr);
    if (flavour == Flavour::Roboflow) {
        mgr.setDestinationId(QString::fromLatin1(UploadDestination::roboflowDatasetId));
        mgr.setRoboflowDataset(QStringLiteral("klamsy-test"));
        mgr.setRoboflowApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/api.roboflow.com"), true);
        controller.rewriteToPort = server.serverPort(); // the address of Roboflow is fixed in the code
    } else {
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(server.url());
        mgr.setHttpApiKey(QStringLiteral("k"));
    }
    QSettings().setValue(QStringLiteral("upload/allowed/127.0.0.1"), true);
}

class TestProjectSwitch : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        const QString root = settingsDir().path();
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root);
    }

private:
    static QTemporaryDir &settingsDir()
    {
        static QTemporaryDir dir;
        return dir;
    }

    QTemporaryDir m_dir;
    std::unique_ptr<App> m_app;
    QString m_photo;
    QString m_firstPack;
    QString m_secondPack;

    QString databasePath() const { return m_dir.filePath(QStringLiteral("boxes.db")); }

    // The stored boxes of the photo, by project: what no step may change for a project that
    // is not open
    QMap<int, QString> stored() const
    {
        QMap<int, QString> boxes;
        QSqlQuery query(m_app->sql.database());
        if (!query.exec(QStringLiteral("SELECT ProjectID, AnnotationXML FROM Annotations ORDER BY AnnotationID")))
            qFatal("annotations cannot be read");
        while (query.next())
            boxes[query.value(0).toInt()] += query.value(1).toString();
        return boxes;
    }

    static QMap<int, QString> without(QMap<int, QString> boxes, int project)
    {
        boxes.remove(project);
        return boxes;
    }

    // The left edge of the box on screen, or -1 without one
    int shown() const
    {
        const QList<QVariantMap> boxes = m_app->data.getImagesPredictionsByFileName(m_photo);
        if (boxes.size() != 1)
            return -1;
        return boxes.first().value(QStringLiteral("x")).toInt() - boxes.first().value(QStringLiteral("width")).toInt() / 2;
    }

    void edit(int left) { m_app->data.insertOrUpdatePrediction(m_photo, box(left)); }

    // Another photo of its own pixels, in the open project and with a box when left >= 0
    QString addPhoto(const QString &name, int left, bool recognise = false)
    {
        QImage image(photoWidth, photoHeight, QImage::Format_RGB32);
        image.fill(Qt::gray);
        image.setPixel(name.size(), name.size() + 1, 0xFF112233);
        for (const QChar c : name)
            image.setPixel(c.unicode() % photoWidth, 5, 0xFFAA0000 | c.unicode());
        const QString file = m_dir.filePath(name + QStringLiteral(".png"));
        const QString path = QUrl::fromLocalFile(file).toString();
        if (!image.save(file) || !m_app->data.processImageByPath(path, recognise))
            return {};
        if (left >= 0)
            m_app->data.insertOrUpdatePrediction(path, box(left));
        return path;
    }

    int rowsOfOpenProject() const
    {
        QSqlQuery query(m_app->sql.database());
        const bool ok = query.exec(QStringLiteral("SELECT COUNT(*) FROM Annotations WHERE ProjectID = %1")
                                       .arg(m_app->data.currentProject()));
        return ok && query.next() ? query.value(0).toInt() : -1;
    }

    // The left edge of the one box of this photo, or -1 without one
    int leftOf(const QString &path) const
    {
        const QList<QVariantMap> boxes = m_app->data.getImagesPredictionsByFileName(path);
        if (boxes.size() != 1)
            return -1;
        return boxes.first().value(QStringLiteral("x")).toInt() - boxes.first().value(QStringLiteral("width")).toInt() / 2;
    }

    void startClearProject()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("clear-%1.db").arg(QTest::currentTestFunction())));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        const int project = m_app->data.createProject(QStringLiteral("clearing"), QStringLiteral("diduh"), {});
        QVERIFY(project > 0 && m_app->data.openProject(project));
    }

    // A model that runs on the device, as far as the app can tell; its folder
    static QString installLocal(const QString &id)
    {
        const QString dir = PackManager::installDir() + QLatin1Char('/') + id;
        if (!QDir().mkpath(dir))
            return QString();
        const QList<QPair<QString, QByteArray>> files{
            {QStringLiteral("model.onnx"), "model"},
            {QStringLiteral("manifest.json"),
             QStringLiteral("{\"id\": \"%1\", \"name\": \"%1\", \"model\": \"model.onnx\"}")
                 .arg(id).toUtf8()}};
        for (const auto &file : files) {
            QFile out(dir + QLatin1Char('/') + file.first);
            if (!out.open(QIODevice::WriteOnly) || out.write(file.second) < 0)
                return QString();
        }
        return dir;
    }

    QString addPack(const QString &name)
    {
        const QStringList before = m_app->packs.packIds();
        const QVariantMap answers{{QStringLiteral("service"), QStringLiteral("roboflow")},
                                  {QStringLiteral("name"), name},
                                  {QStringLiteral("model"), name + QStringLiteral("/1")},
                                  {QStringLiteral("apiKey"), QStringLiteral("test-key")},
                                  {QStringLiteral("allowed"), true}};
        const QString problem = m_app->packs.createCloudPack(answers);
        if (!problem.isEmpty()) {
            qWarning() << problem;
            return {};
        }
        const QStringList after = m_app->packs.packIds();
        for (const QString &id : after) {
            if (!before.contains(id))
                return id;
        }
        return {};
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_projectswitch"));
        QSettings().clear();
        QDir(PackManager::installDir()).removeRecursively();
        QDir().mkpath(PackManager::installDir());

        QImage image(photoWidth, photoHeight, QImage::Format_RGB32);
        image.fill(Qt::gray);
        m_photo = m_dir.filePath(QStringLiteral("photo.png"));
        QVERIFY(image.save(m_photo));
    }

    void eachProjectKeepsItsOwnBoxes()
    {
        m_app = std::make_unique<App>(databasePath());
        m_firstPack = addPack(QStringLiteral("first"));
        m_secondPack = addPack(QStringLiteral("second"));
        QVERIFY(!m_firstPack.isEmpty() && !m_secondPack.isEmpty());
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));

        // There is a project from the start
        const int home = m_app->data.currentProject();
        QVERIFY(home > 0);
        QCOMPARE(m_app->data.currentProjectName(), QStringLiteral("My project"));
        edit(10);
        QCOMPARE(shown(), 10);

        const std::optional<int> one = m_app->data.createProject(QStringLiteral("one"), QStringLiteral("bolt"), {});
        const std::optional<int> two = m_app->data.createProject(QStringLiteral("two"),
                                                                 QStringLiteral("nut\n\n washer \nNut"), {});
        QVERIFY(*one > 0 && *two > 0);
        QCOMPARE(m_app->data.createProject(QStringLiteral("  "), QString(), {}), 0);
        QCOMPARE(m_app->data.currentProject(), *two);
        QCOMPARE(m_app->data.currentProjectName(), QStringLiteral("two"));
        const QVariantList own = m_app->data.ownProjects();
        QCOMPARE(own.size(), 3);
        QCOMPARE(own.at(2).toMap().value(QStringLiteral("classes")).toInt(), 2);
        // A cloud model is in use, and the classes of one's own project can still grow
        QVERIFY(m_app->data.addClassToPack(m_firstPack, QStringLiteral("spring")) >= 0);
        // In the pack's own project the classes are the server's
        QVERIFY(m_app->data.openProject(home));
        QSqlQuery origin(m_app->sql.database());
        const auto setOrigin = [&](const QVariant &packId) {
            origin.prepare(QStringLiteral("UPDATE Projects SET OriginPackID = ? WHERE ProjectID = ?"));
            origin.addBindValue(packId);
            origin.addBindValue(home);
            return origin.exec();
        };
        QVERIFY(setOrigin(m_firstPack));
        QCOMPARE(m_app->data.addClassToPack(m_firstPack, QStringLiteral("spring")), -1);
        QVERIFY(setOrigin(QString()));

        // While photos are sent the app stays where it is
        QVERIFY(m_app->data.openProject(*one));
        m_app->data.setProjectLocked(true);
        QVERIFY(!m_app->data.openProject(*two));
        QCOMPARE(m_app->data.createProject(QStringLiteral("three"), QString(), {}), 0);
        QCOMPARE(m_app->data.currentProject(), *one);
        m_app->data.setProjectLocked(false);
        QVERIFY(m_app->data.openProject(home));

        // Switch: an open photo shows the boxes of the project it is now in
        QVERIFY(m_app->data.openProject(*one));
        QCOMPARE(shown(), -1);
        auto before = stored();
        edit(100);
        QCOMPARE(without(stored(), *one), before);
        QVERIFY(m_app->data.openProject(*two));
        QCOMPARE(shown(), -1);
        before = stored();
        edit(200);
        QCOMPARE(without(stored(), *two), before);
        QCOMPARE(stored().size(), 3);

        // Edit
        QVERIFY(m_app->data.openProject(*one));
        QCOMPARE(shown(), 100);
        before = stored();
        edit(120);
        QCOMPARE(shown(), 120);
        QCOMPARE(without(stored(), *one), without(before, *one));
        QVERIFY(stored().value(*one) != before.value(*one));

        // Delete, as Clear does
        before = stored();
        m_app->data.deletePrediction(m_photo);
        QCOMPARE(shown(), -1);
        QCOMPARE(stored(), without(before, *one));

        // Undo: the boxes come back, with the pack they had
        m_app->data.keepPackOfNextSave(m_photo, m_firstPack);
        edit(120);
        QCOMPARE(shown(), 120);
        QCOMPARE(without(stored(), *one), without(before, *one));

        // An edit saved as delete and save, then switched away from before anything else
        m_app->data.deletePrediction(m_photo, true);
        edit(140);
        QVERIFY(m_app->data.openProject(*two));
        QCOMPARE(shown(), 200);
        QCOMPARE(without(stored(), *one), without(before, *one));

        // Back to the first project
        before = stored();
        QVERIFY(m_app->data.openProject(home));
        QCOMPARE(shown(), 10);
        edit(30);
        QCOMPARE(stored().value(*one), before.value(*one));
        QCOMPARE(stored().value(*two), before.value(*two));
        before = stored();
        m_app->data.deletePrediction(m_photo);
        QCOMPARE(stored().value(*one), before.value(*one));
        QCOMPARE(stored().value(*two), before.value(*two));
        QCOMPARE(stored().size(), 2);
        edit(30);

        // Restart: the open project is open again, with its boxes
        QVERIFY(m_app->data.openProject(*two));
        before = stored();
        m_app.reset();
        m_app = std::make_unique<App>(databasePath());
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        QCOMPARE(m_app->data.currentProject(), *two);
        m_app->data.ensurePredictionsLoaded(photoHash);
        QCOMPARE(shown(), 200);
        QCOMPARE(stored(), before);
        edit(220);
        QCOMPARE(without(stored(), *two), without(before, *two));

        // Another pack coming into use leaves the project open, and nothing is looked for with it
        QVERIFY(m_app->data.openProject(*one));
        QVERIFY(m_app->data.addModelToProject(m_firstPack));
        before = stored();
        QSignalSpy left(&m_app->data, &DataController::currentProjectChanged);
        QVERIFY(m_app->packs.activate(m_secondPack));
        QCOMPARE(left.size(), 0);
        QCOMPARE(m_app->data.currentProject(), *one);
        QVERIFY(!m_app->data.projectHasModel());
        QCOMPARE(stored(), before);
        // Not added: the project's own model is in use again
        m_app->data.useProjectModel();
        QCOMPARE(m_app->packs.activeId(), m_firstPack);
        QVERIFY(m_app->data.projectHasModel());
    }

    void theLastProjectStays()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("last.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        const int home = m_app->data.currentProject();
        QVERIFY(!m_app->data.deleteProject(home, 0));
        QCOMPARE(m_app->data.currentProject(), home);

        const int other = m_app->data.createProject(QStringLiteral("other"), QString(), {});
        QVERIFY(m_app->data.deleteProject(other, 0));
        QCOMPARE(m_app->data.currentProject(), home);
    }

    void boxesOfAPersonsProjectDoNotNameThePacksClasses()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("classes.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        QVERIFY(m_app->data.createProject(QStringLiteral("own"), QStringLiteral("bolt"), {}) > 0);
        edit(10);

        const auto classes = ProjectStore::classesOfPhoto(m_app->sql.database(), 1, m_firstPack);
        for (const ProjectStore::Class &projectClass : classes)
            QVERIFY(projectClass.name != QStringLiteral("bolt"));
    }

    void aModelsClassAskedForByNameIsKept()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("kept.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        const int project = m_app->data.createProject(QStringLiteral("own"), QStringLiteral("bolt"), {});
        QVERIFY(project > 0);
        QSqlQuery query(m_app->sql.database());
        QVERIFY(query.exec(QStringLiteral("UPDATE Classes SET AddedByPack = 'model', Verified = 1, Kept = 0")));

        QVERIFY(m_app->data.addClassToPack(m_firstPack, QStringLiteral("Bolt")) >= 0);

        QVERIFY(query.exec(QStringLiteral("SELECT Kept FROM Classes WHERE Name = 'bolt'")) && query.next());
        QCOMPARE(query.value(0).toInt(), 1);
    }

    void theProjectThatTookTheBoxesIsShownWithThem()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("deleted.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        const int keeper = m_app->data.createProject(QStringLiteral("keeper"), QStringLiteral("bolt"), {});
        const int gone = m_app->data.createProject(QStringLiteral("gone"), QStringLiteral("bolt"), {});
        QVERIFY(keeper > 0 && gone > 0);
        edit(100);

        QVERIFY(m_app->data.deleteProject(gone, keeper));

        QCOMPARE(m_app->data.currentProject(), keeper);
        QCOMPARE(shown(), 100);

        // Deleting a project that is not open moves its boxes into view too
        const int other = m_app->data.createProject(QStringLiteral("other"), QStringLiteral("bolt"), {});
        QVERIFY(m_app->data.openProject(keeper));
        m_app->data.deletePrediction(m_photo);
        QVERIFY(m_app->data.openProject(other));
        edit(120);
        QVERIFY(m_app->data.openProject(keeper));
        QVERIFY(m_app->data.deleteProject(other, keeper));
        QCOMPARE(m_app->data.currentProject(), keeper);
        QCOMPARE(shown(), 120);
    }

    // What the previous release does to a photo: it knows nothing of projects
    // A kill between two writes would leave the box in its pack's project
    void aBoxIsWrittenWithItsProject()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("onewrite.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        const int own = m_app->data.createProject(QStringLiteral("own"), QStringLiteral("bolt"), {});
        QVERIFY(own > 0);
        QSqlQuery query(m_app->sql.database());
        QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER noSecondWrite BEFORE UPDATE OF ProjectID ON Annotations "
                                          "BEGIN SELECT RAISE(ABORT, 'two writes'); END")));
        edit(100);

        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM Annotations WHERE ProjectID = %1").arg(own)));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
    }

    // A photo not opened since the app started is known to the database all the same
    void anotherProjectIsNamedForAPhotoNotYetOpened()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("unopened.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        edit(10);
        const int own = m_app->data.createProject(QStringLiteral("own"), QStringLiteral("bolt"), {});
        QVERIFY(own > 0);
        // The stored hash is the one of the file's content, as the app makes it
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && QImage(m_photo).save(&buffer, "JPG"));
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(jpeg, QCryptographicHash::Md5).toHex());
        QSqlQuery query(m_app->sql.database());
        QVERIFY(query.exec(QStringLiteral("UPDATE Files SET FileHash = '%1'").arg(hash)));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO ProjectPhotos (ProjectID, FileID) VALUES (%1, 1)").arg(own)));
        const int shownProject = m_app->data.currentProject();
        query.finish();

        m_app.reset();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("unopened.db")));
        QVERIFY(m_app->sql.initialize());
        m_app->data.restoreProject();
        const QStringList others = m_app->data.otherProjectsUsing(m_photo);
        QVERIFY(shownProject > 0);
        QCOMPARE(others.size(), 1);
    }

    void aClassOfAPersonsOwnStaysBehindTheCloud()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("cloud.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        const int project = m_app->data.createProject(QStringLiteral("own"), QStringLiteral("diduh"), {});
        QVERIFY(m_app->data.openProject(project));
        const QString hash = m_app->data.getImageHashByPath(m_photo);
        QVERIFY(m_app->data.classesUnknownToServer(hash).isEmpty());
        edit(100);
        QCOMPARE(m_app->data.classesUnknownToServer(hash), QStringList{QStringLiteral("diduh")});
    }

    void aPhotoRemovedFromAProjectTakesItsBoxesThereOnly()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("removed.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int first = d.createProject(QStringLiteral("first"), QStringLiteral("diduh"), {});
        const int second = d.createProject(QStringLiteral("second"), QStringLiteral("diduh"), {});
        QVERIFY(d.openProject(first));
        edit(100);
        QVERIFY(d.openProject(second));
        edit(300);
        QCOMPARE(d.boxesInProject({m_photo}), 1);
        const QMap<int, QString> before = stored();

        QVERIFY(d.removeFromProject({m_photo}));
        QCOMPARE(stored(), without(before, second));
        QCOMPARE(d.boxesInProject({m_photo}), 0);
        QVERIFY(d.otherProjectsUsing(m_photo).contains(QStringLiteral("first")));

        QVERIFY(d.undoRemoveFromProject());
        QCOMPARE(stored(), before);
        QCOMPARE(d.boxesInProject({m_photo}), 1);
        QVERIFY(!d.undoRemoveFromProject());

        // A copy of the same picture stays in the strip: the boxes are its boxes too
        QVERIFY(d.removeFromProject({m_photo}, {m_photo}));
        QCOMPARE(stored(), before);
    }

    void theStripIsWhatTheDatabaseHolds()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("strip.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int gone = d.createProject(QStringLiteral("gone"), QString(), {});
        QVERIFY(gone > 0);
        // A photo without any box belongs to the project it was opened in
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        QCOMPARE(d.photosOfProject(), QStringList{m_photo});
        const int keeper = d.createProject(QStringLiteral("keeper"), QString(), {});
        QVERIFY(d.openProject(keeper));
        QVERIFY(d.photosOfProject().isEmpty());

        // Its photos come along when a project is deleted and its boxes are kept
        QVERIFY(d.openProject(gone));
        QVERIFY(d.deleteProject(gone, keeper));
        QVERIFY(d.openProject(keeper));
        QCOMPARE(d.photosOfProject(), QStringList{m_photo});
    }

    void everyProjectsSavedStripJoinsTheDatabaseOnceAndTheListsGo()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("saved-strips.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int a = d.createProject(QStringLiteral("a"), QString(), {});
        const int b = d.createProject(QStringLiteral("b"), QString(), {});
        QVERIFY(a > 0 && b > 0);
        const auto run = [this](const QString &sql) {
            QSqlQuery query(m_app->sql.database());
            QVERIFY2(query.exec(sql), qPrintable(query.lastError().text()));
        };
        const auto scalar = [this](const QString &sql) {
            QSqlQuery query(m_app->sql.database());
            return query.exec(sql) && query.next() ? query.value(0).toString() : QStringLiteral("?");
        };
        for (int id = 2; id <= 6; ++id)
            run(QStringLiteral("INSERT INTO Files (FileID, UserID, FileName, FileHash, UpdateDate) "
                               "VALUES (%1, 1, 'file:///p%1.jpg', 'hash%1', '2026-12-01T10:00:00')").arg(id));
        run(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML, UpdateDate) VALUES "
                           "(2, %1, '<annotation><object><name>0</name></object></annotation>', '2026-12-01T10:00:00'), "
                           "(3, %2, '<annotation><object><name>0</name></object></annotation>', '2026-12-01T10:00:00')")
                .arg(a).arg(b));
        run(QStringLiteral("INSERT INTO ProjectPhotos (ProjectID, FileID) VALUES (%1, 2), (%2, 3), (%2, 4)").arg(a).arg(b));

        // What an older version kept: a list per project, one of a project since deleted, and
        // paths the database does not know
        const auto list = [](const QStringList &paths) {
            QJsonArray array;
            for (const QString &path : paths)
                array.append(QStringLiteral("file:///%1.jpg").arg(path));
            return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
        };
        {
            QSettings settings;
            settings.setValue(QStringLiteral("Session/openedImages_%1").arg(a), list({"p2", "p3"}));
            settings.setValue(QStringLiteral("Session/openedImages_%1").arg(b), list({"p3", "p5", "nowhere"}));
            settings.setValue(QStringLiteral("Session/openedImages_999"), list({"p6"}));
        }
        const QMap<int, QString> boxes = stored();

        QVERIFY(d.openProject(a));
        d.adoptSavedStrips();
        const auto strip = [&d](int project) {
            const bool opened = d.openProject(project);
            Q_UNUSED(opened);
            return d.photosOfProject();
        };
        QCOMPARE(strip(a), (QStringList{"file:///p2.jpg"}));
        QCOMPARE(strip(b), (QStringList{"file:///p3.jpg", "file:///p4.jpg", "file:///p5.jpg"}));
        // A photo of another project is not added to a project by that project's list
        QCOMPARE(scalar(QStringLiteral("SELECT group_concat(ProjectID) FROM ProjectPhotos WHERE FileID = 3")),
                 QString::number(b));
        // A list of a deleted project has no project to give its photo to
        QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM ProjectPhotos WHERE FileID = 6")), QStringLiteral("0"));
        QCOMPARE(stored(), boxes);
        QSettings settings;
        settings.beginGroup(QStringLiteral("Session"));
        QVERIFY2(settings.childKeys().filter(QStringLiteral("openedImages")).isEmpty(),
                 qPrintable(settings.childKeys().join(QLatin1Char(','))));

        // A second start finds the same strips
        d.adoptSavedStrips();
        QCOMPARE(strip(a), (QStringList{"file:///p2.jpg"}));
        QCOMPARE(strip(b), (QStringList{"file:///p3.jpg", "file:///p4.jpg", "file:///p5.jpg"}));
        QCOMPARE(stored(), boxes);
    }

    void aPhotoOpenedWithoutABoxStaysInItsProject()
    {
        QSettings().clear();
        const QString path = m_dir.filePath(QStringLiteral("no-box.db"));
        m_app = std::make_unique<App>(path);
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        QCOMPARE(m_app->data.photosOfProject(), QStringList{m_photo});

        // After a restart
        m_app = std::make_unique<App>(path);
        QVERIFY(m_app->packs.activate(m_firstPack));
        QString error;
        QVERIFY(m_app->sql.initialize());
        QVERIFY2(ProjectStore::migrate(m_app->sql.database(), m_app->data.projectPacks(), m_dir.path(), &error),
                 qPrintable(error));
        m_app->data.restoreProject();
        QCOMPARE(m_app->data.photosOfProject(), QStringList{m_photo});

        // Opened again in another project, it is in both; taken out of one, it stays in the other
        const int first = m_app->data.currentProject();
        const int second = m_app->data.createProject(QStringLiteral("second"), QString(), {});
        QVERIFY(m_app->data.openProject(second));
        QVERIFY(m_app->data.photosOfProject().isEmpty());
        QVERIFY(m_app->data.addOpenedImage(m_photo, photoWidth, photoHeight, photoHash).has_value());
        QCOMPARE(m_app->data.photosOfProject(), QStringList{m_photo});
        QVERIFY(m_app->data.removeFromProject({m_photo}));
        QVERIFY(m_app->data.photosOfProject().isEmpty());
        QVERIFY(m_app->data.openProject(first));
        QCOMPARE(m_app->data.photosOfProject(), QStringList{m_photo});
    }

    void openingAndClosingAPhotoLeavesItsBoxesAlone()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("open-close.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("own"), QStringLiteral("bolt"), {});
        QVERIFY(d.openProject(project));
        edit(100);
        const auto snapshot = [this] {
            QStringList rows;
            QSqlQuery query(m_app->sql.database());
            if (!query.exec(QStringLiteral("SELECT AnnotationID, ProjectID, FileID, UpdateDate, AnnotationXML "
                                           "FROM Annotations UNION ALL "
                                           "SELECT ID, ProjectID, FileID, ReplacedAt, AnnotationXML FROM ReplacedBoxes")))
                return QStringList();
            while (query.next()) {
                QStringList row;
                for (int i = 0; i < 5; ++i)
                    row.append(query.value(i).toString());
                rows.append(row.join(QLatin1Char('|')));
            }
            rows.sort();
            return rows;
        };
        const QStringList before = snapshot();
        QVERIFY(!before.isEmpty());
        for (int i = 0; i < 3; ++i) {
            QVERIFY(d.addOpenedImage(m_photo, photoWidth, photoHeight, photoHash).has_value());
            d.removeOpenedFileName(m_photo);
        }
        QCOMPARE(snapshot(), before);
    }

    // A database may hold a send row in a project the photo is not in: it is not that project's to send
    void onlyThePhotosOfTheOpenProjectAreSent()
    {
        startClearProject();
        const int first = m_app->data.currentProject();
        const QString photo = addPhoto(QStringLiteral("of-the-first"), 100);
        QVERIFY(!photo.isEmpty());
        const int second = m_app->data.createProject(QStringLiteral("other"), QStringLiteral("diduh"), {});
        QVERIFY(second > 0 && m_app->data.openProject(second));
        QSqlQuery query(m_app->sql.database());
        query.prepare(QStringLiteral("INSERT OR IGNORE INTO ProjectSendHistory (FileID, FileHash, ProjectID) "
                                     "SELECT FileID, FileHash, %1 FROM Files WHERE FileName = ?").arg(second));
        query.addBindValue(photo);
        QVERIFY2(query.exec() && query.numRowsAffected() == 1, qPrintable(query.lastError().text()));
        const auto queued = [this, &photo] {
            for (const auto &image : m_app->sql.selectUnsentFullImages(QString(), -1, false)) {
                if (image.first == photo)
                    return true;
            }
            return false;
        };
        QVERIFY(!queued());
        QVERIFY(m_app->data.openProject(first));
        QVERIFY(queued());
    }

    // The offer to undo goes with a change of project, and so does the undo
    // The screen of all photos: counts by filter, days newest first, one day a page at a time
    void photosAreListedByDayAndFilter()
    {
        startClearProject();
        const QString empty = addPhoto(QStringLiteral("listed-a"), -1);
        const QString sent = addPhoto(QStringLiteral("listed-bb"), 100);
        const QString waiting = addPhoto(QStringLiteral("listed-ccc"), 200);
        QVERIFY(!empty.isEmpty() && !sent.isEmpty() && !waiting.isEmpty());
        QSqlQuery query(m_app->sql.database());
        const auto run = [&query](const QString &sql, const QString &path) {
            query.prepare(sql);
            query.addBindValue(path);
            return query.exec();
        };
        QVERIFY2(run(QStringLiteral("UPDATE Files SET UpdateDate = '2026-12-01T10:00:00' WHERE FileName = ?"), empty),
                 qPrintable(query.lastError().text()));
        const QString filter = QStringLiteral("SELECT FileID FROM Files WHERE FileName = ?");
        QVERIFY2(run(QStringLiteral("DELETE FROM ProjectSendHistory WHERE FileID = (%1)").arg(filter), sent),
                 qPrintable(query.lastError().text()));
        QVERIFY2(run(QStringLiteral("INSERT INTO ProjectSendHistory (FileID, FileHash, SendAnnotationDate, "
                                    "SendAnnotationStatus, ProjectID) SELECT FileID, FileHash, '2999-01-01T00:00:00', "
                                    "%1, %2 FROM Files WHERE FileName = ?")
                             .arg(int(sendStatus::succeeded)).arg(m_app->data.currentProject()), sent),
                 qPrintable(query.lastError().text()));

        // With the photo the project was started with: it has no box and was added today
        const int blank = m_app->data.photoFilterCounts().at(0).toInt() - 3;
        // Not sent: every such photo, with boxes or without
        QCOMPARE(m_app->data.photoFilterCounts(), (QVariantList{3 + blank, 1 + blank, 2, 2 + blank}));
        const QVariantList days = m_app->data.photoDays(0);
        QCOMPARE(days.size(), 2);
        QCOMPARE(days.last().toMap().value(QStringLiteral("day")).toString(), QStringLiteral("2026-12-01"));
        QCOMPARE(days.last().toMap().value(QStringLiteral("count")).toInt(), 1);
        const QString today = days.first().toMap().value(QStringLiteral("day")).toString();
        const QVariantList page = m_app->data.photosOfDay(2, today, 0, 1);
        QCOMPARE(page.size(), 1);
        QCOMPARE(page.first().toMap().value(QStringLiteral("path")).toString(), waiting);
        QCOMPARE(page.first().toMap().value(QStringLiteral("boxes")).toInt(), 1);
        QCOMPARE(m_app->data.photosOfDay(2, today, 1, 1).first().toMap().value(QStringLiteral("path")).toString(), sent);
        QCOMPARE(m_app->data.photosOfDay(3, today, 0, 10).size(), 1 + blank);

        // A photo without boxes counts as sent once its file went
        QVERIFY2(run(QStringLiteral("DELETE FROM ProjectSendHistory WHERE FileID = (%1)").arg(filter), empty),
                 qPrintable(query.lastError().text()));
        QVERIFY2(run(QStringLiteral("INSERT INTO ProjectSendHistory (FileID, FileHash, SendFileStatus, ProjectID) "
                                    "SELECT FileID, FileHash, %1, %2 FROM Files WHERE FileName = ?")
                             .arg(int(sendStatus::succeeded)).arg(m_app->data.currentProject()), empty),
                 qPrintable(query.lastError().text()));
        QCOMPARE(m_app->data.photoFilterCounts().at(3).toInt(), 1 + blank);
    }

    // Before a send the files are read while the screen's thread goes on, once each
    void hashesAreReadInTheBackground()
    {
        startClearProject();
        QStringList photos;
        for (int i = 0; i < 40; ++i) {
            QImage image(photoWidth, photoHeight, QImage::Format_RGB32);
            image.fill(QColor(i * 6, 90, 90));
            const QString file = m_dir.filePath(QStringLiteral("background-%1.png").arg(i));
            QVERIFY(image.save(file));
            photos << QUrl::fromLocalFile(file).toString();
        }
        const int read = DataController::photoFilesReadForHash();
        int turns = 0;
        QTimer ticking;
        QObject::connect(&ticking, &QTimer::timeout, [&turns] { ++turns; });
        ticking.start(0);
        m_app->data.readHashesInBackground(photos);
        ticking.stop();
        QVERIFY2(turns > 0, "nothing else ran while the files were read");
        QCOMPARE(DataController::photoFilesReadForHash() - read, int(photos.size()));
        for (const QString &photo : std::as_const(photos))
            QVERIFY(!m_app->data.fileStillHasHash(photo, QStringLiteral("another picture")));
        QCOMPARE(DataController::photoFilesReadForHash() - read, int(photos.size()));
    }

    // Hundreds are removed and ticked at once: a photo is known by its record, not by its file
    void selectingAndRemovingReadNoPhotoFile()
    {
        startClearProject();
        const int project = m_app->data.currentProject();
        QStringList photos;
        for (int i = 0; i < 200; ++i)
        {
            // The number in black blocks, large enough to outlast the JPEG the hash is taken of
            QImage image(photoWidth, photoHeight, QImage::Format_RGB32);
            image.fill(Qt::gray);
            QPainter painter(&image);
            for (int bit = 0; bit < 8; ++bit) {
                if (i >> bit & 1)
                    painter.fillRect(bit * 64, 64, 32, 32, Qt::black);
            }
            painter.end();
            const QString file = m_dir.filePath(QStringLiteral("unread-%1.png").arg(i));
            const QString path = QUrl::fromLocalFile(file).toString();
            QVERIFY(image.save(file) && m_app->data.processImageByPath(path, false));
            m_app->data.insertOrUpdatePrediction(path, box(10));
            photos.append(path);
        }
        QSqlQuery query(m_app->sql.database());
        QVERIFY(query.exec(QStringLiteral("DELETE FROM FilePathHash")));
        // The app as started again: nothing of the files is remembered
        const QString database = m_app->sql.database().databaseName();
        m_app.reset();
        m_app = std::make_unique<App>(database);
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->data.openProject(project));

        const int read = DataController::photoFilesReadForHash();
        QCOMPARE(m_app->data.boxesInAllProjects(photos), 200);
        for (const QString &photo : std::as_const(photos))
            QVERIFY(!m_app->data.hashOfPhoto(photo).isEmpty());
        const QString removed = photos.takeFirst();
        QVERIFY(m_app->data.removeFromProject({removed}, photos));
        QCOMPARE(m_app->data.photosOfProject().size(), 199);
        QCOMPARE(DataController::photoFilesReadForHash(), read);

        // Sending reads each file, and notices one that was replaced
        const QString first = photos.at(0);
        const QString recorded = m_app->data.hashOfPhoto(first);
        QVERIFY(m_app->data.fileStillHasHash(first, recorded));
        QImage other(photoWidth, photoHeight, QImage::Format_RGB32);
        other.fill(Qt::black);
        QVERIFY(other.save(QUrl(photos.at(1)).toLocalFile()));
        QVERIFY(!m_app->data.fileStillHasHash(photos.at(1), m_app->data.hashOfPhoto(photos.at(1))));
    }

    // A box keeps its id through later saves; what is sent or exported has none
    void aSavedBoxKeepsItsId()
    {
        startClearProject();
        const QString photo = addPhoto(QStringLiteral("ids"), 10);
        const auto idOfOnly = [this, &photo] {
            const QList<QVariantMap> boxes = m_app->data.getImagesPredictionsByFileName(photo);
            return boxes.size() == 1 ? boxes.first().value(QStringLiteral("boxId")).toString() : QString();
        };
        const QString id = idOfOnly();
        QVERIFY(!id.isEmpty());
        // Handed back without the id, as a list read before the box was saved
        m_app->data.insertOrUpdatePrediction(photo, box(10));
        QCOMPARE(idOfOnly(), id);
        const QString hash = m_app->data.hashOfPhoto(photo);
        QDomDocument sent;
        m_app->data.populateXmlDoc(sent, hash, QStringLiteral("ids.jpg"), false);
        QCOMPARE(sent.elementsByTagName(QStringLiteral("object")).size(), 1);
        QCOMPARE(sent.elementsByTagName(QStringLiteral("id")).size(), 0);
    }

    // A renamed class keeps its number, so a box recognised afterwards shows the new name
    void aRenamedClassNamesBoxesMadeLater()
    {
        startClearProject();
        const QString pack = m_app->packs.activeId();
        const QString earlier = addPhoto(QStringLiteral("earlier"), 10);
        const QString number = m_app->data.getImagesPredictionsByFileName(earlier).value(0)
                                       .value(QStringLiteral("class")).toString();
        QCOMPARE(m_app->data.renameProjectClass(pack, number.toInt(), QStringLiteral("my thing")), QString());
        const QString later = addPhoto(QStringLiteral("later"), 30);
        QCOMPARE(m_app->data.classNamesForPhoto(later, pack).value(number).toString(),
                 QStringLiteral("my thing"));
    }

    // A model that does not run is named once, and again after the ticks change
    void aFailedModelIsNamedOnceUntilTheTicksChange()
    {
        startClearProject();
        QSignalSpy told(&m_app->data, &DataController::otherModelFailed);
        m_app->data.reportModelFailed(QStringLiteral("stand-in"));
        m_app->data.reportModelFailed(QStringLiteral("stand-in"));
        m_app->data.reportModelFailed(QStringLiteral("another"));
        QCOMPARE(told.size(), 2);
        const int project = m_app->data.currentProject();
        QVERIFY(m_app->data.setModelOfProject(project, m_secondPack, true));
        QVERIFY(m_app->data.setModelTicked(project, m_secondPack, false));
        m_app->data.reportModelFailed(QStringLiteral("stand-in"));
        QCOMPARE(told.size(), 3);
    }

    // A cloud model recognises alone, however it came to be ticked, and again each time its
    // project is opened; a deleted model recognises nothing
    void theTickedCloudModelIsTheOneThatRecognises()
    {
        startClearProject();
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("two models"), m_firstPack, {});
        const int other = d.createProject(QStringLiteral("one model"), m_firstPack, {});
        QVERIFY(d.setModelOfProject(project, m_firstPack, true));
        QVERIFY(d.setModelTicked(project, m_firstPack, true));
        QVERIFY(d.setModelOfProject(other, m_firstPack, true));
        QVERIFY(d.openProject(project));
        QVERIFY(d.addModelToProject(m_secondPack));
        d.useProjectModel(); // as closing the models panel does
        QCOMPARE(m_app->packs.activeId(), m_secondPack);
        QCOMPARE(d.recognisingModels(), QStringList{m_secondPack});

        QVERIFY(d.openProject(other));
        QVERIFY(d.openProject(project));
        QCOMPARE(d.recognisingModels(), QStringList{m_secondPack});

        const QString third = addPack(QStringLiteral("third"));
        QVERIFY(!third.isEmpty());
        QVERIFY(d.addModelToProject(third));
        QCOMPARE(m_app->packs.removePack(third), QString());
        QVERIFY(!d.recognisingModels().contains(third));
    }

    // A tick means one thing on the project's page, in the title panel and among the facts in
    // Projects: the model recognises
    void aTickAtAModelMeansItRecognises()
    {
        const QString dir = installLocal(QStringLiteral("local-one"));
        QVERIFY(!dir.isEmpty());
        const auto cleanUp = qScopeGuard([&]() { QDir(dir).removeRecursively(); });

        startClearProject();
        DataController &d = m_app->data;
        const QString model = QStringLiteral("local-one");
        const int project = d.createProject(QStringLiteral("bare"), {}, {});
        QVERIFY(project > 0 && d.openProject(project));
        const auto tickedOnThePage = [&]() {
            const QVariantList models = d.projectDetails(project).value(QStringLiteral("models")).toList();
            return std::any_of(models.cbegin(), models.cend(), [&](const QVariant &entry) {
                return entry.toMap().value(QStringLiteral("packId")) == model
                       && entry.toMap().value(QStringLiteral("used")).toBool();
            });
        };
        const auto namedInProjects = [&]() {
            const QVariantList known = d.ownProjects();
            for (const QVariant &entry : known) {
                if (entry.toMap().value(QStringLiteral("projectId")) == project)
                    return entry.toMap().value(QStringLiteral("models")).toStringList();
            }
            return QStringList();
        };
        const auto aNewPhotoIsRecognised = [&](const QString &name) {
            modelRuns().clear();
            if (addPhoto(name, -1, true).isEmpty())
                return false;
            QThreadPool::globalInstance()->waitForDone();
            QCoreApplication::processEvents();
            return !modelRuns().isEmpty();
        };

        QVERIFY(!aNewPhotoIsRecognised(QStringLiteral("without")));
        QVERIFY(namedInProjects().isEmpty());

        QVERIFY(d.setModelOfProject(project, model, true));
        QVERIFY(tickedOnThePage());
        QCOMPARE(namedInProjects(), QStringList{model});
        QVERIFY(aNewPhotoIsRecognised(QStringLiteral("added")));

        // Unticked in the title panel: the page and the facts say the same
        QVERIFY(d.setModelTicked(project, model, false));
        QVERIFY(!tickedOnThePage());
        QVERIFY(namedInProjects().isEmpty());
        QVERIFY(!aNewPhotoIsRecognised(QStringLiteral("off")));

        QVERIFY(d.setModelOfProject(project, model, true));
        QVERIFY(tickedOnThePage());
        QVERIFY(aNewPhotoIsRecognised(QStringLiteral("on again")));

        // Unticking stops the model and takes nothing out
        QVERIFY(d.setModelOfProject(project, model, false));
        QVERIFY(d.isModelOfProject(model));
        QVERIFY(!tickedOnThePage());
    }

    // A photo's name holds the account only when it is asked for, for the brand's own server
    void aPhotoNameHoldsTheAccountOnlyWhenAsked()
    {
        startClearProject();
        DataController &d = m_app->data;
        Settings settings;
        settings.userName = QStringLiteral("ivan");
        d.updateSettings(settings);
        const QString path = addPhoto(QStringLiteral("named"), 3);
        QVERIFY(!path.isEmpty());
        const QString hash = d.getImageHashByPath(path);

        const QString plain = d.getNormalizedFileName(hash, false);
        QVERIFY2(plain.startsWith(QStringLiteral("named_%1_").arg(qMin(photoWidth, photoHeight))),
                 qPrintable(plain));
        const QString own = d.getNormalizedFileName(hash, false, settings.userName);
        QCOMPARE(own, QString(plain).insert(plain.indexOf(QLatin1Char('_')), QStringLiteral("_ivan")));
        QCOMPARE(d.getNormalizedFileName(hash, false), plain);
    }

    void theAccountNameIsSentOnlyToTheBrandsOwnServer_data()
    {
        QTest::addColumn<QString>("account");
        QTest::addColumn<int>("flavour");
        const QList<std::pair<const char *, QString>> accounts{
            {"a space", QStringLiteral("ivan petrov")},
            {"Cyrillic", QStringLiteral("Іван")},
            {"an underscore", QStringLiteral("ivan_p")},
            {"a slash", QStringLiteral("ivan/p")},
            {"part of the photo's name", QStringLiteral("street")}};
        for (const auto &[label, account] : accounts) {
            QTest::addRow("own server, %s", label) << account << int(Flavour::Http);
            QTest::addRow("Roboflow, %s", label) << account << int(Flavour::Roboflow);
        }
    }

    // An edition with a server of its own still sends elsewhere: nothing of the account goes there
    void theAccountNameIsSentOnlyToTheBrandsOwnServer()
    {
        QFETCH(QString, account);
        QFETCH(int, flavour);
        startClearProject();
        const auto restore = qScopeGuard([]() { CloudConfig::setEndpointsForTests({}); });
        CloudConfig::setEndpointsForTests({{QStringLiteral("file"), QUrl(QStringLiteral("http://localhost/file"))}});
        DataController &d = m_app->data;
        Settings settings;
        settings.userName = account;
        d.updateSettings(settings);
        const QString path = addPhoto(QStringLiteral("my_street"), 3);
        QVERIFY(!path.isEmpty());

        LoopController controller(d, &m_app->sql);
        controller.updateSettings(settings);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        useStandIn(mgr, controller, server, m_firstPack,
                   QStringLiteral("project-%1").arg(d.currentProject()), Flavour(flavour));
        QVERIFY(controller.beginSendRun({}));
        controller.driveSendPhotoListForTest({{path, d.getImageHashByPath(path)}});
        controller.endSendRun();
        QVERIFY2(server.requests > 0, qPrintable(controller.sendRunStopMessageForTest()));

        const QByteArray sent = server.received;
        QString cleaned = account;
        cleaned.replace(QLatin1Char('/'), QLatin1Char('-')).replace(QLatin1Char(' '), QLatin1Char('-'));
        for (const QString &form : {account, cleaned}) {
            const QByteArray raw = form.toUtf8();
            // The photo's own name stays, so a name that is a part of it is looked for after "_"
            const QByteArray marked = "street_" + raw;
            QVERIFY2(!sent.contains(account == QLatin1String("street") ? marked : raw), sent.left(600));
            QVERIFY2(account == QLatin1String("street") || !sent.contains(raw.toPercentEncoding()),
                     sent.left(600));
        }
        QVERIFY2(sent.contains("my_street_"), sent.left(600));
    }

    // Taking a model out takes its classes without boxes, as many as the person was told
    void aModelTakenOutTakesItsClassesWithoutBoxes()
    {
        startClearProject();
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("taken"), QString(), QString());
        QVERIFY(project > 0 && d.openProject(project));
        QVERIFY(d.setModelOfProject(project, m_firstPack, true));
        // A cloud model of the test brings no classes: three are written as a model's own would be
        for (int id = 0; id < 3; ++id) {
            QSqlQuery add(m_app->sql.database());
            QVERIFY(add.exec(QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name, Verified) "
                                            "VALUES (%1, %2, 'c%2', 1)").arg(project).arg(id)));
            QVERIFY(add.exec(QStringLiteral("INSERT INTO ModelClassMap (ProjectID, PackID, ModelClass, ClassID) "
                                            "VALUES (%1, '%3', %2, %2)").arg(project).arg(id).arg(m_firstPack)));
        }
        const auto classes = [&]() {
            QSqlQuery query(m_app->sql.database());
            const bool ok = query.exec(QStringLiteral("SELECT COUNT(*) FROM Classes WHERE Deleted = 0 AND ProjectID = %1")
                                           .arg(project));
            return ok && query.next() ? query.value(0).toInt() : -1;
        };
        const int brought = classes();
        QVERIFY(brought > 0);
        QVERIFY(!addPhoto(QStringLiteral("boxed"), 3).isEmpty()); // one box of the first class
        QCOMPARE(d.classesLeavingWithModel(project, m_firstPack), brought - 1);
        QVERIFY(d.removeModelFromProject(project, m_firstPack));
        QCOMPARE(classes(), 1);
        QVERIFY(!d.isModelOfProject(m_firstPack));
        QVERIFY(!d.removeModelFromProject(project, m_firstPack));
    }

    // New boxes are never filed under a model taken out of the project, nor under an unticked one
    void theModelOfNewBoxesFollowsTheTicks()
    {
        const QString dir = installLocal(QStringLiteral("local-one"));
        QVERIFY(!dir.isEmpty());
        const auto cleanUp = qScopeGuard([&]() { QDir(dir).removeRecursively(); });
        startClearProject();
        DataController &d = m_app->data;
        const QString local = QStringLiteral("local-one");
        const QString cloud = addPack(QStringLiteral("elsewhere"));
        QVERIFY(!cloud.isEmpty());
        const int project = d.createProject(QStringLiteral("filed"), QString(), QString());
        const int other = d.createProject(QStringLiteral("no models"), QString(), QString());
        QVERIFY(project > 0 && other > 0 && d.openProject(project));
        const auto filedUnder = [&](const QString &name) {
            const QString photo = addPhoto(name, 3);
            return photo.isEmpty() ? QStringLiteral("no photo") : d.photoPackId(photo);
        };

        // The only model taken out: the project has no model for a new box
        QVERIFY(d.setModelOfProject(project, local, true));
        QCOMPARE(filedUnder(QStringLiteral("with it")), local);
        QVERIFY(d.removeModelFromProject(project, local));
        QCOMPARE(filedUnder(QStringLiteral("without")), QStringLiteral("project-%1").arg(project));

        // A cloud model unticked while its project is closed
        QVERIFY(d.setModelOfProject(project, local, true));
        QVERIFY(d.setModelOfProject(project, cloud, true));
        QCOMPARE(m_app->packs.activeId(), cloud);
        QVERIFY(d.openProject(other)); // it has no model, so the cloud one stays in use
        QVERIFY(d.setModelTicked(project, cloud, false));
        QVERIFY(d.openProject(project));
        QCOMPARE(m_app->packs.activeId(), local);
        QCOMPARE(filedUnder(QStringLiteral("after")), local);
    }

    // Boxes drawn with no model ticked are filed under a name of the project's own, which has no
    // classes: their photo is sent all the same, and names its boxes as the project does
    void boxesOfNoModelAreSentWithTheNamesTheProjectShows_data()
    {
        QTest::addColumn<QString>("where");
        QTest::newRow("own server") << QStringLiteral("http");
        QTest::newRow("Roboflow") << QStringLiteral("roboflow");
        QTest::newRow("Hugging Face") << QStringLiteral("huggingface");
    }

    void boxesOfNoModelAreSentWithTheNamesTheProjectShows()
    {
        QFETCH(QString, where);
        startClearProject();
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("modelless"), QStringLiteral("rivet"), QString());
        QVERIFY(project > 0 && d.openProject(project));
        const QString key = QStringLiteral("project-%1").arg(project);

        // A class a model brought, which stays once its boxes hold it
        QVERIFY(d.setModelOfProject(project, m_firstPack, true));
        QSqlQuery add(m_app->sql.database());
        QVERIFY(add.exec(QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name, Verified) "
                                        "VALUES (%1, 1, 'bolt', 1)").arg(project)));
        QVERIFY(add.exec(QStringLiteral("INSERT INTO ModelClassMap (ProjectID, PackID, ModelClass, ClassID) "
                                        "VALUES (%1, '%2', 1, 1)").arg(project).arg(m_firstPack)));
        const auto photo = [&](const QString &name, const QString &classId) {
            const QString path = addPhoto(name, -1);
            if (!path.isEmpty()) {
                QVariantList boxes = box(3);
                QVariantMap one = boxes.first().toMap();
                one.insert(QStringLiteral("class"), classId);
                d.insertOrUpdatePrediction(path, {one});
            }
            return path;
        };
        const QString ofModel = photo(QStringLiteral("h0001x"), QStringLiteral("1"));
        QCOMPARE(d.photoPackId(ofModel), m_firstPack);
        QVERIFY(d.removeModelFromProject(project, m_firstPack));
        const QString own = photo(QStringLiteral("h0002x"), QStringLiteral("0"));
        const QString left = photo(QStringLiteral("h0003x"), QStringLiteral("1"));
        QCOMPARE(d.photoPackId(own), key);
        QCOMPARE(d.photoPackId(left), key);
        const auto unsent = [&]() { return m_app->sql.selectUnsentFullImages(QString(), -1, false).size(); };
        // The photo every test starts with has no box and stays out of this
        const qsizetype before = unsent();
        QVERIFY(before >= 3);

        LoopController controller(d, &m_app->sql);
        UploadManager mgr;
        StandIn server;
        FakeHub hub;
        QVERIFY(server.start());
        if (where == QLatin1String("huggingface")) {
            mgr.migrateInstalledPacks({m_firstPack});
            mgr.ensureProjectSettings(key, m_firstPack);
            mgr.setProjectKey(key);
            mgr.setEditingPackId(key);
            mgr.setDestinationId(QStringLiteral("huggingface-dataset"));
            mgr.setHuggingFaceRepo(QStringLiteral("me/photos"));
            mgr.setHuggingFaceToken(QStringLiteral("hf_test"));
            mgr.setPhotoSize(QStringLiteral("original"));
            mgr.setHostAllowed(QStringLiteral("huggingface.co"), true);
            controller.setHuggingFaceEndpoint(hub.endpoint());
            controller.setUploadManager(&mgr);
        } else {
            useStandIn(mgr, controller, server, m_firstPack, key,
                       where == QLatin1String("roboflow") ? Flavour::Roboflow : Flavour::Http);
            // An own server takes boxes only where it has an address for them
            if (where == QLatin1String("http"))
                mgr.setHttpAnnotationUrl(server.url());
        }
        int answered = 0;
        connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                [&](const QVariantMap &, const QString &, bool success) { answered += success; });
        QList<QPair<QString, QString>> photos;
        for (const QString &path : {ofModel, own, left})
            photos.append({path, d.getImageHashByPath(path)});
        QVERIFY(controller.beginSendRun({}));
        controller.driveSendPhotoListForTest(photos);
        QTRY_COMPARE(answered, 3);
        controller.endSendRun();
        QCOMPARE(unsent(), before - 3);

        // What each photo's boxes were sent with
        QHash<QString, QByteArray> said;
        if (where == QLatin1String("huggingface")) {
            QCOMPARE(hub.requestsTo("/commit/main").size(), 1);
            for (const QByteArray &line : hub.requestsTo("/commit/main").first().body.split('\n')) {
                const QJsonObject file = QJsonDocument::fromJson(line).object().value("value").toObject();
                if (!file.value("path").toString().endsWith(QLatin1String("metadata.jsonl")))
                    continue;
                const QByteArray row = QByteArray::fromBase64(file.value("content").toString().toLatin1());
                for (const QString &path : {ofModel, own, left}) {
                    if (file.value("path").toString().contains(d.getImageHashByPath(path)))
                        said[path] += row;
                }
            }
        } else {
            QCOMPARE(server.requests, where == QLatin1String("http") ? 6 : 3);
            for (const QByteArray &request : server.received.split('\n').join('\n').replace("POST ", "\x01").split('\x01')) {
                const bool boxes = request.contains("rivet") || request.contains("bolt");
                const std::pair<QString, QByteArray> names[] = {{ofModel, "h0001x"}, {own, "h0002x"}, {left, "h0003x"}};
                for (const auto &[path, name] : names) {
                    if (boxes && (request.contains(name)
                                  || request.contains(d.getImageHashByPath(path).toUtf8())))
                        said[path] += request;
                }
            }
        }
        const std::pair<QString, bool> wanted[] = {{ofModel, true}, {own, false}, {left, true}};
        for (const auto &[path, isBolt] : wanted) {
            const QByteArray sent = said.value(path);
            QVERIFY2(sent.contains(isBolt ? "bolt" : "rivet") && !sent.contains(isBolt ? "rivet" : "bolt"),
                     qPrintable(path + QLatin1String(": ") + QString::fromUtf8(sent.right(700))));
        }
    }

    // Roboflow takes a photo and then does not take its boxes: the photo must not count as sent,
    // the reason must be kept, and the next send must bring the boxes
    void boxesRefusedAfterTheirPhotoAreSentAgain_data()
    {
        QTest::addColumn<int>("status"); // 0: no answer
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<bool>("done");
        QTest::addColumn<int>("asked"); // times the boxes are posted in one run
        const QByteArray error = R"({"error":{"message":"not now"}})";
        QTest::newRow("404") << 404 << error << false << 1;
        QTest::newRow("409") << 409 << error << false << 1;
        QTest::newRow("409 already annotated")
            << 409 << QByteArray(R"({"error":{"message":"image already annotated"}})") << true << 1;
        QTest::newRow("429") << 429 << error << false << 1;
        QTest::newRow("500") << 500 << error << false << 1;
        QTest::newRow("503") << 503 << error << false << 1;
        QTest::newRow("no answer") << 0 << error << false << 2;
    }

    void boxesRefusedAfterTheirPhotoAreSentAgain()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(bool, done);
        QFETCH(int, asked);
        startClearProject();
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("refused"), QStringLiteral("rivet"), QString());
        QVERIFY(project > 0 && d.openProject(project));
        const QString key = QStringLiteral("project-%1").arg(project);
        const QString path = addPhoto(QStringLiteral("h0004x"), -1);
        QVERIFY(!path.isEmpty());
        QVariantMap one = box(3).first().toMap();
        one.insert(QStringLiteral("class"), QStringLiteral("0"));
        d.insertOrUpdatePrediction(path, {one});
        const QString hash = d.getImageHashByPath(path);

        LoopController controller(d, &m_app->sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        useStandIn(mgr, controller, server, m_firstPack, key, Flavour::Roboflow);
        server.otherStatus = status;
        server.otherBody = body;
        QString said;
        int answers = 0;
        bool accepted = false;
        connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                [&](const QVariantMap &answer, const QString &, bool success) {
            ++answers;
            accepted = success;
            said = answer.value(QStringLiteral("message")).toString();
        });
        const auto send = [&]() {
            const int before = answers;
            QVERIFY(controller.beginSendRun({}));
            controller.driveSendPhotoListForTest({{path, hash}});
            QTRY_COMPARE_WITH_TIMEOUT(answers, before + 1, 15000);
            controller.endSendRun();
        };
        const auto waiting = [&]() {
            for (const auto &image : m_app->sql.selectUnsentFullImages(QString(), -1, false)) {
                if (image.second == hash)
                    return true;
            }
            return false;
        };
        send();
        QCOMPARE(server.requests, 1);
        QCOMPARE(server.otherRequests, asked);
        QCOMPARE(accepted, done);
        QCOMPARE(waiting(), !done);
        if (done)
            return;
        QVERIFY2(!said.isEmpty(), "the reason is told");
        QSqlQuery kept(m_app->sql.database());
        QVERIFY(kept.exec(QStringLiteral("SELECT SendAnnotationComment FROM ProjectSendHistory "
                                         "WHERE FileHash = '%1' AND ProjectID = %2").arg(hash).arg(project)));
        QVERIFY(kept.next());
        QCOMPARE(kept.value(0).toString(), said);

        server.otherStatus = 200;
        server.otherBody = "{}";
        send();
        QVERIFY(accepted);
        QVERIFY(!waiting());
        // The photo goes again with its boxes: there is no way to post the boxes alone
        QCOMPARE(server.requests, 2);
        QCOMPARE(server.otherRequests, asked + 1);
    }

    // What is ticked decides the model in use after a restart too, whatever the settings remember
    void aRestartUsesATickedModel()
    {
        const QString dir = installLocal(QStringLiteral("local-one"));
        QVERIFY(!dir.isEmpty());
        const auto cleanUp = qScopeGuard([&]() { QDir(dir).removeRecursively(); });
        startClearProject();
        const QString local = QStringLiteral("local-one");
        const QString cloud = addPack(QStringLiteral("elsewhere"));
        QVERIFY(!cloud.isEmpty());
        const int project = m_app->data.createProject(QStringLiteral("again"), QString(), QString());
        QVERIFY(project > 0 && m_app->data.openProject(project));
        QVERIFY(m_app->data.setModelOfProject(project, local, true));
        QVERIFY(m_app->data.setModelOfProject(project, cloud, true));
        const QString database = m_app->sql.database().databaseName();
        const auto restart = [&]() {
            m_app.reset();
            m_app = std::make_unique<App>(database);
            return m_app->start(m_dir.path(), m_photo);
        };
        QVERIFY(restart());
        QCOMPARE(m_app->packs.activeId(), cloud);
        QCOMPARE(m_app->data.recognisingModels(), QStringList{cloud});

        QVERIFY(m_app->data.setModelTicked(project, cloud, false));
        QVERIFY(m_app->packs.activate(cloud)); // as a version that did not settle it left it
        QVERIFY(restart());
        QCOMPARE(m_app->packs.activeId(), local);
        QCOMPARE(m_app->data.recognisingModels(), QStringList{local});
    }

    // A photo that waits its turn for a cloud model is not sent once the model is unticked or
    // taken out, or its project deleted
    void aWaitingPhotoIsNotSentToAnUntickedCloudModel_data()
    {
        QTest::addColumn<QString>("how");
        QTest::newRow("unticked") << QStringLiteral("unticked");
        QTest::newRow("taken out of the project") << QStringLiteral("taken out");
        QTest::newRow("its project deleted") << QStringLiteral("deleted");
    }

    void aWaitingPhotoIsNotSentToAnUntickedCloudModel()
    {
        QFETCH(QString, how);
        startClearProject();
        DataController &d = m_app->data;
        const QString cloud = addPack(QStringLiteral("queued"));
        QVERIFY(!cloud.isEmpty());
        const int project = d.createProject(QStringLiteral("queue"), QString(), QString());
        const int other = d.createProject(QStringLiteral("elsewhere"), QString(), QString());
        QVERIFY(project > 0 && other > 0 && d.openProject(project));
        QVERIFY(d.setModelOfProject(project, cloud, true));

        cloudAnswer.tryAcquire(cloudAnswer.available()); // nothing left over from a case before
        cloudPhotosSent = 0;
        cloudHeld = true;
        const auto release = qScopeGuard([]() {
            cloudHeld = false;
            cloudAnswer.release();
        });
        QVERIFY(!addPhoto(QStringLiteral("first"), -1, true).isEmpty());
        QVERIFY(!addPhoto(QStringLiteral("waiting"), -1, true).isEmpty());
        QTRY_COMPARE(cloudPhotosSent.load(), 1);
        QVERIFY(d.openProject(other)); // the model in use stays, only the tick goes
        if (how == QLatin1String("unticked"))
            QVERIFY(d.setModelTicked(project, cloud, false));
        else if (how == QLatin1String("taken out"))
            QVERIFY(d.removeModelFromProject(project, cloud));
        else
            QVERIFY(d.deleteProject(project, 0));
        cloudAnswer.release();
        QTest::qWait(1000);
        QCOMPARE(cloudPhotosSent.load(), 1);
    }

    // A cloud model recognises alone and gives the ticks back when it goes; a person's own ticks win
    void aCloudModelGivesTheTicksBack()
    {
        const QString first = installLocal(QStringLiteral("local-one"));
        const QString second = installLocal(QStringLiteral("local-two"));
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        const auto cleanUp = qScopeGuard([&]() {
            QDir(first).removeRecursively();
            QDir(second).removeRecursively();
        });
        startClearProject();
        DataController &d = m_app->data;
        const QString one = QStringLiteral("local-one");
        const QString two = QStringLiteral("local-two");
        const QString cloud = addPack(QStringLiteral("alone"));
        const QString other = addPack(QStringLiteral("alone-too"));
        QVERIFY(!one.isEmpty() && !two.isEmpty() && !cloud.isEmpty() && !other.isEmpty());
        const int project = d.createProject(QStringLiteral("ticks"), QString(), QString());
        QVERIFY(project > 0 && d.openProject(project));
        for (const QString &id : {one, two})
            QVERIFY(d.setModelOfProject(project, id, true));
        QVERIFY(d.setModelTicked(project, two, false)); // one of the two was off before
        const auto db = [&]() { return m_app->sql.database(); };
        const auto ticked = [&]() { return ProjectStore::tickedModelsOfProject(db(), project); };
        const auto tick = [&](const QString &id, bool on) { return d.setModelOfProject(project, id, on); };
        QCOMPARE(ticked(), QStringList{one});

        QVERIFY(tick(cloud, true));
        // Every reader takes a model switched off by the cloud as not ticked
        QCOMPARE(ticked(), QStringList{cloud});
        QCOMPARE(d.recognisingModels(), QStringList{cloud});
        QVERIFY(ProjectStore::extraModelsOfPack(db(), cloud, project).isEmpty());
        d.restoreProject(); // a start of the app
        QCOMPARE(ticked(), QStringList{cloud});
        QVERIFY(tick(cloud, false));
        QCOMPARE(ticked(), QStringList{one});
        // A photo is filed under the model in use: not one that was unticked
        QCOMPARE(m_app->packs.activeId(), one);

        // One cloud model after another: the locals still come back
        QVERIFY(tick(cloud, true) && tick(other, true));
        QCOMPARE(ticked(), QStringList{other});
        QVERIFY(tick(other, false));
        QCOMPARE(ticked(), QStringList{one});

        QVERIFY(tick(cloud, true));
        QVERIFY(d.removeModelFromProject(project, cloud));
        QCOMPARE(ticked(), QStringList{one});
        QCOMPARE(m_app->packs.activeId(), one);

        QVERIFY(tick(other, true));
        QCOMPARE(m_app->packs.removePack(other), QString());
        QCOMPARE(d.recognisingModels(), QStringList{one});

        // "All models", and a person's own tick in between
        QVERIFY(tick(cloud, true) && d.setAllModelsTicked(project, true));
        QVERIFY(tick(cloud, true) && tick(two, true));
        QCOMPARE(ticked(), QStringList{two});
        QVERIFY(tick(cloud, true) && tick(cloud, false));
        QCOMPARE(ticked(), QStringList{two});

        // Another project never starts with a model held by a cloud one
        QVERIFY(tick(cloud, true));
        const int next = d.createProject(QStringLiteral("after ticks"), QString(), QString());
        QSqlQuery held(db());
        QVERIFY(held.exec(QStringLiteral("SELECT COUNT(*) FROM ProjectModels WHERE ProjectID = %1 AND Ticked = %2")
                              .arg(next).arg(ProjectStore::ModelTick::offByCloud)) && held.next());
        QCOMPARE(held.value(0).toInt(), 0);
    }

    // The model in use may be one the project switched off: then a ticked one looks at the box
    void aDrawnBoxIsSnappedByAModelTheProjectHasTicked()
    {
        const QString first = installLocal(QStringLiteral("local-one"));
        const QString second = installLocal(QStringLiteral("local-two"));
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        const auto cleanUp = qScopeGuard([&]() {
            QDir(first).removeRecursively();
            QDir(second).removeRecursively();
        });

        startClearProject();
        DataController &d = m_app->data;
        const QString path = addPhoto(QStringLiteral("snap"), -1);
        const int project = d.createProject(QStringLiteral("two local"), QStringLiteral("local-one"), {});
        QVERIFY(d.setModelOfProject(project, QStringLiteral("local-one"), true));
        QVERIFY(d.setModelOfProject(project, QStringLiteral("local-two"), true));
        QVERIFY(d.openProject(project));
        QVERIFY(m_app->packs.activate(QStringLiteral("local-one")));
        const auto snappedBy = [&]() {
            modelRuns().clear();
            d.findTightBox(path, 20, 20, 10, 10, 1);
            QThreadPool::globalInstance()->waitForDone();
            return modelRuns();
        };
        QCOMPARE(snappedBy(), QStringList{QStringLiteral("active")});
        QVERIFY(d.setModelTicked(project, QStringLiteral("local-one"), false));
        QCOMPARE(m_app->packs.activeId(), QStringLiteral("local-two"));
        QVERIFY(m_app->packs.activate(QStringLiteral("local-one"))); // chosen again elsewhere
        QCOMPARE(snappedBy(), QStringList{second});
    }

    // The model in use is deleted and another pack, not of the project, is in use: the ticked
    // models of the project go on recognising, and the deleted one comes back ticked
    void theOtherTickedModelsRecogniseAfterTheOneInUseIsDeleted()
    {
        const QString first = installLocal(QStringLiteral("local-one"));
        const QString second = installLocal(QStringLiteral("local-two"));
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        const auto cleanUp = qScopeGuard([&]() {
            QDir(first).removeRecursively();
            QDir(second).removeRecursively();
        });

        startClearProject();
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("two local"), QStringLiteral("local-one"), {});
        QVERIFY(d.setModelOfProject(project, QStringLiteral("local-one"), true));
        QVERIFY(d.setModelOfProject(project, QStringLiteral("local-two"), true));
        QVERIFY(d.openProject(project));
        QVERIFY(m_app->packs.activate(QStringLiteral("local-one")));
        const QString path = addPhoto(QStringLiteral("after-delete"), -1);
        QVERIFY(!path.isEmpty());

        QCOMPARE(m_app->packs.removePack(QStringLiteral("local-one")), QString());
        QVERIFY(!d.isModelOfProject(m_app->packs.activeId()));
        QCOMPARE(d.recognisingModels(), QStringList{QStringLiteral("local-two")});
        QVERIFY(d.projectHasModel());
        modelRuns().clear();
        QVERIFY(d.processImageByPath(path, true));
        QThreadPool::globalInstance()->waitForDone();
        QCOMPARE(modelRuns(), QStringList{second});

        QVERIFY(!installLocal(QStringLiteral("local-one")).isEmpty());
        m_app = std::make_unique<App>(m_app->sql.database().databaseName());
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        QCOMPARE(m_app->data.recognisingModels(),
                 (QStringList{QStringLiteral("local-one"), QStringLiteral("local-two")}));
    }

    void aRemovalCanBeUndoneOnlyInsideTheProjectItWasMadeIn()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("undo-pin.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int first = d.createProject(QStringLiteral("first"), QStringLiteral("diduh"), {});
        const int second = d.createProject(QStringLiteral("second"), QStringLiteral("diduh"), {});
        QVERIFY(d.openProject(first));
        edit(100);
        QVERIFY(d.openProject(second));
        edit(300);
        const QMap<int, QString> before = stored();

        QVERIFY(d.removeFromProject({m_photo}));
        QCOMPARE(stored(), without(before, second));
        QVERIFY(d.openProject(first));
        QVERIFY(!d.undoRemoveFromProject());
        QCOMPARE(stored(), without(before, second));
        QVERIFY(d.openProject(second));
        QVERIFY(!d.undoRemoveFromProject());
        // Inside the project it was made in, undo is covered by aPhotoRemovedFromAProjectTakesItsBoxesThereOnly
    }

    // Undo does not put old boxes beside the ones drawn since the photo was added again
    void undoOfARemovalGivesWayToNewerBoxes()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("readd.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("first"), QStringLiteral("diduh"), {});
        QVERIFY(d.openProject(project));
        edit(100);
        QVERIFY(d.removeFromProject({m_photo}));
        edit(300);
        // The photo is in the project, so nothing failed to come back
        QVERIFY(d.undoRemoveFromProject());
        QSqlQuery rows(m_app->sql.database());
        QVERIFY(rows.exec(QStringLiteral("SELECT COUNT(*) FROM Annotations WHERE ProjectID = %1").arg(project)));
        QVERIFY(rows.next());
        QCOMPARE(rows.value(0).toInt(), 1);
    }

    // A photo added again with nothing drawn on it gets its old boxes back, and one that keeps
    // newer boxes does not hold back the others removed with it
    void undoOfARemovalBringsBackWhatHasNoNewerBoxes()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("readd-mixed.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("first"), QStringLiteral("diduh"), {});
        QVERIFY(d.openProject(project));
        edit(100);
        const QString other = addPhoto(QStringLiteral("other"), 100);
        QVERIFY(!other.isEmpty());
        const auto withBoxes = [this, project] {
            QSqlQuery rows(m_app->sql.database());
            rows.exec(QStringLiteral("SELECT COUNT(*), SUM(AnnotationXML LIKE '%<object>%') FROM Annotations"
                                     " WHERE ProjectID = %1").arg(project));
            rows.next();
            return QList<int>{rows.value(0).toInt(), rows.value(1).toInt()};
        };

        QVERIFY(d.removeFromProject({m_photo}));
        d.insertOrUpdatePrediction(m_photo, {});
        QVERIFY(d.undoRemoveFromProject());
        QCOMPARE(withBoxes(), (QList<int>{2, 2}));

        QVERIFY(d.removeFromProject({m_photo, other}));
        edit(300);
        QVERIFY(d.undoRemoveFromProject());
        QCOMPARE(withBoxes(), (QList<int>{2, 2}));
    }

    // Boxes that arrive in a project after its last send of the photo wait to be sent there,
    // however old they are
    void boxesThatArriveInAProjectWaitToBeSent_data()
    {
        QTest::addColumn<bool>("moved");
        QTest::newRow("copied") << false;
        QTest::newRow("moved from a deleted project") << true;
    }
    void boxesThatArriveInAProjectWaitToBeSent()
    {
        QFETCH(bool, moved);
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("arrive-%1.db").arg(int(moved))));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int from = d.createProject(QStringLiteral("from"), QStringLiteral("diduh"), {});
        const int to = d.createProject(QStringLiteral("to"), QStringLiteral("diduh"), {});
        QVERIFY(d.openProject(from));
        edit(100);
        QVERIFY(d.openProject(to));
        edit(300);
        QSqlQuery sent(m_app->sql.database());
        QVERIFY(sent.exec(QStringLiteral(
            "UPDATE ProjectSendHistory SET SendFileStatus = 0, SendAnnotationStatus = 0,"
            " SendFileDate = strftime('%Y-%m-%dT%H:%M:%S','now','localtime','+1 hour'),"
            " SendAnnotationDate = strftime('%Y-%m-%dT%H:%M:%S','now','localtime','+1 hour')"
            " WHERE ProjectID = %1").arg(to)));
        QVERIFY(d.clearAnnotations({m_photo}));
        const auto waiting = [this] {
            return m_app->sql.selectUnsentFullImages(QString(), -1, false).size();
        };
        QCOMPARE(waiting(), 0);
        if (moved) {
            QString error;
            QVERIFY2(ProjectStore::deleteProject(m_app->sql.database(), from, to, &error), qPrintable(error));
        } else {
            QVERIFY(d.openProject(from));
            QCOMPARE(d.copyPhotoToProject(m_photo, to), QString());
            QVERIFY(d.openProject(to));
        }
        QCOMPARE(waiting(), 1);
    }

    // A file that is gone from the device leaves every project, not only the open one: no
    // project is left with a photo it cannot show, its boxes or its send rows
    void aPhotoWhoseFileIsGoneLeavesEveryProject()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("gone-everywhere.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int a = d.createProject(QStringLiteral("a"), QString(), {});
        const int b = d.createProject(QStringLiteral("b"), QString(), {});
        QVERIFY(a > 0 && b > 0);
        QVERIFY(d.openProject(a));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        edit(100);
        QVERIFY(d.openProject(b));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        edit(300);
        QCOMPARE(stored().size(), 2);
        const auto count = [this](const QString &sql) {
            QSqlQuery query(m_app->sql.database());
            return query.exec(sql) && query.next() ? query.value(0).toInt() : -1;
        };
        QVERIFY(count(QStringLiteral("SELECT COUNT(*) FROM Annotations")) >= 2);

        // Asked before deleting from the device: the boxes of every project, not the open one
        QCOMPARE(d.boxesInProject({m_photo}), 1);
        QCOMPARE(d.boxesInAllProjects({m_photo}), 2);

        // Another copy of the file is still shown: the photo stays
        d.forgetPhotos({m_photo}, {m_photo});
        QCOMPARE(stored().size(), 2);

        d.forgetPhotos({m_photo});
        QCOMPARE(count(QStringLiteral("SELECT COUNT(*) FROM Annotations")), 0);
        QCOMPARE(count(QStringLiteral("SELECT COUNT(*) FROM ProjectPhotos")), 0);
        QCOMPARE(count(QStringLiteral("SELECT COUNT(*) FROM ProjectSendHistory")), 0);
        QVERIFY(d.photosOfProject().isEmpty());
        QVERIFY(d.openProject(a));
        QVERIFY(d.photosOfProject().isEmpty());
        QCOMPARE(stored().size(), 0);
    }

    void aStripSavedBySettingsJoinsTheDatabaseOnce()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("adopt.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("own"), QString(), {});
        QVERIFY(d.openProject(project));
        QVERIFY(d.photosOfProject().isEmpty());
        const QString list = QString::fromUtf8(
            QJsonDocument(QJsonArray{m_photo, QStringLiteral("file:///unknown.jpg")}).toJson());
        QSettings settings;
        // The photo may already belong to a project: then its list adds it to no other
        const bool belonged = m_app->sql.database().exec(QStringLiteral("SELECT 1 FROM ProjectPhotos")).next();
        settings.setValue(QStringLiteral("Session/openedImages_%1").arg(project), list);
        d.adoptSavedStrips();
        QCOMPARE(d.photosOfProject().size(), belonged ? 0 : 1);
        QVERIFY(!settings.contains(QStringLiteral("Session/openedImages_%1").arg(project)));
    }

    // Clearing a photo's boxes can be undone until the photo is edited again; one photo in one
    // project never holds two rows of boxes, whatever the order of clear, draw and undo
    void aPhotoNeverHoldsTwoRowsOfBoxes_data()
    {
        QTest::addColumn<QStringList>("steps");
        QTest::addColumn<int>("shownAtTheEnd");
        QTest::newRow("clear, draw, undo") << QStringList{"clear", "draw", "undo"} << 200;
        QTest::newRow("clear, undo, draw") << QStringList{"clear", "undo", "draw"} << 200;
        QTest::newRow("clear, draw, clear, undo") << QStringList{"clear", "draw", "clear", "undo"} << 200;
        QTest::newRow("clear, undo, clear, undo") << QStringList{"clear", "undo", "clear", "undo"} << 100;
        QTest::newRow("clear, clear, undo") << QStringList{"clear", "clear", "undo"} << -1;
        QTest::newRow("clear, draw, undo, undo") << QStringList{"clear", "draw", "undo", "undo"} << 200;
    }

    void aPhotoNeverHoldsTwoRowsOfBoxes()
    {
        QFETCH(QStringList, steps);
        QFETCH(int, shownAtTheEnd);
        startClearProject();
        edit(100);
        for (const QString &step : std::as_const(steps)) {
            if (step == QLatin1String("clear"))
                m_app->data.clearAnnotations({m_photo});
            else if (step == QLatin1String("draw"))
                edit(200);
            else
                m_app->data.undoClearAnnotations();
            QVERIFY2(rowsOfOpenProject() <= 1, qPrintable(QStringLiteral("two rows after %1").arg(step)));
        }
        QCOMPARE(shown(), shownAtTheEnd);
    }

    void theFirstNewBoxEndsTheUndoOfAClear()
    {
        startClearProject();
        edit(100);
        QVERIFY(m_app->data.clearAnnotations({m_photo}));
        edit(200);
        QVERIFY(!m_app->data.undoClearAnnotations());
        QCOMPARE(shown(), 200);
        QCOMPARE(rowsOfOpenProject(), 1);
        // and asking again changes nothing
        QVERIFY(!m_app->data.undoClearAnnotations());
        QCOMPARE(shown(), 200);
    }

    void severalPhotosClearedOneEditedTheOthersComeBack()
    {
        startClearProject();
        edit(100);
        const QString b = addPhoto(QStringLiteral("clear-b"), 300);
        const QString c = addPhoto(QStringLiteral("clear-c"), 400);
        QVERIFY(!b.isEmpty() && !c.isEmpty());
        QCOMPARE(rowsOfOpenProject(), 3);
        QVERIFY(m_app->data.clearAnnotations({m_photo, b, c}));
        QCOMPARE(rowsOfOpenProject(), 0);
        m_app->data.insertOrUpdatePrediction(b, box(350));
        m_app->data.undoClearAnnotations();
        QCOMPARE(leftOf(b), 350);   // the edited one keeps the new box
        QCOMPARE(shown(), 100);     // the others are back
        QCOMPARE(leftOf(c), 400);
        QCOMPARE(rowsOfOpenProject(), 3);
    }

    void aSecondClearIsTheOneUndoTakesBack()
    {
        startClearProject();
        edit(100);
        QVERIFY(m_app->data.clearAnnotations({m_photo}));
        edit(200);
        QVERIFY(m_app->data.clearAnnotations({m_photo}));
        QVERIFY(m_app->data.undoClearAnnotations());
        QCOMPARE(shown(), 200);
        QCOMPARE(rowsOfOpenProject(), 1);
    }

    void whenOneOfSeveralFailsTheOthersCanBeUndone()
    {
        startClearProject();
        edit(100);
        const QString b = addPhoto(QStringLiteral("clear-fail"), 300);
        QVERIFY(!b.isEmpty());
        QSqlQuery query(m_app->sql.database());
        QVERIFY(query.exec(QStringLiteral("SELECT MAX(FileID) FROM Annotations")) && query.next());
        const int failing = query.value(0).toInt();
        QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER refuse_delete BEFORE DELETE ON Annotations "
                                          "WHEN OLD.FileID = %1 BEGIN SELECT RAISE(ABORT, 'refused'); END").arg(failing)));
        QVERIFY(!m_app->data.clearAnnotations({m_photo, b}));
        QCOMPARE(shown(), -1);
        QCOMPARE(leftOf(b), 300);
        QVERIFY(m_app->data.undoClearAnnotations());
        QCOMPARE(shown(), 100);
        QCOMPARE(leftOf(b), 300);
        QCOMPARE(rowsOfOpenProject(), 2);
    }

    // Slow set: KLAMSY_SLOW_TESTS=1. 1 000 distinct photos in one project. The time to open them
    // one by one is not asserted (it is the hash and thumbnail work and depends on the machine:
    // about 19 ms each on a laptop); what is asserted is that the strip is the 1 000 and is read from
    // the database in a few milliseconds (under 1 ms on a laptop), and that opening again is quicker.
    void aThousandPhotosAreOneStripReadFromTheDatabase()
    {
        if (qEnvironmentVariableIsEmpty("KLAMSY_SLOW_TESTS"))
            QSKIP("slow set: run with KLAMSY_SLOW_TESTS=1 before a release");
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("thousand.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("thousand"), QString(), {});
        QVERIFY(d.openProject(project));
        QVERIFY(QDir().mkpath(m_dir.filePath(QStringLiteral("many"))));
        QStringList paths;
        for (int i = 0; i < 1000; ++i) {
            // Every picture differs in its pixels, so no two share a hash
            QImage image(1600, 1200, QImage::Format_RGB32);
            image.fill(Qt::gray);
            for (int bit = 0; bit < 10; ++bit) {
                for (int y = 0; y < 100; ++y) {
                    for (int x = 0; x < 100; ++x)
                        image.setPixel(bit * 120 + x, y, (i >> bit) & 1 ? 0xFFFFFFFF : 0xFF000000);
                }
            }
            const QString file = m_dir.filePath(QStringLiteral("many/p%1.jpg").arg(i));
            QVERIFY(image.save(file, "JPG", 90));
            paths << QUrl::fromLocalFile(file).toString();
        }
        QElapsedTimer timer;
        timer.start();
        for (const QString &path : std::as_const(paths))
            QVERIFY(d.processImageByPath(path, false));
        const qint64 firstOpen = timer.elapsed();
        timer.restart();
        const QStringList strip = d.photosOfProject();
        QVERIFY2(timer.elapsed() < 50, qPrintable(QStringLiteral("reading the strip took %1 ms").arg(timer.elapsed())));
        QCOMPARE(strip.size(), 1000);
        QCOMPARE(QSet<QString>(strip.cbegin(), strip.cend()), QSet<QString>(paths.cbegin(), paths.cend()));
        // Opened again with the hashes known, it is much quicker than the first time
        timer.restart();
        for (const QString &path : strip)
            QVERIFY(d.processImageByPath(path, false));
        QVERIFY2(timer.elapsed() * 4 < firstOpen, qPrintable(QStringLiteral("first %1 ms, again %2 ms").arg(firstOpen).arg(timer.elapsed())));
        QCOMPARE(d.photosOfProject().size(), 1000);
    }

    void anExportKeepsTheNameOfEveryNumberItEverGave()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("names.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        DataController &d = m_app->data;
        const int project = d.createProject(QStringLiteral("own"), QStringLiteral("cat\ndog"), {});
        QVERIFY(d.openProject(project));
        const QMap<int, QString> before = d.exportNames(m_firstPack);
        QCOMPARE(before, (QMap<int, QString>{{0, QStringLiteral("cat")}, {1, QStringLiteral("dog")}}));

        QString error;
        const auto db = m_app->sql.database();
        QVERIFY2(ProjectStore::deleteClass(db, project, 0, std::nullopt, &error), qPrintable(error));
        QVERIFY(ProjectStore::classNamed(db, project, QStringLiteral("fox"), &error));
        QMap<int, QString> expected = before;
        expected.insert(2, QStringLiteral("fox"));
        QCOMPARE(d.exportNames(m_firstPack), expected);

        // A name a live class took since goes to that class alone
        QVERIFY(ProjectStore::renameClass(db, project, 2, QStringLiteral("cat"), &error));
        expected = {{1, QStringLiteral("dog")}, {2, QStringLiteral("cat")}};
        QCOMPARE(d.exportNames(m_firstPack), expected);
    }

    void boxesAnOlderAppReplacesCanBeRecovered()
    {
        QSettings().clear();
        m_app = std::make_unique<App>(m_dir.filePath(QStringLiteral("older.db")));
        QVERIFY(m_app->packs.activate(m_firstPack));
        QVERIFY(m_app->start(m_dir.path(), m_photo));
        edit(10);
        QVERIFY(m_app->data.createProject(QStringLiteral("own"), QStringLiteral("bolt"), {}) > 0);
        edit(100);
        const QMap<int, QString> before = stored();
        QCOMPARE(before.size(), 2);

        QSqlQuery query(m_app->sql.database());
        QVERIFY(query.exec(QStringLiteral("UPDATE Annotations SET AnnotationXML = '<annotation/>' WHERE FileID = 1")));
        // More edits there than the number of versions kept
        constexpr int manyEdits = 50;
        for (int i = 0; i < manyEdits; ++i)
            QVERIFY(query.exec(QStringLiteral("UPDATE Annotations SET AnnotationXML = '<edit%1/>' WHERE FileID = 1").arg(i)));
        QVERIFY(query.exec(QStringLiteral("DELETE FROM Annotations WHERE FileID = 1")));

        for (auto it = before.cbegin(); it != before.cend(); ++it) {
            query.prepare(QStringLiteral("SELECT COUNT(*) FROM ReplacedBoxes WHERE ProjectID = ? AND AnnotationXML = ?"));
            query.addBindValue(it.key());
            query.addBindValue(it.value());
            QVERIFY(query.exec() && query.next());
            QVERIFY(query.value(0).toInt() > 0);
        }
    }

};

QTEST_GUILESS_MAIN(TestProjectSwitch)
#include "tst_projectswitch.moc"
