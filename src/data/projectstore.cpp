#include "projectstore.h"
#include "classname.h"
#include "detectionmerge.h"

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
QString backupPath(const QString &backupDir);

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
    const QString path = backupPath(backupDir);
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

// An earlier version of the app changes and deletes annotations by their photo alone, so there
// one edit reaches the boxes of every project on it. The database itself keeps what was there:
// for each photo and project the latest versions, and the first one of every day, so that many
// edits in such a version do not push out what there was before them
bool keepReplacedBoxes(const QSqlDatabase &db, QString *error)
{
    constexpr int keptVersions = 20;
    const QString keep = QStringLiteral(
        "CREATE TRIGGER IF NOT EXISTS %1 AFTER %2 ON Annotations WHEN %3 BEGIN "
        "INSERT INTO ReplacedBoxes (FileID, ProjectID, AnnotationXML, ReplacedAt) "
        "VALUES (OLD.FileID, OLD.ProjectID, OLD.AnnotationXML, datetime('now')); "
        "DELETE FROM ReplacedBoxes WHERE FileID IS OLD.FileID AND ProjectID IS OLD.ProjectID AND ID NOT IN "
        "(SELECT ID FROM ReplacedBoxes WHERE FileID IS OLD.FileID AND ProjectID IS OLD.ProjectID "
        "ORDER BY ID DESC LIMIT %4) AND ID NOT IN "
        "(SELECT MIN(ID) FROM ReplacedBoxes WHERE FileID IS OLD.FileID AND ProjectID IS OLD.ProjectID "
        "GROUP BY date(ReplacedAt)); END");
    const QString statements[] = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS ReplacedBoxes (ID INTEGER PRIMARY KEY AUTOINCREMENT, "
                       "FileID INTEGER, ProjectID INTEGER, AnnotationXML TEXT, ReplacedAt DATETIME)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS ReplacedBoxesOfPhoto ON ReplacedBoxes (FileID, ProjectID)"),
        // An earlier build's rules are replaced
        QStringLiteral("DROP TRIGGER IF EXISTS keepChangedBoxes"),
        QStringLiteral("DROP TRIGGER IF EXISTS keepDeletedBoxes"),
        keep.arg(QStringLiteral("keepChangedBoxes"), QStringLiteral("UPDATE OF AnnotationXML"),
                 QStringLiteral("OLD.AnnotationXML IS NOT NEW.AnnotationXML"), QString::number(keptVersions)),
        keep.arg(QStringLiteral("keepDeletedBoxes"), QStringLiteral("DELETE"), QStringLiteral("1"),
                 QString::number(keptVersions)),
    };
    for (const QString &sql : statements) {
        if (!run(db, sql, {}, error))
            return false;
    }
    return true;
}

bool createTables(const QSqlDatabase &db, QString *error)
{
    const QString tables[] = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS Projects (ProjectID INTEGER PRIMARY KEY AUTOINCREMENT, "
                       "Name TEXT NOT NULL, OriginPackID TEXT UNIQUE, NextClassID INTEGER NOT NULL DEFAULT 0, "
                       "CreatedAt DATETIME)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS Classes (ProjectID INTEGER NOT NULL, ClassID INTEGER NOT NULL, "
                       "Name TEXT NOT NULL, Hidden INTEGER NOT NULL DEFAULT 0, Verified INTEGER NOT NULL DEFAULT 0, "
                       "Deleted INTEGER NOT NULL DEFAULT 0, "
                       "AddedByPack TEXT NOT NULL DEFAULT '', Kept INTEGER NOT NULL DEFAULT 0, "
                       "PRIMARY KEY (ProjectID, ClassID))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS ProjectModels (ProjectID INTEGER NOT NULL, PackID TEXT NOT NULL, "
                       "Enabled INTEGER NOT NULL DEFAULT 1, Position INTEGER NOT NULL DEFAULT 0, "
                       "Synced INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (ProjectID, PackID))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS ModelClassMap (ProjectID INTEGER NOT NULL, PackID TEXT NOT NULL, "
                       "ModelClass INTEGER NOT NULL, ClassID INTEGER, ModelName TEXT NOT NULL DEFAULT '', "
                       "PRIMARY KEY (ProjectID, PackID, ModelClass))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS ProjectPhotos (ProjectID INTEGER NOT NULL, FileID INTEGER NOT NULL, "
                       "PRIMARY KEY (ProjectID, FileID))"),
        // A photo's projects are asked for by the photo, which the primary key does not serve
        QStringLiteral("CREATE INDEX IF NOT EXISTS ProjectPhotosOfFile ON ProjectPhotos (FileID)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS AnnotationsOfFile ON Annotations (FileID)"),
    };
    for (const QString &sql : tables) {
        if (!run(db, sql, {}, error))
            return false;
    }
    QSqlQuery columns(db);
    columns.prepare(QStringLiteral("PRAGMA table_info(Annotations)"));
    if (!run(columns, error))
        return false;
    bool hasProject = false;
    while (columns.next())
        hasProject |= columns.value(QStringLiteral("name")).toString() == QLatin1String("ProjectID");
    columns.finish();
    if (!hasProject && !run(db, QStringLiteral("ALTER TABLE Annotations ADD COLUMN ProjectID INTEGER"), {}, error))
        return false;
    QSqlQuery projectColumns(db);
    projectColumns.prepare(QStringLiteral("PRAGMA table_info(Projects)"));
    if (!run(projectColumns, error))
        return false;
    bool hasDescription = false;
    while (projectColumns.next())
        hasDescription |= projectColumns.value(QStringLiteral("name")).toString() == QLatin1String("Description");
    projectColumns.finish();
    if (!hasDescription
        && !run(db, QStringLiteral("ALTER TABLE Projects ADD COLUMN Description TEXT NOT NULL DEFAULT ''"), {}, error))
        return false;
    QSqlQuery modelColumns(db);
    modelColumns.prepare(QStringLiteral("PRAGMA table_info(ProjectModels)"));
    if (!run(modelColumns, error))
        return false;
    bool hasTicked = false;
    while (modelColumns.next())
        hasTicked |= modelColumns.value(QStringLiteral("name")).toString() == QLatin1String("Ticked");
    modelColumns.finish();
    // Whether a model of the project recognises; one that does not stays with its classes
    if (!hasTicked
        && !run(db, QStringLiteral("ALTER TABLE ProjectModels ADD COLUMN Ticked INTEGER NOT NULL DEFAULT 1"), {}, error))
        return false;
    return keepReplacedBoxes(db, error);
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

// The name of a class known by its number only
QString numberName(int classId)
{
    return QStringLiteral("#%1").arg(classId);
}

struct NamedClass {
    int id;
    bool deleted;
};

// A class of the project with this name, preferring one that has not been deleted
std::optional<NamedClass> findClass(const QSqlDatabase &db, int projectId, const QString &name, QString *error)
{
    // Compared here: SQLite folds the case of ASCII letters only
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT ClassID, Name, Deleted FROM Classes WHERE ProjectID = ? "
                                 "ORDER BY Deleted, ClassID"));
    query.addBindValue(projectId);
    if (!run(query, error))
        return std::nullopt;
    while (query.next()) {
        if (sameName(query.value(1).toString(), name))
            return NamedClass{query.value(0).toInt(), query.value(2).toBool()};
    }
    return std::nullopt;
}

bool insertClass(const QSqlDatabase &db, int projectId, int classId, const QString &name,
                 const QString &addedByPack, QString *error)
{
    const bool named = !name.isEmpty();
    // A class a model brings is a verified one; a class added by a person is not
    return run(db, QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name, Verified, AddedByPack) "
                                  "VALUES (?, ?, ?, ?, IFNULL(?, ''))"),
               {projectId, classId, named ? name : numberName(classId), named ? 1 : 0, addedByPack}, error)
           && run(db, QStringLiteral("UPDATE Projects SET NextClassID = MAX(NextClassID, ?) WHERE ProjectID = ?"),
                  {classId + 1, projectId}, error);
}

std::optional<int> freeNumber(const QSqlDatabase &db, int projectId, QString *error)
{
    const auto next = firstValue(
        db,
        QStringLiteral("SELECT MAX(NextClassID, (SELECT IFNULL(MAX(ClassID) + 1, 0) FROM Classes "
                       "WHERE ProjectID = Projects.ProjectID)) FROM Projects WHERE ProjectID = ?"),
        {projectId}, error);
    if (!next || !next->isValid())
        return std::nullopt;
    return next->toInt();
}

