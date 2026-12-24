#include "projectstore.h"

#include <optional>

#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace ProjectStore {
namespace {

bool run(QSqlQuery &query, QString *error)
{
    if (query.exec())
        return true;
    *error = query.lastError().text() + QLatin1String(" in: ") + query.lastQuery();
    return false;
}

bool run(const QSqlDatabase &db, const QString &sql, const QVariantList &values, QString *error)
{
    QSqlQuery query(db);
    if (!query.prepare(sql)) {
        *error = query.lastError().text() + QLatin1String(" in: ") + sql;
        return false;
    }
    for (const QVariant &value : values)
        query.addBindValue(value);
    return run(query, error);
}

std::optional<QVariant> firstValue(const QSqlDatabase &db, const QString &sql,
                                   const QVariantList &values, QString *error)
{
    QSqlQuery query(db);
    query.prepare(sql);
    for (const QVariant &value : values)
        query.addBindValue(value);
    if (!run(query, error))
        return std::nullopt;
    return query.next() ? query.value(0) : QVariant();
}

bool backup(const QSqlDatabase &db, const QString &backupDir, QString *error)
{
    if (!QDir().mkpath(backupDir)) {
        *error = QStringLiteral("cannot create the backup folder %1").arg(backupDir);
        return false;
    }
    const QString path = QDir(backupDir).filePath(
        QStringLiteral("before_projects_%1.db")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"))));
    // A consistent copy of an open database, which copying the file is not
    return run(db, QStringLiteral("VACUUM INTO ?"), {path}, error);
}

bool createTables(const QSqlDatabase &db, QString *error)
{
    const QString tables[] = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS Projects (ProjectID INTEGER PRIMARY KEY AUTOINCREMENT, "
                       "Name TEXT NOT NULL, OriginPackID TEXT UNIQUE, NextClassID INTEGER NOT NULL DEFAULT 0, "
                       "CreatedAt DATETIME)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS Classes (ProjectID INTEGER NOT NULL, ClassID INTEGER NOT NULL, "
                       "Name TEXT NOT NULL, Hidden INTEGER NOT NULL DEFAULT 0, Verified INTEGER NOT NULL DEFAULT 0, "
                       "PRIMARY KEY (ProjectID, ClassID))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS ProjectModels (ProjectID INTEGER NOT NULL, PackID TEXT NOT NULL, "
                       "Enabled INTEGER NOT NULL DEFAULT 1, Position INTEGER NOT NULL DEFAULT 0, "
                       "PRIMARY KEY (ProjectID, PackID))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS ModelClassMap (ProjectID INTEGER NOT NULL, PackID TEXT NOT NULL, "
                       "ModelClass INTEGER NOT NULL, ClassID INTEGER, PRIMARY KEY (ProjectID, PackID, ModelClass))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS ProjectPhotos (ProjectID INTEGER NOT NULL, FileID INTEGER NOT NULL, "
                       "PRIMARY KEY (ProjectID, FileID))"),
    };
    for (const QString &sql : tables) {
        if (!run(db, sql, {}, error))
            return false;
    }
    QSqlQuery columns(db);
    columns.prepare(QStringLiteral("PRAGMA table_info(Annotations)"));
    if (!run(columns, error))
        return false;
    while (columns.next()) {
        if (columns.value(QStringLiteral("name")).toString() == QLatin1String("ProjectID"))
            return true;
    }
    columns.finish();
    return run(db, QStringLiteral("ALTER TABLE Annotations ADD COLUMN ProjectID INTEGER"), {}, error);
}

// The class numbers of the boxes in an annotation; anything that is not a number is not a class
QSet<int> classNumbers(const QByteArray &xml)
{
    QSet<int> numbers;
    QDomDocument document;
    if (!document.setContent(xml))
        return numbers;
    const QDomNodeList objects = document.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.size(); ++i) {
        bool ok = false;
        const int number = objects.at(i).firstChildElement(QStringLiteral("name")).text().toInt(&ok);
        if (ok && number >= 0)
            numbers.insert(number);
    }
    return numbers;
}

