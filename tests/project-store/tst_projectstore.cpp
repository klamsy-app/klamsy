#include <QDomDocument>
#include <QtTest>

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "projectstore.h"

namespace {
const QString bundled = QStringLiteral("coco");

QByteArray boxes(const QList<int> &classNumbers)
{
    QByteArray xml = "<annotation>";
    for (const int number : classNumbers)
        xml += "<object><name>" + QByteArray::number(number) + "</name></object>";
    return xml + "</annotation>";
}

ProjectStore::Packs packs()
{
    return {bundled,
            QStringLiteral("Klamsy"),
            [](const QString &id) { return id == bundled ? QStringLiteral("Everyday objects") : QString(); },
            [](const QString &id) {
                if (id == bundled)
                    return QMap<int, QString>{{0, QStringLiteral("person")}, {17, QStringLiteral("cat")}};
                if (id == QLatin1String("ore"))
                    return QMap<int, QString>{{0, QStringLiteral("руда")}};
                return QMap<int, QString>();
            }};
}
} // namespace

class ProjectStoreTest : public QObject
{
    Q_OBJECT

private:
    // Every box and class with the project it is in
    QStringList boxesAndClasses()
    {
        QStringList rows;
        QSqlQuery query(db);
        const bool read = query.exec(QStringLiteral(
            "SELECT 'box', ProjectID, FileID, AnnotationXML FROM Annotations UNION ALL "
            "SELECT 'class', ProjectID, ClassID, Name FROM Classes ORDER BY 1, 2, 3, 4"));
        while (read && query.next()) {
            rows.append(query.value(0).toString() + query.value(1).toString() + QLatin1Char(' ')
                        + query.value(2).toString() + QLatin1Char(' ') + query.value(3).toString());
        }
        return rows;
    }

private slots:
    void init()
    {
        dir.reset(new QTemporaryDir);
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("test"));
        db.setDatabaseName(dir->filePath(QStringLiteral("app.db")));
        QVERIFY(db.open());
        exec("CREATE TABLE Annotations (AnnotationID INTEGER PRIMARY KEY AUTOINCREMENT, UserID INTEGER, "
             "FileID INTEGER, AnnotationName TEXT, AnnotationXML TEXT, PackID TEXT, UpdateDate DATETIME)");
        exec("PRAGMA journal_mode = DELETE");
    }

    void cleanup()
    {
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(QStringLiteral("test"));
    }

    void emptyDatabaseGetsTheTablesAndNoProject()
    {
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Projects").toInt(), 0);
        QCOMPARE(value("PRAGMA user_version").toInt(), ProjectStore::schemaVersion);
    }

    void eachPackGetsAProjectWithItsClassNumbers()
    {
        add(1, {17}, QVariant());
        add(2, {0}, QStringLiteral("ore"));
        add(3, {0, 17}, bundled);
        QVERIFY2(migrate(), qPrintable(error));

        QCOMPARE(rows("SELECT Name, OriginPackID, NextClassID FROM Projects ORDER BY ProjectID"),
                 QStringList({"Everyday objects|coco|18", "ore|ore|1"}));
        QCOMPARE(rows("SELECT ProjectID, ClassID, Name FROM Classes ORDER BY ProjectID, ClassID"),
                 QStringList({"1|0|person", "1|17|cat", "2|0|руда"}));
        QCOMPARE(rows("SELECT AnnotationID, ProjectID FROM Annotations ORDER BY AnnotationID"),
                 QStringList({"1|1", "2|2", "3|1"}));
        QCOMPARE(rows("SELECT ProjectID, FileID FROM ProjectPhotos ORDER BY ProjectID, FileID"),
                 QStringList({"1|1", "1|3", "2|2"}));
        QCOMPARE(rows("SELECT ProjectID, PackID, Enabled FROM ProjectModels ORDER BY ProjectID"),
                 QStringList({"1|coco|1", "2|ore|1"}));
    }

    void annotationXmlIsNotRewritten()
    {
        add(1, {17}, QStringLiteral("gone"));
        const QStringList before = rows("SELECT AnnotationXML, PackID FROM Annotations");
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(rows("SELECT AnnotationXML, PackID FROM Annotations"), before);
    }

    void numbersWithoutANameAreKept()
    {
        add(1, {5, 7}, QStringLiteral("gone"));
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(rows("SELECT ClassID, Name FROM Classes ORDER BY ClassID"), QStringList({"5|#5", "7|#7"}));
        QCOMPARE(value("SELECT Name FROM Projects").toString(), QStringLiteral("gone"));
        QCOMPARE(value("SELECT NextClassID FROM Projects").toInt(), 8);
    }

    void onlyClassesThePackNamesAreVerified()
    {
        add(1, {17, 40}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(rows("SELECT ClassID, Verified FROM Classes ORDER BY ClassID"),
                 QStringList({"0|1", "17|1", "40|0"}));
    }

    void aNewProjectTakesTheTypedClasses()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const int before = ProjectStore::projects(db).size();
        const auto made = ProjectStore::createProject(db, "Склад", std::nullopt, &error,
                                                      {"  Палета ", "", "каска", "палета"});
        QVERIFY2(made, qPrintable(error));
        const auto classes = ProjectStore::classes(db, *made);
        QCOMPARE(classes.size(), 2);
        QCOMPARE(classes.at(0).name, QStringLiteral("Палета"));
        QCOMPARE(classes.at(1).name, QStringLiteral("каска"));
        QVERIFY(!classes.at(0).verified);
        QCOMPARE(ProjectStore::classNamed(db, *made, "жилет", &error), std::optional<int>(classes.at(1).id + 1));

        const auto all = ProjectStore::projects(db);
        QCOMPARE(all.size(), before + 1);
        QCOMPARE(all.last().name, QStringLiteral("Склад"));
        QVERIFY(all.last().originPackId.isNull());
        QVERIFY(ProjectStore::modelClassesOfPack(db, QString()).isEmpty());
    }

    void photoWithoutBoxesAndUnreadableXmlStillBelongToAProject()
    {
        add(1, {}, QVariant());
        exec("INSERT INTO Annotations (FileID, AnnotationXML) VALUES (2, 'not xml')");
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Annotations WHERE ProjectID IS NULL").toInt(), 0);
    }

    void withoutABuiltInPackUnmarkedBoxesGetTheirOwnProject()
    {
        add(1, {17}, QVariant());
        add(2, {4}, QVariant());
        ProjectStore::Packs without = packs();
        without.bundledId.clear();
        QVERIFY2(ProjectStore::migrate(db, without, dir->filePath("backup"), &error), qPrintable(error));
        QCOMPARE(rows("SELECT Name, OriginPackID FROM Projects"), QStringList({"Klamsy|"}));
        QCOMPARE(value("SELECT COUNT(*) FROM ProjectModels").toInt(), 0);
        QCOMPARE(value("SELECT COUNT(*) FROM Annotations WHERE ProjectID = 1").toInt(), 2);

        // The build gains the built-in pack: the same project is its project
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(rows("SELECT ProjectID, Name, OriginPackID FROM Projects"),
                 QStringList({"1|Everyday objects|coco"}));
        QCOMPARE(rows("SELECT ClassID, Name FROM Classes ORDER BY ClassID"),
                 QStringList({"0|person", "4|#4", "17|cat"}));
        QCOMPARE(value("SELECT PackID FROM ProjectModels").toString(), bundled);
    }

    void namesThePackGainsLaterReachTheProject()
    {
        add(1, {5, 7}, QStringLiteral("later"));
        QVERIFY2(migrate(), qPrintable(error));
        exec("UPDATE Classes SET Name = 'mine' WHERE ClassID = 7");
        ProjectStore::Packs grown = packs();
        grown.classNames = [](const QString &) {
            return QMap<int, QString>{{5, QStringLiteral("stone")}, {7, QStringLiteral("sand")},
                                      {12, QStringLiteral("clay")}, {13, QString()}};
        };
        QVERIFY2(ProjectStore::migrate(db, grown, dir->filePath("backup"), &error), qPrintable(error));
        // A name a person gave is kept, and an empty one adds nothing
        QCOMPARE(rows("SELECT ClassID, Name, Verified FROM Classes ORDER BY ClassID"),
                 QStringList({"5|stone|1", "7|mine|0", "12|clay|1"}));
        QCOMPARE(value("SELECT NextClassID FROM Projects").toInt(), 13);
    }

    void annotationWithoutAFileAddsNoPhoto()
    {
        add(-1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM ProjectPhotos").toInt(), 0);
        QCOMPARE(value("SELECT ProjectID FROM Annotations").toInt(), 1);
    }

    void repeatedFailuresKeepOneBackup()
    {
        add(1, {17}, QVariant());
        exec("CREATE TRIGGER stop BEFORE UPDATE ON Annotations BEGIN SELECT RAISE(ABORT, 'stopped'); END");
        QVERIFY(!migrate());
        QVERIFY(!migrate());
        QCOMPARE(backups().size(), 1);
    }

    void secondStartChangesNothing()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        const QStringList before = dump();
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(dump(), before);
        QCOMPARE(backups().size(), 1);
    }

    void rowsAnOlderAppAddedAreTakenIn()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        exec("UPDATE Classes SET Name = 'кіт' WHERE ClassID = 17");
        add(2, {17, 40}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Projects").toInt(), 1);
        QCOMPARE(rows("SELECT ClassID, Name FROM Classes ORDER BY ClassID"),
                 QStringList({"0|person", "17|кіт", "40|#40"}));
        QCOMPARE(value("SELECT NextClassID FROM Projects").toInt(), 41);
    }

    void backupHoldsTheDatabaseAsItWas()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(backups().size(), 1);
        {
            QSqlDatabase copy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("copy"));
            copy.setDatabaseName(QDir(dir->filePath("backup")).filePath(backups().first()));
            QVERIFY(copy.open());
            QVERIFY(!copy.tables().contains(QStringLiteral("Projects")));
            QSqlQuery query(QStringLiteral("SELECT COUNT(*) FROM Annotations"), copy);
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 1);
        }
        QSqlDatabase::removeDatabase(QStringLiteral("copy"));
    }

    void failureHalfwayLeavesTheDatabaseAsItWas()
    {
        add(1, {17}, QVariant());
        add(2, {0}, QStringLiteral("ore"));
        exec("CREATE TRIGGER stop BEFORE UPDATE ON Annotations WHEN OLD.AnnotationID = 2 "
             "BEGIN SELECT RAISE(ABORT, 'stopped'); END");
        const QStringList tables = db.tables();
        QVERIFY(!migrate());
        QVERIFY2(error.contains(QLatin1String("stopped")), qPrintable(error));
        QCOMPARE(db.tables(), tables);
        QCOMPARE(value("PRAGMA user_version").toInt(), 0);
        QVERIFY(!rows("SELECT name FROM pragma_table_info('Annotations')").contains("ProjectID"));
        // The app must not go on to work with this database
        QVERIFY(!ProjectStore::isCurrent(db));

        exec("DROP TRIGGER stop");
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Projects").toInt(), 2);
        QVERIFY(ProjectStore::isCurrent(db));
    }

    void sendHistoryIsKeptPerProject()
    {
        exec("CREATE TABLE SendHistory (SendID INTEGER PRIMARY KEY AUTOINCREMENT, FileID INTEGER NOT NULL, "
             "FileHash TEXT NOT NULL UNIQUE, SendFileName TEXT, SendFileDate DATETIME, SendFileStatus INTEGER, "
             "SendFileComment TEXT, SendAnnotationDate DATETIME, SendAnnotationStatus INTEGER, "
             "SendAnnotationComment TEXT)");
        add(1, {17}, QVariant());
        exec("INSERT INTO SendHistory (FileID, FileHash, SendFileName, SendFileStatus) VALUES "
             "(1, 'boxed', 'a.jpg', 1), (2, 'bare', 'b.jpg', 2)");
        QVERIFY2(migrate(), qPrintable(error));
        const QString kept = "SELECT FileHash, SendFileName, SendFileStatus, ProjectID FROM ProjectSendHistory "
                             "ORDER BY FileHash, ProjectID";
        QCOMPARE(rows(kept), QStringList({"bare|b.jpg|2|0", "boxed|a.jpg|1|1"}));
        // What an older app does with its table still works
        exec("INSERT INTO SendHistory (FileID, FileHash, SendFileName) VALUES (1, 'boxed', 'a.jpg') "
             "ON CONFLICT(FileHash) DO NOTHING");
        exec("INSERT INTO SendHistory (FileID, FileHash, SendFileName) VALUES (3, 'since', 'c.jpg') "
             "ON CONFLICT(FileHash) DO NOTHING");
        // The same photo can have a history in another project; a photo new to the table is taken over
        exec("INSERT INTO ProjectSendHistory (FileID, FileHash, ProjectID) VALUES (1, 'boxed', 2)");
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM ProjectSendHistory").toInt(), 4);
        QCOMPARE(value("SELECT COUNT(*) FROM SendHistory").toInt(), 3);
    }

    void anOpenProjectTakesThePlaceOfThePacksOwn()
    {
        add(1, {17}, bundled);
        QVERIFY2(migrate(), qPrintable(error));
        const auto own = ProjectStore::createProject(db, QStringLiteral("Mine"), std::nullopt, &error,
                                                     {QStringLiteral("bolt")});
        QVERIFY2(own, qPrintable(error));
        QCOMPARE(ProjectStore::modelsOfProject(db, *own), QStringList());
        QVERIFY2(ProjectStore::setExtraModel(db, *own, QStringLiteral("ore"), true, &error), qPrintable(error));
        QCOMPARE(ProjectStore::modelsOfProject(db, *own), QStringList{QStringLiteral("ore")});

        ProjectStore::Packs open = packs();
        open.chosen = *own;
        // A pack the project does not use brings nothing into it
        QCOMPARE(ProjectStore::openProjectOfPack(db, open, bundled, &error), own);
        QCOMPARE(ProjectStore::classesOfPack(db, bundled, own).size(), 1);
        // One of its models brings its classes
        const QString ore = QStringLiteral("ore");
        QCOMPARE(ProjectStore::openProjectOfPack(db, open, ore, &error), own);
        QCOMPARE(ProjectStore::classesOfPack(db, ore, own).size(), 2);
        QCOMPARE(ProjectStore::extraModelsOfPack(db, ore, own), QStringList());
        QCOMPARE(ProjectStore::extraModelsOfPack(db, bundled, own), QStringList{ore});

        // The model's class takes a number that is free in this project
        const QMap<int, QString> names = open.classNames(ore);
        const auto classId = ProjectStore::classOfModel(db, *own, ore, 0, names, names, &error);
        QVERIFY2(classId, qPrintable(error));
        QCOMPARE(*classId, 1);
        QCOMPARE(ProjectStore::projectClassOfModel(db, ore, 0, own), classId);
        // The bundled model's person is class 0 there, which here is another thing
        QVERIFY(!ProjectStore::projectClassOfModel(db, bundled, 0, own));
        QCOMPARE(ProjectStore::modelClassesOfPack(db, ore, own).value(1, -2), 0);

        // Without it the pack works as before
        QCOMPARE(ProjectStore::modelClassesOfPack(db, bundled), (QHash<int, int>()));
        QCOMPARE(ProjectStore::classesOfPack(db, ore).size(), 0);
    }

    void nothingChangesWithoutABackup()
    {
        add(1, {17}, QVariant());
        QFile blocker(dir->filePath(QStringLiteral("backup")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        QVERIFY(!migrate());
        QVERIFY(!db.tables().contains(QStringLiteral("Projects")));
    }

    // The databases of earlier builds: before projects, and of a build that had them
    void olderDatabasesReachTheCurrentSchema_data()
    {
        QTest::addColumn<int>("version");
        QTest::newRow("0") << 0;
        QTest::newRow("1") << 1;
        QTest::newRow("2") << 2;
        QTest::newRow("3") << 3;
    }

    void olderDatabasesReachTheCurrentSchema()
    {
        QFETCH(int, version);
        add(1, {17}, QVariant());
        if (version == 2) {
            QVERIFY2(migrate(), qPrintable(error));
            exec("ALTER TABLE Projects DROP COLUMN Description");
        }
        exec(QStringLiteral("PRAGMA user_version = %1").arg(version));
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("PRAGMA user_version").toInt(), ProjectStore::schemaVersion);
        QCOMPARE(value("SELECT Description FROM Projects").toString(), QString());
        QCOMPARE(value("SELECT COUNT(*) FROM Annotations WHERE ProjectID IS NOT NULL").toInt(), 1);
        QVERIFY(backups().contains(QStringLiteral("before_schema_%1.db").arg(ProjectStore::schemaVersion)));
    }

    void aDeletedProjectsBoxesMoveUnderTheSameNames()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        const auto gone = ProjectStore::createProject(db, "gone", std::nullopt, &error, {"nut", "bolt"});
        const auto kept = ProjectStore::createProject(db, "kept", std::nullopt, &error, {"bolt"});
        QVERIFY2(gone && kept, qPrintable(error));
        QVERIFY(ProjectStore::updateProject(db, *kept, "kept", " parts ", &error));
        QCOMPARE(ProjectStore::projects(db).last().description, QStringLiteral("parts"));
        // The same photo has a box in both
        const QString xml = QStringLiteral("<annotation><object><name>%1</name></object></annotation>");
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, '%2')")
                 .arg(*gone).arg(xml.arg(1))); // bolt, number 1 there and 0 in kept
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, '%2')")
                 .arg(*kept).arg(xml.arg(0)));
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (8, %1, '%2')")
                 .arg(*gone).arg(xml.arg(0))); // nut, which kept lacks

        QHash<int, int> classesThere;
        QVERIFY2(ProjectStore::deleteProject(db, *gone, *kept, &error, &classesThere), qPrintable(error));
        // nut was 0 and became a new class, bolt was 1 and is 0 there
        QCOMPARE(classesThere, (QHash<int, int>{{0, 1}, {1, 0}}));
        QCOMPARE(value(QStringLiteral("SELECT COUNT(*) FROM Projects WHERE ProjectID = %1").arg(*gone)).toInt(), 0);
        const QString joined = value(QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE FileID = 7")).toString();
        QCOMPARE(joined.count(QStringLiteral("<name>0</name>")), 2);
        const auto classes = ProjectStore::classes(db, *kept);
        QCOMPARE(classes.size(), 2);
        QCOMPARE(classes.last().name, QStringLiteral("nut"));
        QVERIFY(value(QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE FileID = 8")).toString()
                    .contains(QStringLiteral("<name>%1</name>").arg(classes.last().id)));

        QVERIFY2(ProjectStore::deleteProject(db, *kept, std::nullopt, &error), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Annotations WHERE FileID IN (7, 8)").toInt(), 0);
    }

    // What a person had while each model worked in a project of its own
    void theBundledModelsProjectBecomesTheFirstProject()
    {
        add(1, {17, 17, 0}, bundled);
        add(2, {0}, QStringLiteral("ore"));
        QVERIFY2(migrate(), qPrintable(error));
        const auto own = ProjectStore::createProject(db, "My Project", std::nullopt, &error, {"nut"});
        QVERIFY2(own, qPrintable(error));
        exec("PRAGMA user_version = 3");
        const QStringList before = boxesAndClasses();
        ProjectStore::Packs named = packs();
        named.firstProjectName = QStringLiteral("My project");

        // Interrupted on the way: nothing is changed, and the next start does it
        exec("CREATE TRIGGER interrupted BEFORE UPDATE OF Name ON Projects BEGIN SELECT RAISE(ABORT, 'stop'); END");
        QVERIFY(!ProjectStore::migrate(db, named, dir->path(), &error));
        QCOMPARE(value("PRAGMA user_version").toInt(), 3);
        QCOMPARE(boxesAndClasses(), before);
        exec("DROP TRIGGER interrupted");

        QVERIFY2(ProjectStore::migrate(db, named, dir->path(), &error), qPrintable(error));
        QCOMPARE(boxesAndClasses(), before);
        // Another project has the name already
        QCOMPARE(value(QStringLiteral("SELECT Name FROM Projects WHERE OriginPackID = '%1'").arg(bundled)).toString(),
                 QStringLiteral("My project 2"));
        QCOMPARE(value("SELECT COUNT(*) FROM Projects").toInt(), 3);

        // A name the person gives it stays
        exec(QStringLiteral("UPDATE Projects SET Name = 'Shelf' WHERE OriginPackID = '%1'").arg(bundled));
        QVERIFY2(ProjectStore::migrate(db, named, dir->path(), &error), qPrintable(error));
        QCOMPARE(value(QStringLiteral("SELECT Name FROM Projects WHERE OriginPackID = '%1'").arg(bundled)).toString(),
                 QStringLiteral("Shelf"));
        QCOMPARE(boxesAndClasses(), before);
    }

    void aNewInstallHasOneProjectWithTheBundledModel()
    {
        ProjectStore::Packs named = packs();
        named.firstProjectName = QStringLiteral("My project");
        QVERIFY2(ProjectStore::migrate(db, named, dir->path(), &error), qPrintable(error));
        QVERIFY2(ProjectStore::migrate(db, named, dir->path(), &error), qPrintable(error));
        const auto made = ProjectStore::projects(db);
        QCOMPARE(made.size(), 1);
        QCOMPARE(made.first().name, QStringLiteral("My project"));
        QCOMPARE(ProjectStore::modelsOfProject(db, made.first().id), QStringList{bundled});
    }

    void boxesTheTargetHasAreNotDoubled()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto from = ProjectStore::createProject(db, "from", std::nullopt, &error, {"nut"});
        const auto to = ProjectStore::createProject(db, "to", std::nullopt, &error, {"nut"});
        QVERIFY2(from && to, qPrintable(error));
        const QString box = QStringLiteral("<object><name>0</name><bndbox><xmin>%1</xmin></bndbox></object>");
        const QString annotation = QStringLiteral("<annotation>%1</annotation>").arg(box.arg(5));
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, '%2')")
                 .arg(*from).arg(annotation));
        QVERIFY2(ProjectStore::copyPhoto(db, 7, *from, *to, &error), qPrintable(error));
        // One more box, drawn after the copy
        exec(QStringLiteral("UPDATE Annotations SET AnnotationXML = '<annotation>%2%3</annotation>' "
                            "WHERE ProjectID = %1").arg(*from).arg(box.arg(5), box.arg(9)));

        QVERIFY2(ProjectStore::deleteProject(db, *from, *to, &error), qPrintable(error));
        const QString xml = value(QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE FileID = 7")).toString();
        QCOMPARE(xml.count(QStringLiteral("<object>")), 2);
    }

    // A trigger stands in for whatever makes a statement fail once the tables are there
    void aMigrationThatFailsInTheMiddleChangesNothing()
    {
        add(1, {17}, QVariant());
        add(2, {0}, QStringLiteral("ore"));
        const QString everything = QStringLiteral("SELECT type, name FROM sqlite_master ORDER BY 1, 2");
        const QString boxesStored = QStringLiteral("SELECT * FROM Annotations ORDER BY AnnotationID");
        exec("CREATE TRIGGER failing BEFORE UPDATE ON Annotations WHEN OLD.FileID = 2 "
             "BEGIN SELECT RAISE(ABORT, 'broken in the middle'); END");
        const QStringList tables = rows(everything);
        const QStringList stored = rows(boxesStored);

        QVERIFY(!migrate());
        QVERIFY2(error.contains(QStringLiteral("broken in the middle")), qPrintable(error));
        QVERIFY(!ProjectStore::isCurrent(db));
        QCOMPARE(value("PRAGMA user_version").toInt(), 0);
        QCOMPARE(rows(everything), tables);
        QCOMPARE(rows(boxesStored), stored);
        QVERIFY(backups().contains(QStringLiteral("before_schema_%1.db").arg(ProjectStore::schemaVersion)));

        exec("DROP TRIGGER failing");
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Projects").toInt(), 2);
    }

    void aDiskIsSaidToBeFullOnlyWhenItIs()
    {
        const qint64 gigabyte = qint64(1) << 30;
        QVERIFY(ProjectStore::isOutOfSpace(QStringLiteral("database or disk is full"), gigabyte, 1000));
        QVERIFY(ProjectStore::isOutOfSpace(QStringLiteral("cannot rename"), 1000, 1000));
        QVERIFY(!ProjectStore::isOutOfSpace(QStringLiteral("no such column"), gigabyte, 1000));
        QVERIFY(!ProjectStore::isOutOfSpace(QStringLiteral("no such column"), -1, 1000));
    }

    // Without these a large library takes tens of seconds at every start
    void aPhotosRowsAreFoundByIndex()
    {
        QVERIFY2(migrate(), qPrintable(error));
        for (const char *table : {"ProjectPhotos", "Annotations"}) {
            QSqlQuery plan(db);
            QVERIFY(plan.exec(QStringLiteral("EXPLAIN QUERY PLAN SELECT * FROM %1 WHERE FileID = 7")
                                  .arg(QLatin1String(table))));
            QVERIFY(plan.next());
            QVERIFY2(plan.value(3).toString().contains(QStringLiteral("OfFile")), table);
        }
    }

    void aPhotoInAProjectHasASendRowThere()
    {
        exec("CREATE TABLE SendHistory (SendID INTEGER PRIMARY KEY AUTOINCREMENT, FileID INTEGER NOT NULL, "
             "FileHash TEXT NOT NULL UNIQUE, SendFileName TEXT, SendFileDate DATETIME, SendFileStatus INTEGER, "
             "SendFileComment TEXT, SendAnnotationDate DATETIME, SendAnnotationStatus INTEGER, "
             "SendAnnotationComment TEXT)");
        exec("INSERT INTO SendHistory (FileID, FileHash, SendFileName, SendFileStatus) VALUES "
             "(7, 'seven', 'a.jpg', 1), (8, 'eight', 'b.jpg', 1)");
        QVERIFY2(migrate(), qPrintable(error));
        const auto first = ProjectStore::createProject(db, "first", std::nullopt, &error, {"nut"});
        const auto second = ProjectStore::createProject(db, "second", std::nullopt, &error);
        QVERIFY2(first && second, qPrintable(error));
        const QString of = QStringLiteral("SELECT COUNT(*) FROM ProjectSendHistory WHERE FileHash = '%1' "
                                          "AND ProjectID = %2 AND SendFileStatus IS NULL");

        // What an earlier build left: the photo is in a project, its history is under none
        exec(QStringLiteral("INSERT INTO ProjectPhotos (ProjectID, FileID) VALUES (%1, 7)").arg(*first));
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value(of.arg("seven").arg(*first)).toInt(), 1);
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM ProjectSendHistory WHERE FileHash = 'seven'").toInt(), 2);

        QVERIFY2(ProjectStore::copyPhoto(db, 7, *first, *second, &error), qPrintable(error));
        QCOMPARE(value(of.arg("seven").arg(*second)).toInt(), 1);

        // Boxes moved with a deleted project are offered where they went
        exec(QStringLiteral("INSERT INTO ProjectPhotos (ProjectID, FileID) VALUES (%1, 8)").arg(*first));
        QVERIFY2(ProjectStore::deleteProject(db, *first, *second, &error), qPrintable(error));
        QCOMPARE(value(of.arg("eight").arg(*second)).toInt(), 1);
    }

    void aFailedCopyLeavesNoClasses()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto from = ProjectStore::createProject(db, "from", std::nullopt, &error, {"nut"});
        const auto to = ProjectStore::createProject(db, "to", std::nullopt, &error);
        QVERIFY2(from && to, qPrintable(error));
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, "
                            "'<annotation><object><name>0</name></object></annotation>')").arg(*from));
        exec(QStringLiteral("CREATE TRIGGER stop BEFORE INSERT ON Annotations WHEN NEW.ProjectID = %1 "
                            "BEGIN SELECT RAISE(ABORT, 'stopped'); END").arg(*to));

        QVERIFY(!ProjectStore::copyPhoto(db, 7, *from, *to, &error));
        QVERIFY(ProjectStore::classes(db, *to).isEmpty());
        QVERIFY(!ProjectStore::deleteProject(db, *from, *to, &error) || ProjectStore::classes(db, *to).size() == 1);
    }

    void aBoxBothProjectsHaveStaysOnceAsChangedLater_data()
    {
        QTest::addColumn<QString>("theirs");
        QTest::addColumn<QString>("mine");
        QTest::addColumn<bool>("mineLater");
        QTest::addColumn<QStringList>("kept"); // left edges
        QTest::addColumn<int>("joined");
        QTest::addColumn<bool>("sameDate");

        // Boxes as "class left"; each is 200 wide and 100 tall
        QTest::newRow("moved a little") << "gift 355" << "gift 325" << true << QStringList{"325"} << 1 << false;
        QTest::newRow("older move") << "gift 355" << "gift 325" << false << QStringList{"355"} << 1 << false;
        QTest::newRow("neighbours") << "gift 100" << "gift 160" << true << QStringList{"100", "160"} << 0 << false;
        QTest::newRow("another class") << "cup 100" << "gift 100" << true << QStringList{"100", "100"} << 0 << false;
        QTest::newRow("three against two") << "gift 100,gift 110,gift 500" << "gift 108,gift 502" << true
                                           << QStringList{"100", "108", "502"} << 2 << false;
        QTest::newRow("equal dates") << "gift 355" << "gift 325" << false << QStringList{"355"} << 1 << true;
    }

    void aBoxBothProjectsHaveStaysOnceAsChangedLater()
    {
        QFETCH(QString, theirs);
        QFETCH(QString, mine);
        QFETCH(bool, mineLater);
        QFETCH(QStringList, kept);
        QFETCH(int, joined);
        QFETCH(bool, sameDate);
        QString error;
        QVERIFY2(migrate(), qPrintable(error));
        const auto from = ProjectStore::createProject(db, QStringLiteral("from"), std::nullopt, &error);
        const auto to = ProjectStore::createProject(db, QStringLiteral("to"), std::nullopt, &error);
        QVERIFY(from && to);
        const auto xml = [](const QString &boxes) {
            QString out;
            for (const QString &box : boxes.split(QLatin1Char(','))) {
                const QStringList parts = box.split(QLatin1Char(' '));
                const int left = parts.at(1).toInt();
                out += QStringLiteral("<object><name>%1</name><bndbox><xmin>%2</xmin><ymin>0</ymin>"
                                      "<xmax>%3</xmax><ymax>100</ymax></bndbox></object>")
                           .arg(parts.at(0)).arg(left).arg(left + 200);
            }
            return QStringLiteral("<annotation>%1</annotation>").arg(out);
        };
        const auto add = [this](int project, const QString &annotation, const QString &date) {
            exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML, UpdateDate) "
                                "VALUES (7, %1, '%2', '%3')").arg(project).arg(annotation, date));
        };
        const QString early = QStringLiteral("2026-12-01T10:00:00");
        const QString late = QStringLiteral("2026-12-02T10:00:00");
        // "mine" is the project deleted, "theirs" the one that stays
        add(*to, xml(theirs), mineLater || sameDate ? early : late);
        add(*from, xml(mine), sameDate ? early : mineLater ? late : early);

        int count = 0;
        QVERIFY2(ProjectStore::deleteProject(db, *from, *to, &error, nullptr, &count), qPrintable(error));
        QCOMPARE(count, joined);
        QDomDocument result;
        QVERIFY(result.setContent(value(QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE FileID = 7"))
                                      .toByteArray()));
        QStringList lefts;
        const QDomNodeList sides = result.elementsByTagName(QStringLiteral("xmin"));
        for (int i = 0; i < sides.size(); ++i)
            lefts.append(sides.at(i).toElement().text());
        lefts.sort();
        QCOMPARE(lefts, kept);
        // What was left out can still be found
        if (joined > 0)
            QVERIFY(value(QStringLiteral("SELECT COUNT(*) FROM ReplacedBoxes WHERE ProjectID = %1").arg(*to))
                        .toInt() > 0);
    }

    void aDeletedProjectLeavesNoCopiesOfItsBoxes()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto gone = ProjectStore::createProject(db, "gone", std::nullopt, &error, {"nut"});
        QVERIFY2(gone, qPrintable(error));
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, "
                            "'<annotation/>')").arg(*gone));
        exec("UPDATE Annotations SET AnnotationXML = '<annotation></annotation>' WHERE FileID = 7");
        const QString copies = QStringLiteral("SELECT COUNT(*) FROM ReplacedBoxes WHERE ProjectID = %1").arg(*gone);
        QVERIFY(value(copies).toInt() > 0);

        QVERIFY2(ProjectStore::deleteProject(db, *gone, std::nullopt, &error), qPrintable(error));
        QCOMPARE(value(copies).toInt(), 0);
    }

    void aCopiedPhotosBoxesAreSeparate()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto from = ProjectStore::createProject(db, "from", std::nullopt, &error, {"nut", "bolt"});
        const auto to = ProjectStore::createProject(db, "to", std::nullopt, &error, {"bolt"});
        QVERIFY2(from && to, qPrintable(error));
        const QString box = QStringLiteral("<annotation><object><name>1</name><bndbox><xmin>5</xmin>"
                                           "</bndbox></object></annotation>");
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, '%2')")
                 .arg(*from).arg(box));

        QVERIFY2(ProjectStore::copyPhoto(db, 7, *from, *to, &error), qPrintable(error));
        const QString of = QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE FileID = 7 AND ProjectID = %1");
        QVERIFY(value(of.arg(*to)).toString().contains(QStringLiteral("<name>0</name>"))); // bolt there
        QVERIFY(value(of.arg(*from)).toString().contains(QStringLiteral("<name>1</name>")));
        QCOMPARE(value(QStringLiteral("SELECT COUNT(*) FROM ProjectPhotos WHERE ProjectID = %1").arg(*to)).toInt(), 1);

        // A second copy joins what is there and doubles nothing
        const QString before = value(of.arg(*to)).toString();
        exec(QStringLiteral("UPDATE Annotations SET UpdateDate = '2026-01-01T00:00:00' WHERE ProjectID = %1")
                 .arg(*to));
        QVERIFY2(ProjectStore::copyPhoto(db, 7, *from, *to, &error), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Annotations WHERE FileID = 7").toInt(), 2);
        QCOMPARE(value(of.arg(*to)).toString().count(QStringLiteral("<object")),
                 before.count(QStringLiteral("<object")));
        QCOMPARE(value(QStringLiteral("SELECT UpdateDate FROM Annotations WHERE FileID = 7 AND ProjectID = %1")
                           .arg(*to)).toString(),
                 QStringLiteral("2026-01-01T00:00:00"));
    }

    void newerDatabaseIsLeftAlone()
    {
        exec("PRAGMA user_version = 99");
        QVERIFY2(migrate(), qPrintable(error));
        QVERIFY(!db.tables().contains(QStringLiteral("Projects")));
        QVERIFY(backups().isEmpty());
    }

    void aNewProjectStartsEmptyOrTakesClassesFromAnother()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        const auto empty = ProjectStore::createProject(db, "  Склад ", std::nullopt, &error);
        QVERIFY2(empty, qPrintable(error));
        QVERIFY(ProjectStore::classes(db, *empty).isEmpty());
        QCOMPARE(value("SELECT Name FROM Projects WHERE ProjectID = 2").toString(), QStringLiteral("Склад"));

        const auto copy = ProjectStore::createProject(db, "Copy", 1, &error);
        QVERIFY2(copy, qPrintable(error));
        QCOMPARE(ProjectStore::classes(db, *copy).size(), 2);
        QCOMPARE(ProjectStore::classNamed(db, *copy, "dog", &error), std::optional<int>(18));
        QVERIFY(!ProjectStore::createProject(db, "  ", std::nullopt, &error));
    }

    void namesDifferingInCaseOrSpacingAreOneClass()
    {
        const int project = emptyProject();
        QCOMPARE(ProjectStore::classNamed(db, project, "Каска", &error), std::optional<int>(0));
        QCOMPARE(ProjectStore::classNamed(db, project, "  каска ", &error), std::optional<int>(0));
        QCOMPARE(ProjectStore::classNamed(db, project, "Hard  hat", &error), std::optional<int>(1));
        QCOMPARE(ProjectStore::classNamed(db, project, "hard hat", &error), std::optional<int>(1));
        // A letter written as one code point or as two is the same letter
        QCOMPARE(ProjectStore::classNamed(db, project, QStringLiteral("\u0439од"), &error), std::optional<int>(2));
        QCOMPARE(ProjectStore::classNamed(db, project, QStringLiteral("\u0438\u0306од"), &error),
                 std::optional<int>(2));
        QVERIFY(!ProjectStore::classNamed(db, project, "   ", &error));
        QVERIFY(!ProjectStore::classNamed(db, 999, "x", &error));
        const auto classes = ProjectStore::classes(db, project);
        QCOMPARE(classes.size(), 3);
        QCOMPARE(classes.first().name, QStringLiteral("Каска"));
        QVERIFY(!classes.first().verified);
    }

    void renamingKeepsTheNumberAndRefusesATakenName()
    {
        const int project = emptyProject();
        ProjectStore::classNamed(db, project, "cup", &error);
        ProjectStore::classNamed(db, project, "grass", &error);
        QVERIFY2(ProjectStore::renameClass(db, project, 0, "Cup", &error), qPrintable(error));
        QVERIFY(!ProjectStore::renameClass(db, project, 0, " GRASS", &error));
        QVERIFY(!ProjectStore::renameClass(db, project, 7, "x", &error));
        QCOMPARE(ProjectStore::classes(db, project).first().name, QStringLiteral("Cup"));
    }

    void deletingAClassMovesItsBoxes()
    {
        add(1, {0, 17, 17}, QVariant());
        add(2, {0}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        const auto count = ProjectStore::boxesOfClass(db, 1, 17);
        QCOMPARE(count.boxes, 2);
        QCOMPARE(count.photos, 1);
        QVERIFY2(ProjectStore::deleteClass(db, 1, 17, 0, &error), qPrintable(error));
        QCOMPARE(ProjectStore::boxesOfClass(db, 1, 0).boxes, 4);
        QCOMPARE(ProjectStore::boxesOfClass(db, 1, 17).boxes, 0);
        QCOMPARE(rows("SELECT AnnotationID FROM Annotations WHERE UpdateDate IS NOT NULL"), QStringList({"1"}));
    }

    void aDeletedClassStaysDeletedUntilItIsNamedAgain()
    {
        add(1, {0, 17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        QVERIFY2(ProjectStore::deleteClass(db, 1, 17, std::nullopt, &error), qPrintable(error));
        QCOMPARE(ProjectStore::boxesOfClass(db, 1, 17).boxes, 0);
        QCOMPARE(ProjectStore::boxesOfClass(db, 1, 0).boxes, 1);
        // The pack still names it, and a later start does not bring it back
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(ProjectStore::classes(db, 1).size(), 1);
        QCOMPARE(ProjectStore::classNamed(db, 1, "Cat", &error), std::optional<int>(17));
        QCOMPARE(ProjectStore::classes(db, 1).size(), 2);
    }

    void deletingOntoAMissingClassChangesNothing()
    {
        add(1, {0, 17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        const QStringList before = rows("SELECT AnnotationXML FROM Annotations");
        QVERIFY(!ProjectStore::deleteClass(db, 1, 17, 17, &error));
        QVERIFY(!ProjectStore::deleteClass(db, 1, 17, 55, &error));
        exec("CREATE TRIGGER stop BEFORE UPDATE ON Classes BEGIN SELECT RAISE(ABORT, 'stopped'); END");
        QVERIFY(!ProjectStore::deleteClass(db, 1, 17, 0, &error));
        QCOMPARE(rows("SELECT AnnotationXML FROM Annotations"), before);
    }

    void theServerKnowsNeitherNewNumbersNorClassesOfAPerson()
    {
        const QMap<int, QString> server{{0, "person"}, {17, "cat"}, {40, "sign"}};
        const QList<ProjectStore::Class> project{{0, "person", false, true}, {17, "my cat", false, false},
                                                 {40, "#40", false, false}, {91, "палета", false, false}};
        QCOMPARE(ProjectStore::unknownToServer({0, 40, 0}, server, project), QList<int>());
        QCOMPARE(ProjectStore::unknownToServer({0, 91, 17, 91, 5, -1}, server, project),
                 QList<int>({91, 17, 5, -1}));
    }

    void aModelBringsAndTakesItsClassesAtOnce()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto own = ProjectStore::createProject(db, "own", std::nullopt, &error, {"Cat", "diduh"});
        QVERIFY(own);
        const QString list = QStringLiteral("SELECT ClassID, Name, Verified, Deleted FROM Classes "
                                            "WHERE ProjectID = %1 ORDER BY ClassID").arg(*own);
        QStringList joined;
        QVERIFY2(ProjectStore::useModel(db, packs(), *own, bundled, true, &joined, &error), qPrintable(error));
        QCOMPARE(rows(list), QStringList({"0|Cat|0|0", "1|diduh|0|0", "2|person|1|0"}));
        QCOMPARE(joined, QStringList{"Cat"});

        // The person's class stays theirs, the model's one without a box goes
        QVERIFY2(ProjectStore::useModel(db, packs(), *own, bundled, false, nullptr, &error), qPrintable(error));
        QCOMPARE(rows(list), QStringList({"0|Cat|0|0", "1|diduh|0|0", "2|person|1|2"}));

        QVERIFY2(ProjectStore::useModel(db, packs(), *own, bundled, true, &joined, &error), qPrintable(error));
        QCOMPARE(rows(list), QStringList({"0|Cat|0|0", "1|diduh|0|0", "2|person|1|0"}));
        QVERIFY(joined.isEmpty());

        // One the person deleted stays deleted
        QVERIFY2(ProjectStore::deleteClass(db, *own, 2, std::nullopt, &error), qPrintable(error));
        QVERIFY2(ProjectStore::useModel(db, packs(), *own, bundled, false, nullptr, &error), qPrintable(error));
        QVERIFY2(ProjectStore::useModel(db, packs(), *own, bundled, true, nullptr, &error), qPrintable(error));
        QCOMPARE(rows(list), QStringList({"0|Cat|0|0", "1|diduh|0|0", "2|person|1|1"}));
    }

    void theServerGetsTheModelsNumberForALinkedClass()
    {
        const QMap<int, QString> server{{1, "person"}, {62, "tv"}, {73, "laptop"}};
        // The project numbers its own way: tv was typed first, person and laptop came with the model
        const QList<ProjectStore::Class> project{{0, "tv", false, false}, {1, "laptop", false, true},
                                                 {2, "person", false, true}, {3, "diduh", false, false},
                                                 {4, "monitor", false, false}};
        const QHash<int, int> models{{0, 62}, {1, 73}, {2, 1}, {3, -1}, {4, 62}};
        QCOMPARE(ProjectStore::serverNumbers({0, 1, 2, 3, 4, 0}, server, project, models),
                 (QHash<int, int>{{0, 62}, {1, 73}, {2, 1}}));
        // A number the server itself has, linked to no other, goes as it is
        QCOMPARE(ProjectStore::serverNumbers({62}, server, {{62, "tv", false, true}}, {}),
                 (QHash<int, int>{{62, 62}}));
        // A person's class numbered like another class of the server is never sent as that one
        QCOMPARE(ProjectStore::serverNumbers({62, 0}, server,
                                             {{0, "tv", false, true}, {62, "diduh", false, false}}, {{0, 62}}),
                 (QHash<int, int>{{0, 62}}));
        // Nor is a class without a name
        QVERIFY(ProjectStore::serverNumbers({62}, server, {{62, "", false, false}}, {}).isEmpty());
    }

    void theClassesOfAPhotoAreThoseOfItsProject()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(ProjectStore::classesOfPhoto(db, 1, "other").size(), 2);
        // A photo saved since the last start has no project yet: its pack's one
        QCOMPARE(ProjectStore::classesOfPhoto(db, 2, bundled).size(), 2);
        QVERIFY(ProjectStore::classesOfPhoto(db, 2, "other").isEmpty());
        QVERIFY2(ProjectStore::renameClass(db, 1, 17, "Cat", &error), qPrintable(error));
        QVERIFY(ProjectStore::classesOfPhoto(db, 1, bundled).last().verified);
        QVERIFY2(ProjectStore::renameClass(db, 1, 17, "tiger", &error), qPrintable(error));
        QVERIFY(!ProjectStore::classesOfPhoto(db, 1, bundled).last().verified);
    }

    void aClassForAPackGetsItsProjectFirst()
    {
        QVERIFY2(migrate(), qPrintable(error));
        QVERIFY(ProjectStore::classesOfPack(db, bundled).isEmpty());
        const auto added = ProjectStore::classNamedForPack(db, packs(), bundled, "  Pallet ", &error);
        QVERIFY2(added, qPrintable(error));
        const auto after = ProjectStore::classesOfPack(db, bundled);
        QCOMPARE(after.size(), packs().classNames(bundled).size() + 1);
        QCOMPARE(after.last().id, *added);
        QCOMPARE(after.last().name, QStringLiteral("Pallet"));
        QVERIFY(!after.last().verified);
        QCOMPARE(ProjectStore::classNamedForPack(db, packs(), bundled, "PALLET", &error), added);
        QVERIFY(!ProjectStore::classNamedForPack(db, packs(), bundled, "  ", &error));
    }

    void savedSinceTheStartIsChangedToo()
    {
        QVERIFY2(migrate(), qPrintable(error));
        add(2, {17, 17}, bundled);
        const auto project = ProjectStore::openProjectOfPack(db, packs(), bundled, &error);
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(ProjectStore::boxCounts(db, *project).value(17).boxes, 2);
        QCOMPARE(ProjectStore::boxCounts(db, *project).value(17).photos, 1);
        QVERIFY2(ProjectStore::deleteClass(db, *project, 17, std::nullopt, &error), qPrintable(error));
        QCOMPARE(ProjectStore::boxCounts(db, *project).value(17).boxes, 0);
    }

    void aClassNamedBackAsTheServerNamesItIsTheServersAgain()
    {
        const QMap<int, QString> server{{17, "cat"}};
        QCOMPARE(ProjectStore::unknownToServer({17}, server, {{17, "Cat", false, false}}), QList<int>());
    }

    void aModelUpdateNeverTakesTheNumberOfAPersonsClass()
    {
        add(1, {17}, QVariant());
        QVERIFY2(migrate(), qPrintable(error));
        const auto mine = ProjectStore::classNamedForPack(db, packs(), bundled, "forklift", &error);
        QCOMPARE(mine, std::optional<int>(18));
        add(2, {18}, bundled);
        const QString saved = value("SELECT AnnotationXML FROM Annotations WHERE FileID = 2").toString();

        // The next version of the model has a class of its own under 18
        ProjectStore::Packs grown = grownBy({{18, "kite"}});
        const auto project = ProjectStore::openProjectOfPack(db, grown, bundled, &error);
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(modelClass(grown, *project, 18), 19);
        QCOMPARE(modelClass(grown, *project, 17), 17);
        QCOMPARE(value("SELECT AnnotationXML FROM Annotations WHERE FileID = 2").toString(), saved);

        // The picker, the export and the uploads that send names
        const auto names = ProjectStore::shownNames(grown.classNames(bundled),
                                                    ProjectStore::classesOfPack(db, bundled),
                                                    ProjectStore::numbersOnlyOfModel(db, bundled));
        QCOMPARE(names, (QMap<int, QString>{{0, "person"}, {17, "cat"}, {18, "forklift"}, {19, "kite"}}));
        // The descriptions of the pack's labels follow
        const auto models = ProjectStore::modelClassesOfPack(db, bundled);
        QCOMPARE(models.value(18, 0), -1);
        QCOMPARE(models.value(19, 0), 18);
        // Google Cloud knows neither number: not the person's 18, not 19
        const auto classes = ProjectStore::classesOfPack(db, bundled);
        QCOMPARE(ProjectStore::unknownToServer({18, 19, 17}, grown.classNames(bundled), classes),
                 QList<int>({18, 19}));
        // A server with its own class under 19 must not take a moved class for it
        QMap<int, QString> server = grown.classNames(bundled);
        server.insert(19, "dog");
        QCOMPARE(ProjectStore::unknownToServer({19}, server, classes), QList<int>({19}));
    }

    void aModelThatReordersItsClassesIsFollowedByName()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto first = ProjectStore::openProjectOfPack(db, packs(), bundled, &error);
        QVERIFY2(first, qPrintable(error));
        ProjectStore::Packs reordered = packs();
        reordered.classNames = [](const QString &) { return QMap<int, QString>{{0, "cat"}, {17, "person"}}; };
        const auto project = ProjectStore::openProjectOfPack(db, reordered, bundled, &error);
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(modelClass(reordered, *project, 0), 17);
        QCOMPARE(modelClass(reordered, *project, 17), 0);
        QCOMPARE(value("SELECT COUNT(*) FROM Classes").toInt(), 2);
    }

    void aSecondModelsClassesAreMatchedByNameAndNeverByNumber()
    {
        QVERIFY2(migrate(), qPrintable(error));
        const auto project = ProjectStore::openProjectOfPack(db, packs(), bundled, &error);
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(ProjectStore::extraModelsOfPack(db, bundled), QStringList());
        QVERIFY2(ProjectStore::setExtraModel(db, *project, "other", true, &error), qPrintable(error));
        QCOMPARE(ProjectStore::extraModelsOfPack(db, bundled), QStringList{"other"});

        // Its class 0 is another thing than the project's class 0, its class 5 is the project's cat
        const QMap<int, QString> others{{0, "forklift"}, {5, "Cat"}};
        const auto classOf = [&](int number) {
            return ProjectStore::classOfModel(db, *project, "other", number, others, others, &error).value_or(-1);
        };
        QCOMPARE(classOf(5), 17);
        QCOMPARE(classOf(0), 18);
        QCOMPARE(classOf(0), 18);
        QCOMPARE(value("SELECT AddedByPack FROM Classes WHERE ClassID = 18").toString(), QStringLiteral("other"));
        // Nothing of it touches the classes of the project's own model
        QCOMPARE(modelClass(packs(), *project, 0), 0);

        QVERIFY2(ProjectStore::setExtraModel(db, *project, "other", false, &error), qPrintable(error));
        QCOMPARE(ProjectStore::extraModelsOfPack(db, bundled), QStringList());
    }

    void aClassTheModelRenamesKeepsItsOldBoxesName()
    {
        add(1, {17}, QVariant());
        QVERIFY2(ProjectStore::openProjectOfPack(prepared(), packs(), bundled, &error), qPrintable(error));
        ProjectStore::Packs renamed = packs();
        renamed.classNames = [](const QString &) { return QMap<int, QString>{{0, "person"}, {17, "tiger"}}; };
        const auto project = ProjectStore::openProjectOfPack(db, renamed, bundled, &error);
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(modelClass(renamed, *project, 17), 18);
        const auto names = ProjectStore::shownNames(renamed.classNames(bundled),
                                                    ProjectStore::classesOfPack(db, bundled),
                                                    ProjectStore::numbersOnlyOfModel(db, bundled));
        QCOMPARE(names, (QMap<int, QString>{{0, "person"}, {17, "cat"}, {18, "tiger"}}));
    }

    void namesFromTheServerMoveNoClass()
    {
        QVERIFY2(ProjectStore::openProjectOfPack(prepared(), packs(), bundled, &error), qPrintable(error));
        ProjectStore::Packs synced = packs();
        synced.modelNames = packs().classNames;
        synced.classNames = [](const QString &) { return QMap<int, QString>{{0, "people"}, {17, "feline"}}; };
        const auto project = ProjectStore::openProjectOfPack(db, synced, bundled, &error);
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(modelClass(synced, *project, 0), 0);
        QCOMPARE(modelClass(synced, *project, 17), 17);
        QCOMPARE(value("SELECT COUNT(*) FROM Classes").toInt(), 2);
    }

    void aClassAPersonAskedForOrFilledIsNoLongerOnlyTheModels()
    {
        QVERIFY2(ProjectStore::openProjectOfPack(prepared(), packs(), bundled, &error), qPrintable(error));
        ProjectStore::Packs grown = grownBy({{40, "kite"}, {41, "boat"}, {42, "sled"}});
        const auto project = ProjectStore::openProjectOfPack(db, grown, bundled, &error);
        QVERIFY2(project, qPrintable(error));
        addXml(1, "<annotation><object><name>40</name><confidence>0.6000</confidence></object></annotation>");
        QVERIFY2(ProjectStore::openProjectOfPack(db, grown, bundled, &error), qPrintable(error));
        // The person asks for "boat" and moves the kites, unconfirmed as they are, to "sled"
        QCOMPARE(ProjectStore::classNamed(db, *project, "Boat", &error).value_or(-1), 41);
        QVERIFY2(ProjectStore::deleteClass(db, *project, 40, 42, &error), qPrintable(error));
        QCOMPARE(ProjectStore::unusedModelClasses(db, *project).ids, QList<int>());
        QCOMPARE(ProjectStore::boxesOfClass(db, *project, 42).boxes, 1);
    }

    void unusedClassesOfAModelGoInOneStepAndStayGone()
    {
        QVERIFY2(ProjectStore::openProjectOfPack(prepared(), packs(), bundled, &error), qPrintable(error));
        ProjectStore::Packs grown = grownBy({{40, "kite"}, {41, "boat"}, {42, "sled"}});
        const auto project = ProjectStore::openProjectOfPack(db, grown, bundled, &error);
        QVERIFY2(project, qPrintable(error));
        // 40 has only the model's box, 41 a confirmed one, 42 none; the first list is never offered
        addXml(1, "<annotation><object><name>40</name><confidence>0.6000</confidence></object>"
                  "<object><name>41</name><confidence>1.0000</confidence></object>"
                  "<object><name>0</name><confidence>0.5000</confidence></object></annotation>");
        QVERIFY2(ProjectStore::openProjectOfPack(db, grown, bundled, &error), qPrintable(error));
        const auto unused = ProjectStore::unusedModelClasses(db, *project);
        QCOMPARE(unused.ids, QList<int>({40, 42}));
        QCOMPARE(unused.boxes, 1);
        QVERIFY2(ProjectStore::deleteUnusedModelClasses(db, *project, &error), qPrintable(error));
        QCOMPARE(ProjectStore::boxesOfClass(db, *project, 40).boxes, 0);
        QCOMPARE(ProjectStore::boxesOfClass(db, *project, 0).boxes, 1);

        QVERIFY2(ProjectStore::openProjectOfPack(db, grown, bundled, &error), qPrintable(error));
        QCOMPARE(modelClass(grown, *project, 40), 40);
        // Swept, not chosen one by one: the model may bring it back
        QCOMPARE(value("SELECT Deleted FROM Classes WHERE ClassID = 40").toInt(), 2);
        QCOMPARE(value("SELECT COUNT(*) FROM Classes").toInt(), 5);
    }

    void sweptModelClassesComeBackAndDeletedOwnOnesDoNot()
    {
        QString error;
        QVERIFY2(migrate(), qPrintable(error));
        const auto project = ProjectStore::createProject(db, "old", std::nullopt, &error, {"own"});
        QVERIFY2(project, qPrintable(error));
        // As schema 4 left them: two classes of a model, one with a box, and a class of one's own
        exec(QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name) VALUES (%1, 7, 'boxed'), "
                            "(%1, 8, 'swept')").arg(*project));
        exec(QStringLiteral("UPDATE Classes SET Deleted = 1 WHERE ProjectID = %1").arg(*project));
        exec(QStringLiteral("INSERT INTO ModelClassMap (ProjectID, PackID, ModelClass, ClassID) "
                            "VALUES (%1, 'm', 0, 7), (%1, 'm', 1, 8)").arg(*project));
        exec(QStringLiteral("INSERT INTO Annotations (FileID, ProjectID, AnnotationXML) VALUES (7, %1, "
                            "'<annotation><object><name>7</name></object></annotation>')").arg(*project));
        exec("PRAGMA user_version = 4");

        QVERIFY2(migrate(), qPrintable(error));
        const QString deleted = QStringLiteral("SELECT Deleted FROM Classes WHERE ProjectID = %1 AND Name = '%2'");
        QCOMPARE(value(deleted.arg(*project).arg("swept")).toInt(), 2);
        QCOMPARE(value(deleted.arg(*project).arg("boxed")).toInt(), 1);
        QCOMPARE(value(deleted.arg(*project).arg("own")).toInt(), 1);

        // Once: what a person deletes afterwards stays theirs
        exec(QStringLiteral("UPDATE Classes SET Deleted = 1 WHERE ProjectID = %1 AND ClassID = 8").arg(*project));
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value(deleted.arg(*project).arg("swept")).toInt(), 1);
    }