// Two classes of one model may share a name; the name then says nothing about which is which
bool oneClassHas(const QMap<int, QString> &names, const QString &name)
{
    return std::count_if(names.cbegin(), names.cend(),
                         [&name](const QString &other) { return ClassName::same(other, name); }) <= 1;
}

// The number of the project class for a model class that has no link that holds
std::optional<int> classForModel(const QSqlDatabase &db, int projectId, const QString &packId, int modelClass,
                                 const QMap<int, QString> &modelNames,
                                 const QMap<int, QString> &displayNames, const QString &addedByPack,
                                 QString *error)
{
    const QString modelName = modelNames.value(modelClass);
    const QString displayName = displayNames.value(modelClass);
    const std::pair<const QString &, const QMap<int, QString> &> candidates[] = {
        {modelName, modelNames}, {displayName, displayNames}};
    for (const auto &[name, names] : candidates) {
        if (name.isEmpty() || !oneClassHas(names, name))
            continue;
        const auto found = findClass(db, projectId, name, error);
        if (found)
            return found->id;
        if (!error->isEmpty())
            return std::nullopt;
    }

    const QString newName = displayName.isEmpty() ? modelName : displayName;
    const auto origin = firstValue(db, QStringLiteral("SELECT OriginPackID FROM Projects WHERE ProjectID = ?"),
                                   {projectId}, error);
    if (!origin)
        return std::nullopt;
    // Its own numbers belong to the pack the project was made from
    if (origin->toString() != packId) {
        const auto number = freeNumber(db, projectId, error);
        if (!number || !insertClass(db, projectId, *number, newName, addedByPack.isEmpty() ? packId : addedByPack, error))
            return std::nullopt;
        return number;
    }

    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT Name, Verified FROM Classes WHERE ProjectID = ? AND ClassID = ?"));
    query.addBindValue(projectId);
    query.addBindValue(modelClass);
    if (!run(query, error))
        return std::nullopt;
    if (!query.next()) {
        query.finish();
        if (!insertClass(db, projectId, modelClass, newName, addedByPack, error))
            return std::nullopt;
        return modelClass;
    }
    const QString taken = query.value(0).toString();
    const bool verified = query.value(1).toBool();
    query.finish();
    if (taken == numberName(modelClass) || (newName.isEmpty() ? verified : sameName(taken, newName)))
        return modelClass;
    const auto number = freeNumber(db, projectId, error);
    if (!number || !insertClass(db, projectId, *number, newName, addedByPack, error))
        return std::nullopt;
    return number;
}

// Links the classes of a pack to the project's, adding those it has none for
bool addPackClasses(const QSqlDatabase &db, const Packs &packs, int projectId, const QString &packId,
                    QString *error)
{
    const QMap<int, QString> names = packs.classNames(packId);
    const QMap<int, QString> modelNames = packs.modelNames ? packs.modelNames(packId) : names;
    QList<int> numbers = names.keys() + modelNames.keys();
    std::sort(numbers.begin(), numbers.end());
    numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
    // The pack a project was made from gives it its first list; whatever comes later is marked
    const auto first = firstValue(
        db,
        QStringLiteral("SELECT m.ProjectID FROM ProjectModels m JOIN Projects p ON p.ProjectID = m.ProjectID "
                       "WHERE m.ProjectID = ? AND m.PackID = ? AND p.OriginPackID = m.PackID AND m.Synced = 0"),
        {projectId, packId}, error);
    if (!first)
        return false;
    bool named = false;
    for (const int number : std::as_const(numbers)) {
        if (names.value(number).isEmpty() && modelNames.value(number).isEmpty())
            continue;
        named = true;
        if (!classOfModel(db, projectId, packId, number, modelNames, names, error, !first->isValid()))
            return false;
    }
    return !named || !first->isValid()
           || run(db, QStringLiteral("UPDATE ProjectModels SET Synced = 1 WHERE ProjectID = ? AND PackID = ?"),
                  {projectId, packId}, error);
}

bool hasClass(const QSqlDatabase &db, int projectId, int classId, QString *error)
{
    const auto found = firstValue(db, QStringLiteral("SELECT ClassID FROM Classes WHERE ProjectID = ? "
                                                     "AND ClassID = ? AND Deleted = 0"),
                                  {projectId, classId}, error);
    if (found && !found->isValid())
        *error = QStringLiteral("the project has no class %1").arg(classId);
    return found && found->isValid();
}

struct StoredAnnotation {
    int annotationId;
    int fileId;
    QByteArray xml;
    QDateTime updated;
};

std::optional<QList<StoredAnnotation>> annotationsOf(const QSqlDatabase &db, int projectId, QString *error)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT AnnotationID, FileID, AnnotationXML, UpdateDate "
                                 "FROM Annotations WHERE ProjectID = ?"));
    query.addBindValue(projectId);
    if (!run(query, error))
        return std::nullopt;
    QList<StoredAnnotation> out;
    while (query.next())
        out.append({query.value(0).toInt(), query.value(1).toInt(), query.value(2).toByteArray(),
                    query.value(3).toDateTime()});
    return out;
}

QList<QDomElement> boxesWithClass(const QDomDocument &document, int classId)
{
    QList<QDomElement> boxes;
    const QDomNodeList objects = document.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.size(); ++i) {
        const QDomElement object = objects.at(i).toElement();
        bool ok = false;
        if (object.firstChildElement(QStringLiteral("name")).text().toInt(&ok) == classId && ok)
            boxes.append(object);
    }
    return boxes;
}

bool moveOrRemoveBoxes(const QSqlDatabase &db, int projectId, int classId, std::optional<int> moveTo,
                       QString *error)
{
    const auto annotations = annotationsOf(db, projectId, error);
    if (!annotations)
        return false;
    for (const StoredAnnotation &annotation : *annotations) {
        QDomDocument document;
        if (!document.setContent(annotation.xml))
            continue;
        const QList<QDomElement> boxes = boxesWithClass(document, classId);
        if (boxes.isEmpty())
            continue;
        if (moveTo
            && !run(db, QStringLiteral("UPDATE Classes SET Kept = 1 WHERE ProjectID = ? AND ClassID = ?"),
                    {projectId, *moveTo}, error))
            return false;
        for (QDomElement box : boxes) {
            if (!moveTo) {
                box.parentNode().removeChild(box);
                continue;
            }
            QDomElement name = box.firstChildElement(QStringLiteral("name"));
            name.firstChild().setNodeValue(QString::number(*moveTo));
        }
        if (!run(db, QStringLiteral("UPDATE Annotations SET AnnotationXML = ?, UpdateDate = ? "
                                    "WHERE AnnotationID = ?"),
                 {document.toString(), QDateTime::currentDateTime().toString(Qt::ISODate),
                  annotation.annotationId}, error))
            return false;
    }
    return true;
}

// The project that holds the annotations made with a pack, created when there is none
std::optional<int> projectOfPack(const QSqlDatabase &db, const Packs &packs, const QString &packId,
                                 QString *error)
{
    if (packs.chosen)
        return packs.chosen;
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
            QSqlQuery add(db);
            add.prepare(QStringLiteral("INSERT OR IGNORE INTO Classes (ProjectID, ClassID, Name) VALUES (?, ?, ?)"));
            add.addBindValue(*projectId);
            add.addBindValue(number);
            add.addBindValue(numberName(number));
            if (!run(add, error))
                return false;
            // A number the project did not know is the model's own: the box came with it
            if (add.numRowsAffected() > 0 && !row.packId.isEmpty()
                && !run(db, QStringLiteral("INSERT OR IGNORE INTO ModelClassMap (ProjectID, PackID, ModelClass, ClassID) "
                                           "VALUES (?, ?, ?, ?)"),
                        {*projectId, row.packId, number, number}, error))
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

// Columns after Deleted: whether a model class stands for the class, and whether the model's
// class of the same number is another one
const QString linkColumns = QStringLiteral(
    "EXISTS (SELECT 1 FROM ModelClassMap m WHERE m.ProjectID = c.ProjectID AND m.ClassID = c.ClassID), "
    "EXISTS (SELECT 1 FROM ModelClassMap m JOIN Projects p ON p.ProjectID = m.ProjectID "
    "WHERE m.ProjectID = c.ProjectID AND m.PackID = p.OriginPackID "
    "AND (m.ClassID = c.ClassID) <> (m.ModelClass = c.ClassID)) "
    "AND NOT EXISTS (SELECT 1 FROM ModelClassMap m JOIN Projects p ON p.ProjectID = m.ProjectID "
    "WHERE m.ProjectID = c.ProjectID AND m.PackID = p.OriginPackID "
    "AND m.ClassID = c.ClassID AND m.ModelClass = c.ClassID), "
    "AddedByPack, Kept");

Class classOfRow(const QSqlQuery &query)
{
    return {query.value(0).toInt(), query.value(1).toString(), query.value(2).toBool(),
            query.value(3).toBool(), query.value(4).toBool(), query.value(5).toBool(),
            query.value(6).toBool(), query.value(7).toString(), query.value(8).toBool()};
}

} // namespace

