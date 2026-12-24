#include "projectstore.h"

#include <optional>

#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace ProjectStore {
namespace {

// The project of annotations made with no pack; empty, not null, so that SQL can find it
const QString noPack = QStringLiteral("");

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
    // One copy per schema step: a migration that keeps failing must not fill the storage. The
    // earlier copy is removed only once the new one is complete.
    const QDir dir(backupDir);
    const QString path = dir.filePath(QStringLiteral("before_schema_%1.db").arg(schemaVersion));
    const QString partial = path + QStringLiteral(".part");
    QFile::remove(partial);
    // A consistent copy of an open database, which copying the file is not
    if (!run(db, QStringLiteral("VACUUM INTO ?"), {partial}, error)) {
        QFile::remove(partial);
        return false;
    }
    QFile::remove(path);
    if (QFile::rename(partial, path))
        return true;
    *error = QStringLiteral("cannot rename %1").arg(partial);
    return false;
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

// Adds the pack classes the project does not have yet and names the ones known only by number
bool addPackClasses(const QSqlDatabase &db, const Packs &packs, int projectId, const QString &packId,
                    QString *error)
{
    const QMap<int, QString> names = packs.classNames(packId);
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        if (it.value().isEmpty())
            continue;
        // The pack's classes are verified ones; a class added by a person is not
        if (!run(db, QStringLiteral("INSERT OR IGNORE INTO Classes (ProjectID, ClassID, Name, Verified) "
                                    "VALUES (?, ?, ?, 1)"),
                 {projectId, it.key(), it.value()}, error)
            || !run(db, QStringLiteral("UPDATE Classes SET Name = ?, Verified = 1 "
                                       "WHERE ProjectID = ? AND ClassID = ? AND Verified = 0 AND Name = ?"),
                    {it.value(), projectId, it.key(), QStringLiteral("#%1").arg(it.key())}, error))
            return false;
    }
    return true;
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

    const bool hasModel = !packId.isEmpty();
    QString title = hasModel ? packs.title(packId) : packs.noPackTitle;
    if (title.isEmpty())
        title = packId;
    QSqlQuery insert(db);
    insert.prepare(QStringLiteral("INSERT INTO Projects (Name, OriginPackID, CreatedAt) VALUES (?, ?, ?)"));
    insert.addBindValue(title);
    insert.addBindValue(packId);
    insert.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!run(insert, error))
        return std::nullopt;
    const int projectId = insert.lastInsertId().toInt();

    if (hasModel
        && !run(db, QStringLiteral("INSERT INTO ProjectModels (ProjectID, PackID) VALUES (?, ?)"),
                {projectId, packId}, error))
        return std::nullopt;
    return projectId;
}

// A build that gains its built-in pack hands it the project of the annotations that named none
bool adoptBuiltInPack(const QSqlDatabase &db, const Packs &packs, QString *error)
{
    if (packs.bundledId.isEmpty())
        return true;
    const auto orphan = firstValue(
        db,
        QStringLiteral("SELECT ProjectID FROM Projects WHERE OriginPackID = '' "
                       "AND NOT EXISTS (SELECT 1 FROM Projects WHERE OriginPackID = ?)"),
        {packs.bundledId}, error);
    if (!orphan)
        return false;
    if (!orphan->isValid())
        return true;
    const QString title = packs.title(packs.bundledId);
    return run(db, QStringLiteral("UPDATE Projects SET OriginPackID = ?, Name = ? WHERE ProjectID = ?"),
               {packs.bundledId, title.isEmpty() ? packs.bundledId : title, *orphan}, error)
           && run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectModels (ProjectID, PackID) VALUES (?, ?)"),
                  {*orphan, packs.bundledId}, error);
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
                     !packId.isEmpty() ? packId : !packs.bundledId.isEmpty() ? packs.bundledId : noPack,
                     query.value(3).toByteArray()});
    }
    query.finish();

    for (const Unassigned &row : std::as_const(rows)) {
        const auto projectId = projectOfPack(db, packs, row.packId, error);
        if (!projectId)
            return false;
        for (const int number : classNumbers(row.xml)) {
            if (!run(db, QStringLiteral("INSERT OR IGNORE INTO Classes (ProjectID, ClassID, Name) VALUES (?, ?, ?)"),
                     {*projectId, number, QStringLiteral("#%1").arg(number)}, error))
                return false;
        }
        if (!run(db, QStringLiteral("UPDATE Annotations SET ProjectID = ? WHERE AnnotationID = ?"),
                 {*projectId, row.annotationId}, error))
            return false;
        // An annotation saved without its file record belongs to no photo
        if (row.fileId > 0
            && !run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) VALUES (?, ?)"),
                    {*projectId, row.fileId}, error))
            return false;
    }
    return true;
}

// Brings the projects made from packs up to date with what the packs name now
bool refreshClasses(const QSqlDatabase &db, const Packs &packs, QString *error)
{
    QList<std::pair<int, QString>> projects;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT ProjectID, OriginPackID FROM Projects WHERE OriginPackID IS NOT NULL"));
    if (!run(query, error))
        return false;
    while (query.next())
        projects.append({query.value(0).toInt(), query.value(1).toString()});
    query.finish();

    for (const auto &[projectId, packId] : std::as_const(projects)) {
        if (!addPackClasses(db, packs, projectId, packId.isEmpty() ? noPack : packId, error)
            || !run(db, QStringLiteral("UPDATE Projects SET NextClassID = MAX(NextClassID, "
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
    const bool done = createTables(db, error) && adoptBuiltInPack(db, packs, error)
                      && assignAnnotations(db, packs, error) && refreshClasses(db, packs, error)
                      && run(db, QStringLiteral("PRAGMA user_version = %1").arg(schemaVersion), {}, error);
    if (done && db.commit())
        return true;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

} // namespace ProjectStore