private:
    QSqlDatabase prepared()
    {
        migrate();
        return db;
    }

    // The test pack with more classes
    ProjectStore::Packs grownBy(const QMap<int, QString> &more)
    {
        ProjectStore::Packs grown = packs();
        QMap<int, QString> names = grown.classNames(bundled);
        names.insert(more);
        grown.classNames = [names](const QString &id) { return id == bundled ? names : QMap<int, QString>(); };
        return grown;
    }

    int modelClass(const ProjectStore::Packs &from, int projectId, int number)
    {
        const auto names = from.classNames(bundled);
        const auto modelNames = from.modelNames ? from.modelNames(bundled) : names;
        return ProjectStore::classOfModel(db, projectId, bundled, number, modelNames, names, &error).value_or(-1);
    }

    void addXml(int fileId, const QByteArray &xml)
    {
        QSqlQuery query(db);
        query.prepare("INSERT INTO Annotations (FileID, AnnotationXML) VALUES (?, ?)");
        query.addBindValue(fileId);
        query.addBindValue(QString::fromUtf8(xml));
        QVERIFY2(query.exec(), qPrintable(query.lastError().text()));
    }

    int emptyProject()
    {
        if (!migrate())
            return -1;
        return ProjectStore::createProject(db, "p", std::nullopt, &error).value_or(-1);
    }

    bool migrate() { return ProjectStore::migrate(db, packs(), dir->filePath("backup"), &error); }

    void exec(const QString &sql)
    {
        QSqlQuery query(db);
        QVERIFY2(query.exec(sql), qPrintable(query.lastError().text()));
    }

    void add(int fileId, const QList<int> &classNumbers, const QVariant &packId)
    {
        QSqlQuery query(db);
        query.prepare("INSERT INTO Annotations (UserID, FileID, AnnotationXML, PackID) VALUES (1, ?, ?, ?)");
        query.addBindValue(fileId);
        query.addBindValue(QString::fromUtf8(boxes(classNumbers)));
        query.addBindValue(packId);
        QVERIFY2(query.exec(), qPrintable(query.lastError().text()));
    }

    QStringList rows(const QString &sql)
    {
        QStringList out;
        QSqlQuery query(sql, db);
        while (query.next()) {
            QStringList columns;
            for (int i = 0; query.value(i).isValid(); ++i)
                columns << query.value(i).toString();
            out << columns.join('|');
        }
        return out;
    }

    QVariant value(const QString &sql)
    {
        QSqlQuery query(sql, db);
        return query.next() ? query.value(0) : QVariant();
    }

    QStringList dump()
    {
        return rows("SELECT * FROM Projects") + rows("SELECT * FROM Classes") + rows("SELECT * FROM ProjectModels")
               + rows("SELECT * FROM ProjectPhotos") + rows("SELECT AnnotationID, ProjectID FROM Annotations");
    }

    QStringList backups() { return QDir(dir->filePath("backup")).entryList(QDir::Files); }

    std::unique_ptr<QTemporaryDir> dir;
    QSqlDatabase db;
    QString error;
};

QTEST_GUILESS_MAIN(ProjectStoreTest)
#include "tst_projectstore.moc"