namespace {

// What was sent of a photo is kept per project: each has its own boxes to send. The rows are in
// a table of their own, so that an older app keeps working with SendHistory. A photo the new
// table does not know, among them one an older app recorded since, is copied with the project of
// its annotation, 0 without one
bool sendHistoryPerProject(const QSqlDatabase &db, QString *error)
{
    if (!db.tables().contains(QStringLiteral("SendHistory")))
        return true;
    const QString columns = QStringLiteral("FileID, FileHash, SendFileName, SendFileDate, SendFileStatus, "
                                           "SendFileComment, SendAnnotationDate, SendAnnotationStatus, "
                                           "SendAnnotationComment");
    return run(db, QStringLiteral("CREATE TABLE IF NOT EXISTS ProjectSendHistory ("
                                  "SendID INTEGER PRIMARY KEY AUTOINCREMENT, "
                                  "FileID INTEGER NOT NULL, FileHash TEXT NOT NULL, SendFileName TEXT, "
                                  "SendFileDate DATETIME, SendFileStatus INTEGER, SendFileComment TEXT, "
                                  "SendAnnotationDate DATETIME, SendAnnotationStatus INTEGER, "
                                  "SendAnnotationComment TEXT, ProjectID INTEGER NOT NULL DEFAULT 0, "
                                  "UNIQUE (FileHash, ProjectID), "
                                  "FOREIGN KEY (FileID) REFERENCES Files(FileID), "
                                  "FOREIGN KEY (SendFileStatus) REFERENCES SendStatus(StatusID), "
                                  "FOREIGN KEY (SendAnnotationStatus) REFERENCES SendStatus(StatusID))"),
               {}, error)
           // Which photos are not sent is asked photo by photo
           && run(db, QStringLiteral("CREATE INDEX IF NOT EXISTS ProjectSendHistoryOfFile "
                                     "ON ProjectSendHistory (FileID)"), {}, error)
           && run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectSendHistory (%1, ProjectID) SELECT %1, "
                                     "IFNULL((SELECT MIN(ProjectID) FROM Annotations "
                                     "WHERE Annotations.FileID = SendHistory.FileID), 0) FROM SendHistory "
                                     "WHERE FileHash NOT IN (SELECT FileHash FROM ProjectSendHistory)")
                          .arg(columns),
                  {}, error);
}

// What can be sent is found by these rows, so each photo needs one in every project it is in. A new
// row has nothing sent: a project has its own place to send to. The project of a model pack takes
// what was sent of its photo before the photo had a project
// With `fileId`, for that photo alone
bool rowsForPhotosInProjects(const QSqlDatabase &db, QString *error, std::optional<int> fileId = std::nullopt)
{
    if (!db.tables().contains(QStringLiteral("ProjectSendHistory")))
        return true;
    // Both are numbers from here, so they go into the text
    const QString ofRow = fileId ? QStringLiteral(" AND ProjectSendHistory.FileID = %1").arg(*fileId) : QString();
    const QString ofPhoto = fileId ? QStringLiteral("WHERE p.FileID = %1 ").arg(*fileId) : QString();
    return run(db, QStringLiteral(
                   "UPDATE OR IGNORE ProjectSendHistory SET ProjectID = (SELECT p.ProjectID FROM ProjectPhotos p "
                   "WHERE p.FileID = ProjectSendHistory.FileID) WHERE ProjectID = 0 "
                   "AND (SELECT COUNT(*) FROM ProjectPhotos p WHERE p.FileID = ProjectSendHistory.FileID) = 1 "
                   "AND EXISTS (SELECT 1 FROM ProjectPhotos p JOIN Projects o ON o.ProjectID = p.ProjectID "
                   "WHERE p.FileID = ProjectSendHistory.FileID AND o.OriginPackID IS NOT NULL)%1").arg(ofRow),
               {}, error)
           && run(db, QStringLiteral(
                      "INSERT OR IGNORE INTO ProjectSendHistory (FileID, FileHash, SendFileName, ProjectID) "
                      "SELECT h.FileID, h.FileHash, h.SendFileName, p.ProjectID FROM ProjectPhotos p "
                      "JOIN ProjectSendHistory h ON h.FileID = p.FileID %1GROUP BY h.FileHash, p.ProjectID")
                      .arg(ofPhoto),
                  {}, error);
}

// The project of the bundled model becomes the person's first one, with a name of its own. It is
// made and named once, on the way to this version, and again only when no project is left
bool ensureFirstProject(const QSqlDatabase &db, const Packs &packs, bool arriving, QString *error)
{
    if (packs.firstProjectName.isEmpty())
        return true;
    // Without a bundled model no project is the first by right: one is made when there is none
    if (!arriving || packs.bundledId.isEmpty()) {
        const auto any = firstValue(db, QStringLiteral("SELECT ProjectID FROM Projects LIMIT 1"), {}, error);
        if (!any)
            return false;
        if (any->isValid())
            return true;
    }
    const auto projectId = projectOfPack(db, packs, packs.bundledId.isEmpty() ? noPack : packs.bundledId, error);
    if (!projectId)
        return false;
    QStringList taken;
    const QList<Project> others = projects(db);
    for (const Project &project : others) {
        if (project.id != *projectId)
            taken.append(project.name);
    }
    QString name = packs.firstProjectName;
    for (int number = 2; std::any_of(taken.cbegin(), taken.cend(),
                                     [&name](const QString &other) { return sameName(other, name); });
         ++number)
        name = QStringLiteral("%1 %2").arg(packs.firstProjectName).arg(number);
    return run(db, QStringLiteral("UPDATE Projects SET Name = ? WHERE ProjectID = ?"), {name, *projectId}, error);
}

} // namespace

QString backupPath(const QString &backupDir)
{
    return QDir(backupDir).filePath(QStringLiteral("before_schema_%1.db").arg(schemaVersion));
}

bool isOutOfSpace(const QString &error, qint64 freeBytes, qint64 databaseBytes)
{
    // Room for SQLite's journal beside the copy of a small database
    constexpr qint64 spareBytes = 16 * 1024 * 1024;
    return error.contains(QStringLiteral("disk is full"), Qt::CaseInsensitive)
           || (freeBytes >= 0 && freeBytes < databaseBytes + spareBytes);
}

constexpr int sweptReturnedVersion = 5;

// Schema 4 marked as deleted by the person (1) every class "Delete unused" swept away, so that
// its model could not bring it back. Those of a model with no box become the model's to return (2)
static bool returnSweptModelClasses(const QSqlDatabase &db, QString *error)
{
    QList<std::pair<int, int>> swept;
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral(
            "SELECT ProjectID, ClassID FROM Classes c WHERE Deleted = 1 AND EXISTS "
            "(SELECT 1 FROM ModelClassMap m WHERE m.ProjectID = c.ProjectID AND m.ClassID = c.ClassID)"))) {
        *error = query.lastError().text();
        return false;
    }
    while (query.next())
        swept.append({query.value(0).toInt(), query.value(1).toInt()});
    query.finish();
    QHash<int, QHash<int, BoxCount>> counts;
    for (const auto &[project, number] : std::as_const(swept)) {
        if (!counts.contains(project))
            counts.insert(project, boxCounts(db, project));
        if (counts[project].value(number).boxes == 0
            && !run(db, QStringLiteral("UPDATE Classes SET Deleted = 2 WHERE ProjectID = ? AND ClassID = ?"),
                    {project, number}, error))
            return false;
    }
    return true;
}

