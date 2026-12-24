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

private slots:
    void init()
    {
        dir.reset(new QTemporaryDir);
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("test"));
        db.setDatabaseName(dir->filePath(QStringLiteral("app.db")));
        QVERIFY(db.open());
        exec("CREATE TABLE Annotations (AnnotationID INTEGER PRIMARY KEY AUTOINCREMENT, UserID INTEGER, "
             "FileID INTEGER, AnnotationXML TEXT, PackID TEXT)");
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

        exec("DROP TRIGGER stop");
        QVERIFY2(migrate(), qPrintable(error));
        QCOMPARE(value("SELECT COUNT(*) FROM Projects").toInt(), 2);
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

    void newerDatabaseIsLeftAlone()
    {
        exec("PRAGMA user_version = 99");
        QVERIFY2(migrate(), qPrintable(error));
        QVERIFY(!db.tables().contains(QStringLiteral("Projects")));
        QVERIFY(backups().isEmpty());
    }

private:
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