// The project that holds the annotations made with a pack, created when there is none
std::optional<int> projectOfPack(const QSqlDatabase &db, const Packs &packs, const QString &packId,
                                 QString *error)
{
    const auto existing = firstValue(db, QStringLiteral("SELECT ProjectID FROM Projects WHERE OriginPackID = ?"),
                                     {packId}, error);
    if (!existing)
        return std::nullopt;
    if (existing->isValid())
        return existing->toInt();

    const QString title = packs.title(packId);
    QSqlQuery insert(db);
    insert.prepare(QStringLiteral("INSERT INTO Projects (Name, OriginPackID, CreatedAt) VALUES (?, ?, ?)"));
    insert.addBindValue(title.isEmpty() ? packId : title);
    insert.addBindValue(packId);
    insert.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!run(insert, error))
        return std::nullopt;
    const int projectId = insert.lastInsertId().toInt();

    // The pack's classes are verified ones; a class added by a person is not
    const QMap<int, QString> names = packs.classNames(packId);
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        if (!run(db, QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name, Verified) VALUES (?, ?, ?, 1)"),
                 {projectId, it.key(), it.value()}, error))
            return std::nullopt;
    }
    if (!run(db, QStringLiteral("INSERT INTO ProjectModels (ProjectID, PackID) VALUES (?, ?)"),
             {projectId, packId}, error))
        return std::nullopt;
    return projectId;
}

struct Unassigned {
    int annotationId;
    int fileId;
    QString packId;
    QByteArray xml;
};

bool assignAnnotations(const QSqlDatabase &db, const Packs &packs, QString *error)
{
    // Read all first: the rows are changed below
    QList<Unassigned> rows;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT AnnotationID, FileID, PackID, AnnotationXML FROM Annotations "
                                 "WHERE ProjectID IS NULL ORDER BY AnnotationID"));
    if (!run(query, error))
        return false;
    while (query.next()) {
        const QString packId = query.value(2).toString();
        rows.append({query.value(0).toInt(), query.value(1).toInt(),
                     packId.isEmpty() ? packs.bundledId : packId, query.value(3).toByteArray()});
    }
    query.finish();

    QSet<int> changed;
    for (const Unassigned &row : std::as_const(rows)) {
        // Made with the built-in pack, which this build does not have: a later start takes it in
        if (row.packId.isEmpty())
            continue;
        const auto projectId = projectOfPack(db, packs, row.packId, error);
        if (!projectId)
            return false;
        changed.insert(*projectId);
        for (const int number : classNumbers(row.xml)) {
            if (!run(db, QStringLiteral("INSERT OR IGNORE INTO Classes (ProjectID, ClassID, Name) VALUES (?, ?, ?)"),
                     {*projectId, number, QStringLiteral("#%1").arg(number)}, error))
                return false;
        }
        if (!run(db, QStringLiteral("UPDATE Annotations SET ProjectID = ? WHERE AnnotationID = ?"),
                 {*projectId, row.annotationId}, error)
            || !run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) VALUES (?, ?)"),
                    {*projectId, row.fileId}, error))
            return false;
    }
    for (const int projectId : std::as_const(changed)) {
        if (!run(db, QStringLiteral("UPDATE Projects SET NextClassID = MAX(NextClassID, "
                                    "(SELECT IFNULL(MAX(ClassID) + 1, 0) FROM Classes WHERE ProjectID = ?)) "
                                    "WHERE ProjectID = ?"),
                 {projectId, projectId}, error))
            return false;
    }
    return true;
}

} // namespace

bool migrate(QSqlDatabase db, const Packs &packs, const QString &backupDir, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    const auto version = firstValue(db, QStringLiteral("PRAGMA user_version"), {}, error);
    if (!version)
        return false;
    // A newer app's database is left alone
    if (version->toInt() > schemaVersion)
        return true;
    if (version->toInt() < schemaVersion && !backup(db, backupDir, error))
        return false;

    if (!db.transaction()) {
        *error = db.lastError().text();
        return false;
    }
    const bool done = createTables(db, error) && assignAnnotations(db, packs, error)
                      && run(db, QStringLiteral("PRAGMA user_version = %1").arg(schemaVersion), {}, error);
    if (done && db.commit())
        return true;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

} // namespace ProjectStore