bool migrate(QSqlDatabase db, const Packs &given, const QString &backupDir, QString *error)
{
    // Every annotation goes to the project of its own pack, whatever project is open
    Packs packs = given;
    packs.chosen.reset();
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
    const bool arriving = version->toInt() < firstOnlyProjectsVersion;
    const bool done = createTables(db, error) && adoptBuiltInPack(db, packs, error)
                      && assignAnnotations(db, packs, error) && sendHistoryPerProject(db, error)
                      && ensureFirstProject(db, packs, arriving, error)
                      && rowsForPhotosInProjects(db, error) && refreshClasses(db, packs, error)
                      && (version->toInt() >= sweptReturnedVersion || returnSweptModelClasses(db, error))
                      && run(db, QStringLiteral("PRAGMA user_version = %1").arg(schemaVersion), {}, error);
    if (done && db.commit())
        return true;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

bool isCurrent(QSqlDatabase db)
{
    QString ignored;
    const auto version = firstValue(db, QStringLiteral("PRAGMA user_version"), {}, &ignored);
    return version && version->toInt() >= schemaVersion;
}

bool sameName(const QString &first, const QString &second)
{
    return ClassName::same(first, second);
}

std::optional<int> classOfModel(QSqlDatabase db, int projectId, const QString &packId, int modelClass,
                                const QMap<int, QString> &modelNames,
                                const QMap<int, QString> &displayNames, QString *error, bool markAdded)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    QSqlQuery link(db);
    link.prepare(QStringLiteral("SELECT ClassID, ModelName FROM ModelClassMap "
                                "WHERE ProjectID = ? AND PackID = ? AND ModelClass = ?"));
    link.addBindValue(projectId);
    link.addBindValue(packId);
    link.addBindValue(modelClass);
    if (!run(link, error))
        return std::nullopt;
    std::optional<int> linked;
    QString linkedName;
    if (link.next()) {
        linked = link.value(0).toInt();
        linkedName = link.value(1).toString();
    }
    link.finish();

    const QString modelName = modelNames.value(modelClass);
    const bool holds = linked && (linkedName.isEmpty() || modelName.isEmpty() || sameName(linkedName, modelName));
    const auto classId = holds ? linked
                               : classForModel(db, projectId, packId, modelClass, modelNames, displayNames,
                                               markAdded ? packId : QString(), error);
    if (!classId)
        return std::nullopt;

    // A class so far known by its number only takes the name
    const QString newName = displayNames.value(modelClass, modelName);
    if (!newName.isEmpty()
        && !run(db, QStringLiteral("UPDATE Classes SET Name = ?, Verified = 1 "
                                   "WHERE ProjectID = ? AND ClassID = ? AND Verified = 0 AND Name = ?"),
                {newName, projectId, *classId, numberName(*classId)}, error))
        return std::nullopt;

    const bool unchanged = linked == classId && (modelName.isEmpty() || linkedName == modelName);
    // An empty name must not reach the database as NULL
    if (!unchanged
        && !run(db, QStringLiteral("INSERT OR REPLACE INTO ModelClassMap (ProjectID, PackID, ModelClass, ClassID, "
                                   "ModelName) VALUES (?, ?, ?, ?, IFNULL(?, ''))"),
                {projectId, packId, modelClass, *classId, modelName}, error))
        return std::nullopt;
    return classId;
}

UnusedClasses unusedModelClasses(QSqlDatabase db, int projectId)
{
    QList<int> candidates;
    const QList<Class> known = classes(db, projectId);
    for (const Class &projectClass : known) {
        // Renaming a class makes it the person's, and so does asking for it or moving boxes there
        if (projectClass.verified && !projectClass.addedByPack.isEmpty() && !projectClass.kept)
            candidates.append(projectClass.id);
    }
    UnusedClasses unused;
    QString ignored;
    const auto annotations = annotationsOf(db, projectId, &ignored);
    if (candidates.isEmpty() || !annotations)
        return unused;

    QHash<int, int> modelBoxes;
    QSet<int> used;
    for (const StoredAnnotation &annotation : *annotations) {
        QDomDocument document;
        if (!document.setContent(annotation.xml))
            continue;
        for (const int number : std::as_const(candidates)) {
            const QList<QDomElement> boxes = boxesWithClass(document, number);
            for (const QDomElement &box : boxes) {
                // A person's box is certain; so is one whose confidence was never written
                bool ok = false;
                const double confidence = box.firstChildElement(QStringLiteral("confidence")).text().toDouble(&ok);
                if (ok && confidence < DetectionMerge::personConfidence)
                    ++modelBoxes[number];
                else
                    used.insert(number);
            }
        }
    }
    for (const int number : std::as_const(candidates)) {
        if (!used.contains(number)) {
            unused.ids.append(number);
            unused.boxes += modelBoxes.value(number);
        }
    }
    return unused;
}

bool deleteUnusedModelClasses(QSqlDatabase db, int projectId, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    const UnusedClasses unused = unusedModelClasses(db, projectId);
    if (!db.transaction()) {
        *error = db.lastError().text();
        return false;
    }
    bool done = true;
    for (const int number : unused.ids) {
        done = moveOrRemoveBoxes(db, projectId, number, std::nullopt, error)
               && run(db, QStringLiteral("UPDATE Classes SET Deleted = 2 WHERE ProjectID = ? AND ClassID = ?"),
                      {projectId, number}, error);
        if (!done)
            break;
    }
    if (done && db.commit())
        return true;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

// The condition on Projects p for the project a pack works in; a number of our own is safe in it
static QString projectOfPackCondition(std::optional<int> chosen)
{
    return chosen ? QStringLiteral("p.ProjectID = %1").arg(*chosen) : QStringLiteral("p.OriginPackID = :pack");
}

static bool execForPack(QSqlQuery &query, const QString &sql, const QString &packId)
{
    if (!query.prepare(sql))
        return false;
    // Each place a statement names the pack
    query.bindValue(QStringLiteral(":pack"), packId);
    return query.exec();
}

QHash<int, int> modelClassesOfPack(QSqlDatabase db, const QString &packId, std::optional<int> chosen)
{
    QHash<int, int> models;
    QSqlQuery query(db);
    const QString sql = QStringLiteral(
        "SELECT c.ClassID, (SELECT m.ModelClass FROM ModelClassMap m WHERE m.ProjectID = c.ProjectID "
        "AND m.PackID = :pack AND m.ClassID = c.ClassID ORDER BY m.ModelClass <> c.ClassID LIMIT 1) "
        "FROM Classes c JOIN Projects p ON p.ProjectID = c.ProjectID WHERE %1").arg(projectOfPackCondition(chosen));
    if (!execForPack(query, sql, packId))
        return models;
    while (query.next()) {
        const int classId = query.value(0).toInt();
        const int modelClass = query.value(1).isNull() ? -1 : query.value(1).toInt();
        if (modelClass != classId)
            models.insert(classId, modelClass);
    }
    return models;
}

QList<int> numbersOnlyOfModel(QSqlDatabase db, const QString &packId, std::optional<int> chosen)
{
    QList<int> numbers;
    QSqlQuery query(db);
    const QString sql = QStringLiteral(
        "SELECT m.ModelClass FROM ModelClassMap m JOIN Projects p ON p.ProjectID = m.ProjectID "
        "WHERE %1 AND m.PackID = :pack AND m.ClassID <> m.ModelClass AND NOT EXISTS "
        "(SELECT 1 FROM Classes c WHERE c.ProjectID = m.ProjectID AND c.ClassID = m.ModelClass)")
                            .arg(projectOfPackCondition(chosen));
    if (!execForPack(query, sql, packId))
        return numbers;
    while (query.next())
        numbers.append(query.value(0).toInt());
    return numbers;
}

QMap<int, QString> shownNames(const QMap<int, QString> &packNames, const QList<Class> &projectClasses,
                              const QList<int> &modelOnly)
{
    QMap<int, QString> names = packNames;
    for (const int number : modelOnly)
        names.remove(number);
    for (const Class &projectClass : projectClasses) {
        if (projectClass.deleted)
            names.remove(projectClass.id);
        // Where the number is the model's own, a newer name from its pack or server is shown
        else if (!isNumberOnly(projectClass)
                 && (!projectClass.verified || projectClass.relocated || !names.contains(projectClass.id)))
            names.insert(projectClass.id, projectClass.name);
    }
    return names;
}

QStringList extraModelsOfPack(QSqlDatabase db, const QString &packId, std::optional<int> chosen)
{
    QStringList packs;
    QSqlQuery query(db);
    const QString sql = QStringLiteral(
        "SELECT m.PackID FROM ProjectModels m JOIN Projects p ON p.ProjectID = m.ProjectID "
        "WHERE %1 AND m.PackID <> :pack AND m.Enabled = 1 AND m.Ticked = %2 ORDER BY m.Position, m.PackID")
                            .arg(projectOfPackCondition(chosen), QString::number(ModelTick::on));
    // Fails only where the projects could not be made: then there is no other model
    if (!execForPack(query, sql, packId))
        return packs;
    while (query.next())
        packs.append(query.value(0).toString());
    return packs;
}

std::optional<int> projectClassOfModel(QSqlDatabase db, const QString &packId, int modelClass,
                                       std::optional<int> chosen)
{
    // Holds the classes whose number is not their model class
    const QHash<int, int> differing = modelClassesOfPack(db, packId, chosen);
    for (auto it = differing.cbegin(); it != differing.cend(); ++it) {
        if (it.value() == modelClass)
            return it.key();
    }
    if (differing.contains(modelClass))
        return std::nullopt;
    if (chosen) {
        const auto known = classesOfPack(db, packId, chosen);
        const bool there = std::any_of(known.cbegin(), known.cend(), [modelClass](const Class &projectClass) {
            return projectClass.id == modelClass && !projectClass.deleted;
        });
        if (!there)
            return std::nullopt;
    }
    return modelClass;
}

QStringList modelsOfProject(QSqlDatabase db, int projectId)
{
    QStringList packs;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT PackID FROM ProjectModels WHERE ProjectID = ? AND Enabled = 1 "
                                 "ORDER BY Position, PackID"));
    query.addBindValue(projectId);
    if (!query.exec())
        return packs;
    while (query.next())
        packs.append(query.value(0).toString());
    return packs;
}

QStringList tickedModelsOfProject(QSqlDatabase db, int projectId)
{
    QStringList packs;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT PackID FROM ProjectModels WHERE ProjectID = ? AND Enabled = 1 "
                                 "AND Ticked = ? ORDER BY Position, PackID"));
    query.addBindValue(projectId);
    query.addBindValue(ModelTick::on);
    if (!query.exec())
        return packs;
    while (query.next())
        packs.append(query.value(0).toString());
    return packs;
}

bool setModelTicked(QSqlDatabase db, int projectId, const QString &packId, bool ticked, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    return run(db, QStringLiteral("UPDATE ProjectModels SET Ticked = ? WHERE ProjectID = ? AND PackID = ?"),
               {ticked ? ModelTick::on : ModelTick::off, projectId, packId}, error);
}

bool switchOffByCloud(QSqlDatabase db, int projectId, const QString &packId, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    return run(db, QStringLiteral("UPDATE ProjectModels SET Ticked = ? WHERE ProjectID = ? AND PackID = ? "
                                  "AND Ticked = ?"),
               {ModelTick::offByCloud, projectId, packId, ModelTick::on}, error);
}

bool settleSwitchedOff(QSqlDatabase db, int projectId, bool tickedAgain, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    return run(db, QStringLiteral("UPDATE ProjectModels SET Ticked = ? WHERE ProjectID = ? AND Ticked = ?"),
               {tickedAgain ? ModelTick::on : ModelTick::off, projectId, ModelTick::offByCloud}, error);
}

bool setExtraModel(QSqlDatabase db, int projectId, const QString &packId, bool used, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    return run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectModels (ProjectID, PackID, Position) VALUES (?, ?, "
                                  "(SELECT IFNULL(MAX(Position) + 1, 0) FROM ProjectModels WHERE ProjectID = ?))"),
               {projectId, packId, projectId}, error)
           && run(db, QStringLiteral("UPDATE ProjectModels SET Ticked = CASE WHEN Enabled = 0 THEN 1 ELSE Ticked END, "
                                 "Enabled = ? WHERE ProjectID = ? AND PackID = ?"),
                  {used ? 1 : 0, projectId, packId}, error);
}

// The classes a person made that the model's classes are linked to
std::optional<QSet<QString>> joinedClasses(const QSqlDatabase &db, int projectId, const QString &packId, QString *error)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT c.ClassID, c.Name FROM Classes c JOIN ModelClassMap m "
                                 "ON m.ProjectID = c.ProjectID AND m.ClassID = c.ClassID "
                                 "WHERE c.ProjectID = ? AND m.PackID = ? AND c.Verified = 0 AND c.Deleted <> 1"));
    query.addBindValue(projectId);
    query.addBindValue(packId);
    if (!run(query, error))
        return std::nullopt;
    QSet<QString> names;
    while (query.next()) {
        if (query.value(1).toString() != numberName(query.value(0).toInt()))
            names.insert(query.value(1).toString());
    }
    return names;
}

std::optional<QList<int>> classesLeavingWithModel(QSqlDatabase db, int projectId, const QString &packId,
                                                  QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    const QHash<int, BoxCount> counts = boxCounts(db, projectId);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "SELECT ClassID FROM Classes c WHERE ProjectID = ? AND Deleted = 0 AND Verified = 1 AND Kept = 0 "
        "AND EXISTS (SELECT 1 FROM ModelClassMap m WHERE m.ProjectID = c.ProjectID AND m.ClassID = c.ClassID "
        "AND m.PackID = ?) "
        "AND NOT EXISTS (SELECT 1 FROM ModelClassMap m JOIN ProjectModels u ON u.ProjectID = m.ProjectID "
        "AND u.PackID = m.PackID WHERE m.ProjectID = c.ProjectID AND m.ClassID = c.ClassID AND u.Enabled = 1 "
        "AND u.PackID <> ?)"));
    query.addBindValue(projectId);
    query.addBindValue(packId);
    query.addBindValue(packId);
    if (!run(query, error))
        return std::nullopt;
    QList<int> leaving;
    while (query.next()) {
        if (counts.value(query.value(0).toInt()).boxes == 0)
            leaving.append(query.value(0).toInt());
    }
    return leaving;
}

bool useModel(QSqlDatabase db, const Packs &packs, int projectId, const QString &packId, bool used,
              QStringList *joined, QString *error)
{
    // Deleted says who took a class away: a person (1), who alone brings it back, or the model
    // leaving the project (2)
    QString ignored;
    if (!error)
        error = &ignored;
    if (!db.transaction()) {
        *error = db.lastError().text();
        return false;
    }
    bool done = setExtraModel(db, projectId, packId, used, error);
    if (done && used) {
        const auto before = joinedClasses(db, projectId, packId, error);
        done = before && addPackClasses(db, packs, projectId, packId, error)
               && run(db, QStringLiteral("UPDATE Classes SET Deleted = 0 WHERE ProjectID = ? AND Deleted = 2 "
                                         "AND ClassID IN (SELECT ClassID FROM ModelClassMap "
                                         "WHERE ProjectID = ? AND PackID = ?)"),
                      {projectId, projectId, packId}, error);
        const auto after = done ? joinedClasses(db, projectId, packId, error) : std::nullopt;
        done = done && after;
        if (done && joined) {
            *joined = QStringList(after->cbegin(), after->cend());
            for (const QString &name : *before)
                joined->removeAll(name);
            joined->sort();
        }
    } else if (done) {
        const auto unused = classesLeavingWithModel(db, projectId, packId, error);
        done = unused.has_value();
        for (const int classId : unused.value_or(QList<int>())) {
            done = done && run(db, QStringLiteral("UPDATE Classes SET Deleted = 2 WHERE ProjectID = ? AND ClassID = ?"),
                               {projectId, classId}, error);
        }
    }
    if (done && db.commit())
        return true;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

std::optional<int> createProject(QSqlDatabase db, const QString &name, std::optional<int> classesFrom,
                                 QString *error, const QStringList &classNames)
{
    QString ignored;
    if (!error)
        error = &ignored;
    if (ClassName::tidied(name).isEmpty()) {
        *error = QStringLiteral("a project needs a name");
        return std::nullopt;
    }
    if (!db.transaction()) {
        *error = db.lastError().text();
        return std::nullopt;
    }
    QSqlQuery insert(db);
    insert.prepare(QStringLiteral("INSERT INTO Projects (Name, CreatedAt) VALUES (?, ?)"));
    insert.addBindValue(ClassName::tidied(name));
    insert.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    bool done = run(insert, error);
    const int projectId = done ? insert.lastInsertId().toInt() : 0;
    insert.finish();
    if (done && classesFrom) {
        done = run(db, QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name, Hidden, Verified) "
                                      "SELECT ?, ClassID, Name, Hidden, Verified FROM Classes "
                                      "WHERE ProjectID = ? AND Deleted = 0"),
                   {projectId, *classesFrom}, error)
               && run(db, QStringLiteral("UPDATE Projects SET NextClassID = "
                                         "(SELECT IFNULL(MAX(ClassID) + 1, 0) FROM Classes WHERE ProjectID = ?) "
                                         "WHERE ProjectID = ?"),
                      {projectId, projectId}, error);
    }
    for (const QString &typed : classNames) {
        if (!done)
            break;
        if (ClassName::tidied(typed).isEmpty())
            continue;
        error->clear();
        if (findClass(db, projectId, typed, error))
            continue;
        const auto next = error->isEmpty() ? freeNumber(db, projectId, error) : std::nullopt;
        done = next
               && run(db, QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name) VALUES (?, ?, ?)"),
                      {projectId, *next, ClassName::tidied(typed)}, error)
               && run(db, QStringLiteral("UPDATE Projects SET NextClassID = ? WHERE ProjectID = ?"),
                      {*next + 1, projectId}, error);
    }
    if (done && db.commit())
        return projectId;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return std::nullopt;
}

QList<Project> projects(QSqlDatabase db)
{
    QList<Project> out;
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT ProjectID, Name, OriginPackID, Description FROM Projects ORDER BY ProjectID")))
        return out;
    while (query.next()) {
        out.append({query.value(0).toInt(), query.value(1).toString(),
                    query.value(2).isNull() ? QString() : query.value(2).toString(), query.value(3).toString()});
    }
    return out;
}

bool updateProject(QSqlDatabase db, int projectId, const QString &name, const QString &description, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    if (ClassName::tidied(name).isEmpty()) {
        *error = QStringLiteral("a project needs a name");
        return false;
    }
    return run(db, QStringLiteral("UPDATE Projects SET Name = ?, Description = ? WHERE ProjectID = ?"),
               {ClassName::tidied(name), description.trimmed(), projectId}, error);
}

// Two boxes are one when they have the class and the place; empty for a box without a place
static QString boxKey(const QDomElement &object)
{
    const QDomElement place = object.firstChildElement(QStringLiteral("bndbox"));
    if (place.isNull())
        return QString();
    QString key = object.firstChildElement(QStringLiteral("name")).text();
    for (QDomElement side = place.firstChildElement(); !side.isNull(); side = side.nextSiblingElement())
        key += QLatin1Char(' ') + side.tagName() + QLatin1Char('=') + side.text();
    return key;
}

// How much two boxes cover the same place: the shared area over the whole area of the two
static double overlapOf(const QDomElement &first, const QDomElement &second)
{
    const auto rectOf = [](const QDomElement &object) {
        const QDomElement place = object.firstChildElement(QStringLiteral("bndbox"));
        const auto side = [&place](const char *name) {
            return place.firstChildElement(QLatin1String(name)).text().toDouble();
        };
        return QRectF(QPointF(side("xmin"), side("ymin")), QPointF(side("xmax"), side("ymax")));
    };
    const QRectF one = rectOf(first);
    const QRectF other = rectOf(second);
    const QRectF shared = one.intersected(other);
    const double common = shared.width() * shared.height();
    const double whole = one.width() * one.height() + other.width() * other.height() - common;
    return whole > 0 ? common / whole : 0;
}

struct VersionedBoxes {
    const QDomDocument &document;
    QDateTime updated;
};

static QString idOf(const QDomElement &object)
{
    return object.firstChildElement(QStringLiteral("id")).text();
}

// Boxes that arrive in a project may be older than its last send of the photo, so the date does not
// tell that they are not sent there: the send row does
static bool boxesAreNotSent(const QSqlDatabase &db, int fileId, int projectId, QString *error)
{
    return !db.tables().contains(QStringLiteral("ProjectSendHistory"))
           || run(db, QStringLiteral("UPDATE ProjectSendHistory SET SendAnnotationStatus = NULL, "
                                     "SendAnnotationDate = NULL WHERE FileID = ? AND ProjectID = ?"),
                  {fileId, projectId}, error);
}

// The boxes of one annotation of a photo join another of the same photo in another project. A box
// both have stays once, the one changed later: known by its id, or for a box without one, by
// covering nearly the place of one of its class. Counts
// those that differed in "joined"
static bool joinBoxes(const QSqlDatabase &db, const VersionedBoxes &from, const StoredAnnotation &into,
                      int projectId, int *joined, QString *error)
{
    // Low, since only boxes without an id are matched by place, one to one, the closest first
    constexpr double sameObjectOverlap = 0.4;
    constexpr double knownById = 2; // above any overlap, so these pair first
    QDomDocument document;
    if (!document.setContent(into.xml)) {
        *error = QStringLiteral("an annotation cannot be read");
        return false;
    }
    const auto boxesOf = [](const QDomDocument &of) {
        QList<QDomElement> boxes;
        const QDomNodeList objects = of.elementsByTagName(QStringLiteral("object"));
        for (int i = 0; i < objects.size(); ++i)
            boxes.append(objects.at(i).toElement());
        return boxes;
    };
    const QList<QDomElement> incoming = boxesOf(from.document);
    const QList<QDomElement> own = boxesOf(document);
    QSet<int> placed;
    QSet<int> matched;
    for (int i = 0; i < incoming.size(); ++i) {
        const QString key = boxKey(incoming.at(i));
        for (int j = 0; !key.isEmpty() && j < own.size(); ++j) {
            if (!matched.contains(j) && boxKey(own.at(j)) == key) {
                placed.insert(i);
                matched.insert(j);
                break;
            }
        }
    }

    struct Pair {
        double overlap;
        int incoming;
        int own;
    };
    QList<Pair> pairs;
    const auto className = [](const QDomElement &object) {
        return object.firstChildElement(QStringLiteral("name")).text();
    };
    for (int i = 0; i < incoming.size(); ++i) {
        for (int j = 0; j < own.size(); ++j) {
            if (placed.contains(i) || matched.contains(j))
                continue;
            const QString id = idOf(incoming.at(i));
            const QString other = idOf(own.at(j));
            if (!id.isEmpty() && !other.isEmpty()) {
                if (id == other)
                    pairs.append({knownById, i, j});
                continue;
            }
            if (className(incoming.at(i)) != className(own.at(j)))
                continue;
            const double overlap = overlapOf(incoming.at(i), own.at(j));
            if (overlap >= sameObjectOverlap)
                pairs.append({overlap, i, j});
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(),
                     [](const Pair &a, const Pair &b) { return a.overlap > b.overlap; });
    const bool incomingLater = from.updated > into.updated;
    int twice = 0;
    bool changed = false;
    for (const Pair &pair : std::as_const(pairs)) {
        if (placed.contains(pair.incoming) || matched.contains(pair.own))
            continue;
        placed.insert(pair.incoming);
        matched.insert(pair.own);
        ++twice;
        if (incomingLater) {
            changed = true;
            document.documentElement().replaceChild(document.importNode(incoming.at(pair.incoming), true),
                                                    own.at(pair.own));
        }
    }
    for (int i = 0; i < incoming.size(); ++i) {
        if (!placed.contains(i)) {
            changed = true;
            document.documentElement().appendChild(document.importNode(incoming.at(i), true));
        }
    }
    // The version left out is kept with the project that stays; the one replaced is, by the database
    if (twice > 0 && !incomingLater
        && !run(db, QStringLiteral("INSERT INTO ReplacedBoxes (FileID, ProjectID, AnnotationXML, ReplacedAt) "
                                   "VALUES (?, ?, ?, datetime('now'))"),
                {into.fileId, projectId, from.document.toString()}, error))
        return false;
    if (joined)
        *joined += twice;
    // An annotation that stays as it was is not rewritten: the photo would be sent again for nothing
    if (!changed)
        return true;
    // Dated by the edits it carries, not by the joining: a later edit elsewhere must still win
    QDateTime edited = incomingLater ? from.updated : into.updated;
    if (!edited.isValid())
        edited = QDateTime::currentDateTime();
    if (!run(db, QStringLiteral("UPDATE Annotations SET AnnotationXML = ?, UpdateDate = ? WHERE AnnotationID = ?"),
             {document.toString(), edited.toString(Qt::ISODate), into.annotationId}, error))
        return false;
    return boxesAreNotSent(db, into.fileId, projectId, error);
}

// The annotation of the photo in a project; none when it has none there
static std::optional<StoredAnnotation> annotationThere(const QSqlDatabase &db, int projectId, int fileId,
                                                       QString *error)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT AnnotationID, AnnotationXML, UpdateDate FROM Annotations "
                                 "WHERE ProjectID = ? AND FileID = ? "
                                 "ORDER BY AnnotationXML LIKE '%<object>%' DESC"));
    query.addBindValue(projectId);
    query.addBindValue(fileId);
    if (!run(query, error) || !query.next())
        return std::nullopt;
    return StoredAnnotation{query.value(0).toInt(), fileId, query.value(1).toByteArray(),
                            query.value(2).toDateTime()};
}

// The class of the project "to" for every class the boxes use, by name, added where it has none
static std::optional<QHash<int, int>> classesIn(const QSqlDatabase &db, int from, int to,
                                                const QList<StoredAnnotation> &annotations, QString *error)
{
    QSet<int> used;
    for (const StoredAnnotation &annotation : annotations)
        used.unite(classNumbers(annotation.xml));
    const QList<Class> own = classes(db, from);
    QHash<int, int> numbers;
    for (const int number : std::as_const(used)) {
        QString name = numberName(number);
        for (const Class &projectClass : own) {
            if (projectClass.id == number)
                name = projectClass.name;
        }
        const auto there = classNamed(db, to, name, error);
        if (!there)
            return std::nullopt;
        numbers.insert(number, *there);
    }
    return numbers;
}

static void renumber(QDomDocument &document, const QHash<int, int> &numbers)
{
    const QDomNodeList objects = document.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.size(); ++i) {
        QDomElement name = objects.at(i).toElement().firstChildElement(QStringLiteral("name"));
        bool ok = false;
        const int number = name.text().toInt(&ok);
        if (ok && numbers.contains(number))
            name.firstChild().setNodeValue(QString::number(numbers.value(number)));
    }
}

bool copyPhoto(QSqlDatabase db, int fileId, int from, int to, QString *error, int *joined)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    if (from == to) {
        *error = QStringLiteral("the photo is in this project");
        return false;
    }
    auto annotations = annotationsOf(db, from, error);
    if (!annotations)
        return false;
    annotations->removeIf([fileId](const StoredAnnotation &annotation) { return annotation.fileId != fileId; });
    if (!db.transaction()) {
        *error = db.lastError().text();
        return false;
    }
    const auto numbers = classesIn(db, from, to, *annotations, error);
    bool done = numbers.has_value();
    int twice = 0;
    for (const StoredAnnotation &annotation : std::as_const(*annotations)) {
        QDomDocument document;
        if (!done || !document.setContent(annotation.xml))
            continue;
        renumber(document, *numbers);
        const auto there = annotationThere(db, to, fileId, error);
        if (there && there->xml.contains("<object>")) {
            done = joinBoxes(db, {document, annotation.updated}, *there, to, &twice, error);
            continue;
        }
        // An annotation without boxes there gives way to the copy
        done = error->isEmpty()
               && run(db, QStringLiteral("DELETE FROM Annotations WHERE ProjectID = ? AND FileID = ?"),
                      {to, fileId}, error)
               && run(db, QStringLiteral("INSERT INTO Annotations (UserID, FileID, AnnotationName, AnnotationXML, "
                                         "PackID, UpdateDate, ProjectID) SELECT UserID, FileID, AnnotationName, ?, "
                                         "PackID, ?, ? FROM Annotations WHERE AnnotationID = ?"),
                      {document.toString(),
                       (there ? QDateTime::currentDateTime() : annotation.updated).toString(Qt::ISODate), to,
                       annotation.annotationId}, error)
               && (document.elementsByTagName(QStringLiteral("object")).isEmpty()
                   || boxesAreNotSent(db, fileId, to, error));
    }
    done = done && run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) VALUES (?, ?)"),
                       {to, fileId}, error)
           && rowsForPhotosInProjects(db, error, fileId);
    if (done && db.commit()) {
        if (joined)
            *joined = twice;
        return true;
    }
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

QStringList otherProjectsOfPhoto(QSqlDatabase db, int fileId, int projectId)
{
    QStringList names;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT p.Name FROM Projects p JOIN ProjectPhotos f ON f.ProjectID = p.ProjectID "
                                 "WHERE f.FileID = ? AND p.ProjectID <> ? ORDER BY p.ProjectID"));
    query.addBindValue(fileId);
    query.addBindValue(projectId);
    if (!query.exec())
        return names;
    while (query.next())
        names.append(query.value(0).toString());
    return names;
}

bool deleteProject(QSqlDatabase db, int projectId, std::optional<int> moveTo, QString *error,
                   QHash<int, int> *classesThere, int *joined)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    if (moveTo && *moveTo == projectId) {
        *error = QStringLiteral("boxes cannot move to the project being deleted");
        return false;
    }
    const auto annotations = annotationsOf(db, projectId, error);
    if (!annotations)
        return false;
    if (!db.transaction()) {
        *error = db.lastError().text();
        return false;
    }
    bool done = true;
    QHash<int, int> numbers;
    int twice = 0;
    if (moveTo) {
        const auto there = classesIn(db, projectId, *moveTo, *annotations, error);
        done = there.has_value();
        numbers = there.value_or(QHash<int, int>());
    }
    for (const StoredAnnotation &annotation : *annotations) {
        if (!done || !moveTo)
            break;
        QDomDocument document;
        if (!document.setContent(annotation.xml))
            continue;
        renumber(document, numbers);
        const auto there = annotationThere(db, *moveTo, annotation.fileId, error);
        if (there) {
            done = joinBoxes(db, {document, annotation.updated}, *there, *moveTo, &twice, error);
        } else {
            done = error->isEmpty()
                   && run(db, QStringLiteral("UPDATE Annotations SET ProjectID = ?, AnnotationXML = ? "
                                             "WHERE AnnotationID = ?"),
                          {*moveTo, document.toString(), annotation.annotationId}, error)
                   && (document.elementsByTagName(QStringLiteral("object")).isEmpty()
                       || boxesAreNotSent(db, annotation.fileId, *moveTo, error));
        }
    }
    if (done && moveTo)
        done = run(db, QStringLiteral("INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) "
                                      "SELECT ?, FileID FROM ProjectPhotos WHERE ProjectID = ?"),
                   {*moveTo, projectId}, error)
               && rowsForPhotosInProjects(db, error);
    // Deleting the boxes keeps a copy of each, so the copies are cleared after them
    for (const char *table : {"Annotations", "ReplacedBoxes", "Classes", "ProjectModels", "ModelClassMap", "ProjectPhotos",
                              "ProjectSendHistory", "Projects"}) {
        // The send history is made by the migration, only where the app had one
        if (!db.tables().contains(QLatin1String(table)))
            continue;
        done = done && run(db, QStringLiteral("DELETE FROM %1 WHERE ProjectID = ?").arg(QLatin1String(table)),
                           {projectId}, error);
    }
    if (done && db.commit()) {
        if (classesThere)
            *classesThere = numbers;
        if (joined)
            *joined = twice;
        return true;
    }
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

QList<Class> classes(QSqlDatabase db, int projectId)
{
    QList<Class> out;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT ClassID, Name, Hidden, Verified, Deleted, %1 FROM Classes c "
                                 "WHERE ProjectID = ? AND Deleted = 0 ORDER BY ClassID").arg(linkColumns));
    query.addBindValue(projectId);
    if (!query.exec())
        return out;
    while (query.next())
        out.append(classOfRow(query));
    return out;
}

std::optional<int> classNamed(QSqlDatabase db, int projectId, const QString &name, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    if (ClassName::tidied(name).isEmpty()) {
        *error = QStringLiteral("a class needs a name");
        return std::nullopt;
    }
    const auto found = findClass(db, projectId, name, error);
    if (found) {
        if (!run(db, QStringLiteral("UPDATE Classes SET Deleted = 0, Kept = 1 WHERE ProjectID = ? AND ClassID = ?"),
                 {projectId, found->id}, error))
            return std::nullopt;
        return found->id;
    }
    if (!error->isEmpty())
        return std::nullopt;

    // A savepoint, as a copy of boxes asks for a class inside its own transaction
    if (!run(db, QStringLiteral("SAVEPOINT newClass"), {}, error))
        return std::nullopt;
    const auto next = firstValue(db, QStringLiteral("SELECT NextClassID FROM Projects WHERE ProjectID = ?"),
                                 {projectId}, error);
    if (next && !next->isValid())
        *error = QStringLiteral("there is no project %1").arg(projectId);
    const bool done = next && next->isValid()
                      && run(db, QStringLiteral("INSERT INTO Classes (ProjectID, ClassID, Name) VALUES (?, ?, ?)"),
                             {projectId, next->toInt(), ClassName::tidied(name)}, error)
                      && run(db, QStringLiteral("UPDATE Projects SET NextClassID = ? WHERE ProjectID = ?"),
                             {next->toInt() + 1, projectId}, error);
    if (done && run(db, QStringLiteral("RELEASE newClass"), {}, error))
        return next->toInt();
    QString ignoredAfter;
    run(db, QStringLiteral("ROLLBACK TO newClass"), {}, &ignoredAfter);
    run(db, QStringLiteral("RELEASE newClass"), {}, &ignoredAfter);
    return std::nullopt;
}

bool renameClass(QSqlDatabase db, int projectId, int classId, const QString &name, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    if (ClassName::tidied(name).isEmpty()) {
        *error = QStringLiteral("a class needs a name");
        return false;
    }
    if (!hasClass(db, projectId, classId, error))
        return false;
    const auto other = findClass(db, projectId, name, error);
    if (other && !other->deleted && other->id != classId) {
        *error = QStringLiteral("another class has this name");
        return false;
    }
    // A class given another name is no longer the one the pack named
    const auto current = firstValue(db, QStringLiteral("SELECT Name FROM Classes WHERE ProjectID = ? AND ClassID = ?"),
                                    {projectId, classId}, error);
    if (!current || !error->isEmpty())
        return false;
    const QString keepVerified = sameName(current->toString(), name) ? QStringLiteral("Verified")
                                                                     : QStringLiteral("0");
    return run(db, QStringLiteral("UPDATE Classes SET Name = ?, Verified = %1 "
                                  "WHERE ProjectID = ? AND ClassID = ?").arg(keepVerified),
               {ClassName::tidied(name), projectId, classId}, error);
}

BoxCount boxesOfClass(QSqlDatabase db, int projectId, int classId)
{
    return boxCounts(db, projectId).value(classId);
}

QHash<int, BoxCount> boxCounts(QSqlDatabase db, int projectId)
{
    QHash<int, BoxCount> counts;
    QString ignored;
    const auto annotations = annotationsOf(db, projectId, &ignored);
    if (!annotations)
        return counts;
    for (const StoredAnnotation &annotation : *annotations) {
        QDomDocument document;
        if (!document.setContent(annotation.xml))
            continue;
        QSet<int> inThisPhoto;
        const QDomNodeList objects = document.elementsByTagName(QStringLiteral("object"));
        for (int i = 0; i < objects.size(); ++i) {
            bool ok = false;
            const int number = objects.at(i).firstChildElement(QStringLiteral("name")).text().toInt(&ok);
            if (!ok)
                continue;
            ++counts[number].boxes;
            inThisPhoto.insert(number);
        }
        for (const int number : std::as_const(inThisPhoto))
            ++counts[number].photos;
    }
    return counts;
}

bool deleteClass(QSqlDatabase db, int projectId, int classId, std::optional<int> moveTo, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    if (moveTo && *moveTo == classId) {
        *error = QStringLiteral("boxes cannot move to the class being deleted");
        return false;
    }
    if (!hasClass(db, projectId, classId, error) || (moveTo && !hasClass(db, projectId, *moveTo, error)))
        return false;
    if (!db.transaction()) {
        *error = db.lastError().text();
        return false;
    }
    const bool done = moveOrRemoveBoxes(db, projectId, classId, moveTo, error)
                      && run(db, QStringLiteral("UPDATE Classes SET Deleted = 1 WHERE ProjectID = ? AND ClassID = ?"),
                             {projectId, classId}, error);
    if (done && db.commit())
        return true;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return false;
}

QList<Class> classesOfPhoto(QSqlDatabase db, int fileId, const QString &packId, std::optional<int> chosen)
{
    if (chosen) {
        QList<Class> out;
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT ClassID, Name, Hidden, Verified, Deleted, %1 FROM Classes c "
                                     "WHERE ProjectID = ? ORDER BY ClassID").arg(linkColumns));
        query.addBindValue(*chosen);
        if (!query.exec())
            return out;
        while (query.next())
            out.append(classOfRow(query));
        return out;
    }
    QList<Class> out;
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "SELECT ClassID, Name, Hidden, Verified, Deleted, %1 FROM Classes c WHERE ProjectID = IFNULL("
        // The photo's boxes outside the projects of a person
        "(SELECT a.ProjectID FROM Annotations a JOIN Projects p ON p.ProjectID = a.ProjectID "
        "WHERE a.FileID = ? AND p.OriginPackID IS NOT NULL LIMIT 1), "
        "(SELECT ProjectID FROM Projects WHERE OriginPackID = ?)) ORDER BY ClassID").arg(linkColumns));
    query.addBindValue(fileId);
    query.addBindValue(packId.isEmpty() ? noPack : packId);
    // Fails only where the projects could not be made: then there are no classes of a person
    if (!query.exec())
        return out;
    while (query.next())
        out.append(classOfRow(query));
    return out;
}

QList<int> unknownToServer(const QList<int> &boxClasses, const QMap<int, QString> &serverClasses,
                           const QList<Class> &projectClasses)
{
    QSet<int> ofAPerson;
    for (const Class &projectClass : projectClasses) {
        // A number with no name yet is the server's own once the server names it
        const bool mayDiffer = !projectClass.verified || projectClass.relocated || !projectClass.addedByPack.isEmpty();
        if (mayDiffer && !isNumberOnly(projectClass)
            && !ClassName::same(projectClass.name, serverClasses.value(projectClass.id)))
            ofAPerson.insert(projectClass.id);
    }
    QList<int> unknown;
    for (const int number : boxClasses) {
        if ((!serverClasses.contains(number) || ofAPerson.contains(number)) && !unknown.contains(number))
            unknown.append(number);
    }
    return unknown;
}

QHash<int, int> serverNumbers(const QList<int> &boxClasses, const QMap<int, QString> &serverClasses,
                              const QList<Class> &projectClasses, const QHash<int, int> &modelClasses)
{
    const QList<int> unknown = unknownToServer(boxClasses, serverClasses, projectClasses);
    QHash<int, int> numbers;
    for (const int number : boxClasses) {
        const int modelClass = modelClasses.value(number, -1);
        if (modelClass < 0 || !serverClasses.contains(modelClass)) {
            if (!unknown.contains(number))
                numbers.insert(number, number);
            continue;
        }
        // A class a person added or renamed stands for the model's only under the same name
        const auto found = std::find_if(projectClasses.cbegin(), projectClasses.cend(),
                                        [number](const Class &projectClass) { return projectClass.id == number; });
        if (found != projectClasses.cend()
            && (found->verified || ClassName::same(found->name, serverClasses.value(modelClass))))
            numbers.insert(number, modelClass);
    }
    return numbers;
}

QList<Class> classesOfPack(QSqlDatabase db, const QString &packId, std::optional<int> chosen)
{
    // No annotation has this file id, so the pack decides
    return classesOfPhoto(db, -1, packId, chosen);
}

std::optional<int> openProjectOfPack(QSqlDatabase db, const Packs &packs, const QString &packId,
                                     QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    const auto version = firstValue(db, QStringLiteral("PRAGMA user_version"), {}, error);
    if (!version)
        return std::nullopt;
    // Not migrated at the start, or made by a newer app: nothing to change here
    if (version->toInt() != schemaVersion) {
        *error = QStringLiteral("the database has no projects of this app's version");
        return std::nullopt;
    }
    // Puts the annotations saved since the start into their projects
    if (!migrate(db, packs, QString(), error))
        return std::nullopt;
    if (!db.transaction()) {
        *error = db.lastError().text();
        return std::nullopt;
    }
    const QString origin = packId.isEmpty() ? noPack : packId;
    // The pack's classes go in first, so that a new one gets a number after them
    const auto projectId = projectOfPack(db, packs, origin, error);
    // An open project takes the classes of its own models only: a new one stays empty
    const bool brings = !packs.chosen || (projectId && modelsOfProject(db, *projectId).contains(origin));
    const bool done = projectId && (!brings || addPackClasses(db, packs, *projectId, origin, error))
                      && run(db, QStringLiteral("UPDATE Projects SET NextClassID = MAX(NextClassID, "
                                                "(SELECT IFNULL(MAX(ClassID) + 1, 0) FROM Classes WHERE ProjectID = ?)) "
                                                "WHERE ProjectID = ?"),
                             {*projectId, *projectId}, error);
    if (done && db.commit())
        return projectId;
    if (done)
        *error = db.lastError().text();
    db.rollback();
    return std::nullopt;
}

std::optional<int> classNamedForPack(QSqlDatabase db, const Packs &packs, const QString &packId,
                                     const QString &name, QString *error)
{
    QString ignored;
    if (!error)
        error = &ignored;
    error->clear();
    if (ClassName::tidied(name).isEmpty()) {
        *error = QStringLiteral("a class needs a name");
        return std::nullopt;
    }
    const auto projectId = openProjectOfPack(db, packs, packId, error);
    return projectId ? classNamed(db, *projectId, name, error) : std::nullopt;
}

bool isNumberOnly(const Class &projectClass)
{
    return projectClass.name == numberName(projectClass.id);
}

} // namespace ProjectStore
