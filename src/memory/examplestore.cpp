#include "examplestore.h"

#include <algorithm>
#include <cmath>

#include <QFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <QtEndian>

namespace {

// Result codes of SQLite; an extended code keeps the plain one in its low byte
constexpr int sqliteCorrupt = 11;
constexpr int sqliteNotADatabase = 26;
constexpr int sqlitePlainCode = 0xff;

bool isDamage(const QSqlError &error)
{
    const int code = error.nativeErrorCode().toInt() & sqlitePlainCode;
    return code == sqliteCorrupt || code == sqliteNotADatabase;
}

bool run(QSqlQuery &query, const QString &sql, const QVariantList &values, QString *error)
{
    bool ok = query.prepare(sql);
    if (ok) {
        for (const QVariant &value : values)
            query.addBindValue(value);
        ok = query.exec();
    }
    if (!ok)
        *error = query.lastError().text() + QLatin1String(" in: ") + sql;
    return ok;
}

bool run(const QSqlDatabase &db, const QString &sql, const QVariantList &values, QString *error)
{
    QSqlQuery query(db);
    return run(query, sql, values, error);
}

// After the last row: false when it was not the last but one that could not be read
bool readToTheEnd(const QSqlQuery &query, QString *error)
{
    if (!query.lastError().isValid())
        return true;
    *error = query.lastError().text();
    return false;
}

// Little-endian 32-bit floats, so that the file reads the same on every device
QByteArray packed(const Fingerprint &fingerprint)
{
    QByteArray bytes(fingerprint.size() * qsizetype(sizeof(float)), Qt::Uninitialized);
    qToLittleEndian<float>(fingerprint.constData(), fingerprint.size(), bytes.data());
    return bytes;
}

Fingerprint unpacked(const QByteArray &bytes)
{
    Fingerprint fingerprint(bytes.size() / qsizetype(sizeof(float)));
    qFromLittleEndian<float>(bytes.constData(), fingerprint.size(), fingerprint.data());
    return fingerprint;
}

bool sameBox(const QRectF &first, const QRectF &second)
{
    const auto close = [](double a, double b) {
        return std::abs(a - b) <= ExampleStore::sameBoxTolerance;
    };
    return close(first.left(), second.left()) && close(first.top(), second.top())
           && close(first.right(), second.right()) && close(first.bottom(), second.bottom());
}

QRectF rectAt(const QSqlQuery &query, int column)
{
    return QRectF(query.value(column).toDouble(), query.value(column + 1).toDouble(),
                  query.value(column + 2).toDouble(), query.value(column + 3).toDouble());
}

// The example that adds least: one of the two most alike, and of those the one closer to a
// third. Equal ones: the older.
qsizetype mostRedundant(const QList<Fingerprint> &fingerprints)
{
    qsizetype worst = 0;
    std::pair<double, double> worstCloseness{-2, -2};
    for (qsizetype i = 0; i < fingerprints.size(); ++i) {
        std::pair<double, double> closeness{-2, -2}; // to the nearest and to the next one
        for (qsizetype j = 0; j < fingerprints.size(); ++j) {
            if (i == j)
                continue;
            const double value = similarity(fingerprints[i], fingerprints[j]);
            if (value > closeness.first)
                closeness = {value, closeness.first};
            else
                closeness.second = std::max(closeness.second, value);
        }
        if (closeness > worstCloseness) {
            worst = i;
            worstCloseness = closeness;
        }
    }
    return worst;
}

} // namespace

std::optional<Fingerprint> unitLength(const Fingerprint &fingerprint)
{
    double squares = 0;
    for (const float value : fingerprint)
        squares += double(value) * double(value);
    const double length = std::sqrt(squares);
    if (!std::isfinite(length) || length <= 0)
        return std::nullopt;
    Fingerprint unit;
    unit.reserve(fingerprint.size());
    for (const float value : fingerprint)
        unit.append(float(value / length));
    return unit;
}

double similarity(const Fingerprint &first, const Fingerprint &second)
{
    double sum = 0;
    for (qsizetype i = 0; i < std::min(first.size(), second.size()); ++i)
        sum += double(first[i]) * double(second[i]);
    return sum;
}

ExampleStore::ExampleStore()
    : m_connection(QStringLiteral("ExampleStore_") + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

ExampleStore::~ExampleStore()
{
    close();
}

void ExampleStore::close()
{
    if (!m_db.isValid())
        return;
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connection);
}

bool ExampleStore::open(const QString &path, QString *error)
{
    close();
    m_startedOver = false;
    bool damaged = false;
    if (openFile(path, &damaged, error))
        return true;
    close();
    if (!damaged)
        return false;

    const QString aside = path + QStringLiteral(".damaged");
    QFile::remove(aside);
    if (!QFile::rename(path, aside)) {
        *error = QStringLiteral("cannot rename the damaged file %1").arg(path);
        return false;
    }
    // An unfinished change of the damaged file must not be played into the new one
    QFile::remove(path + QStringLiteral("-journal"));
    if (!openFile(path, &damaged, error)) {
        close();
        return false;
    }
    m_startedOver = true;
    return true;
}

bool ExampleStore::openFile(const QString &path, bool *damaged, QString *error)
{
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    m_db.setDatabaseName(path);
    if (!m_db.open()) {
        *error = m_db.lastError().text();
        *damaged = isDamage(m_db.lastError());
        return false;
    }

    int version = 0;
    {
        QSqlQuery query(m_db);
        // Before anything else: this app cannot judge whether a newer file is in order
        if (!run(query, QStringLiteral("PRAGMA user_version"), {}, error) || !query.next()) {
            *damaged = isDamage(query.lastError());
            return false;
        }
        version = query.value(0).toInt();
        if (version > schemaVersion) {
            *error = QStringLiteral("the memory of examples has version %1, this app knows %2")
                         .arg(version).arg(schemaVersion);
            return false;
        }
        if (!run(query, QStringLiteral("PRAGMA quick_check(1)"), {}, error)) {
            *damaged = isDamage(query.lastError());
            return false;
        }
        const QString verdict = query.next() ? query.value(0).toString() : QString();
        if (verdict != QLatin1String("ok")) {
            *damaged = !verdict.isEmpty() || isDamage(query.lastError());
            *error = QStringLiteral("the memory of examples is damaged: %1").arg(verdict);
            return false;
        }
    }
    if (version == schemaVersion)
        return true;

    return change([&] {
        const QString statements[] = {
            QStringLiteral("CREATE TABLE Objects (ObjectID INTEGER PRIMARY KEY AUTOINCREMENT)"),
            // An entry has at most one class of a project
            QStringLiteral("CREATE TABLE ClassObjects (ProjectID INTEGER NOT NULL, ClassID INTEGER NOT NULL, "
                           "ObjectID INTEGER NOT NULL, PRIMARY KEY (ProjectID, ClassID), "
                           "UNIQUE (ObjectID, ProjectID))"),
            // Pairs of classes a person said are different objects, both ways round
            QStringLiteral("CREATE TABLE DifferentClasses (ProjectID INTEGER NOT NULL, ClassID INTEGER NOT NULL, "
                           "OtherProjectID INTEGER NOT NULL, OtherClassID INTEGER NOT NULL, "
                           "PRIMARY KEY (ProjectID, ClassID, OtherProjectID, OtherClassID))"),
            QStringLiteral("CREATE TABLE Examples (ExampleID INTEGER PRIMARY KEY AUTOINCREMENT, "
                           "ProjectID INTEGER NOT NULL, ClassID INTEGER NOT NULL, PhotoHash TEXT NOT NULL, "
                           "X REAL NOT NULL, Y REAL NOT NULL, Width REAL NOT NULL, Height REAL NOT NULL, "
                           "ModelID TEXT NOT NULL, Fingerprint BLOB NOT NULL)"),
            QStringLiteral("CREATE INDEX ExamplesOfPhoto ON Examples (PhotoHash, ProjectID)"),
            QStringLiteral("CREATE INDEX ExamplesOfClass ON Examples (ModelID, ProjectID, ClassID)"),
            QStringLiteral("PRAGMA user_version = %1").arg(schemaVersion),
        };
        return std::all_of(std::begin(statements), std::end(statements),
                           [&](const QString &sql) { return run(m_db, sql, {}, error); });
    }, error);
}

bool ExampleStore::change(const std::function<bool()> &steps, QString *error)
{
    if (!m_db.transaction()) {
        *error = m_db.lastError().text();
        return false;
    }
    if (steps()) {
        if (m_db.commit())
            return true;
        *error = m_db.lastError().text();
    }
    m_db.rollback();
    return false;
}

bool ExampleStore::add(const ClassRef &owner, const QString &photoHash, const QRectF &rect,
                       const QString &modelId, const Fingerprint &fingerprint, QString *error)
{
    const std::optional<Fingerprint> unit = unitLength(fingerprint);
    if (!unit || modelId.isEmpty() || photoHash.isEmpty() || !rect.isValid()) {
        *error = QStringLiteral("not an example: it needs a photo, a box, a model and a fingerprint");
        return false;
    }
    const QByteArray bytes = packed(*unit);
    return change([&] {
        QSqlQuery query(m_db);
        if (!run(query, QStringLiteral("SELECT LENGTH(Fingerprint) FROM Examples WHERE ModelID = ? LIMIT 1"),
                 {modelId}, error))
            return false;
        if (query.next() && query.value(0).toLongLong() != bytes.size()) {
            *error = QStringLiteral("the model %1 gave fingerprints of another length before").arg(modelId);
            return false;
        }
        if (!run(query, QStringLiteral("SELECT ExampleID, X, Y, Width, Height FROM Examples "
                                       "WHERE PhotoHash = ? AND ProjectID = ? AND ModelID = ?"),
                 {photoHash, owner.projectId, modelId}, error))
            return false;
        QVariantList replaced;
        while (query.next()) {
            if (sameBox(rectAt(query, 1), rect))
                replaced.append(query.value(0));
        }
        if (!readToTheEnd(query, error))
            return false;
        for (const QVariant &id : std::as_const(replaced)) {
            if (!run(m_db, QStringLiteral("DELETE FROM Examples WHERE ExampleID = ?"), {id}, error))
                return false;
        }
        return ensureObject(owner, error)
               && run(m_db, QStringLiteral("INSERT INTO Examples (ProjectID, ClassID, PhotoHash, X, Y, Width, "
                                           "Height, ModelID, Fingerprint) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                      {owner.projectId, owner.classId, photoHash, rect.x(), rect.y(), rect.width(),
                       rect.height(), modelId, bytes}, error)
               && trim(owner, modelId, error);
    }, error);
}

bool ExampleStore::trim(const ClassRef &owner, const QString &modelId, QString *error)
{
    QSqlQuery query(m_db);
    if (!run(query, QStringLiteral("SELECT ExampleID, Fingerprint FROM Examples WHERE ModelID = ? "
                                   "AND ProjectID = ? AND ClassID = ? ORDER BY ExampleID"),
             {modelId, owner.projectId, owner.classId}, error))
        return false;
    QVariantList ids;
    QList<Fingerprint> fingerprints;
    while (query.next()) {
        ids.append(query.value(0));
        fingerprints.append(unpacked(query.value(1).toByteArray()));
    }
    if (!readToTheEnd(query, error))
        return false;
    while (ids.size() > maxExamplesPerClass) {
        const qsizetype extra = mostRedundant(fingerprints);
        if (!run(m_db, QStringLiteral("DELETE FROM Examples WHERE ExampleID = ?"), {ids[extra]}, error))
            return false;
        ids.removeAt(extra);
        fingerprints.removeAt(extra);
    }
    return true;
}

bool ExampleStore::keepOnly(int projectId, const QString &photoHash, const QList<Box> &boxes, QString *error)
{
    return change([&] {
        QSqlQuery query(m_db);
        if (!run(query, QStringLiteral("SELECT ExampleID, X, Y, Width, Height, ClassID FROM Examples "
                                       "WHERE PhotoHash = ? AND ProjectID = ?"),
                 {photoHash, projectId}, error))
            return false;
        QVariantList gone;
        while (query.next()) {
            const QRectF rect = rectAt(query, 1);
            const int classId = query.value(5).toInt();
            const bool there = std::any_of(boxes.cbegin(), boxes.cend(), [&](const Box &box) {
                return box.classId == classId && sameBox(box.rect, rect);
            });
            if (!there)
                gone.append(query.value(0));
        }
        if (!readToTheEnd(query, error))
            return false;
        return std::all_of(gone.cbegin(), gone.cend(), [&](const QVariant &id) {
            return run(m_db, QStringLiteral("DELETE FROM Examples WHERE ExampleID = ?"), {id}, error);
        });
    }, error);
}

bool ExampleStore::forgetPhoto(const QString &photoHash, QString *error)
{
    return run(m_db, QStringLiteral("DELETE FROM Examples WHERE PhotoHash = ?"), {photoHash}, error);
}

bool ExampleStore::forgetClass(const ClassRef &owner, std::optional<int> moveTo, QString *error)
{
    if (moveTo == owner.classId) {
        *error = QStringLiteral("a deleted class cannot take its own examples");
        return false;
    }
    return change([&] {
        const QVariantList key{owner.projectId, owner.classId};
        if (moveTo) {
            const ClassRef target{owner.projectId, *moveTo};
            QSqlQuery query(m_db);
            if (!run(query, QStringLiteral("SELECT DISTINCT ModelID FROM Examples WHERE ProjectID = ? AND ClassID = ?"),
                     key, error))
                return false;
            QStringList models;
            while (query.next())
                models.append(query.value(0).toString());
            if (!readToTheEnd(query, error))
                return false;
            if (!models.isEmpty() && !ensureObject(target, error))
                return false;
            if (!run(m_db, QStringLiteral("UPDATE Examples SET ClassID = ? WHERE ProjectID = ? AND ClassID = ?"),
                     {*moveTo, owner.projectId, owner.classId}, error))
                return false;
            for (const QString &model : std::as_const(models)) {
                if (!trim(target, model, error))
                    return false;
            }
        }
        return dropClass(owner, error) && dropUnusedObjects(error);
    }, error);
}

// Removes everything known about a class, inside a change
bool ExampleStore::dropClass(const ClassRef &owner, QString *error)
{
    const auto linked = linkedTo(owner, error);
    if (!linked)
        return false;
    const QVariantList key{owner.projectId, owner.classId};
    // What a person said about this class was about the object, which the others still are
    for (const ClassRef &member : *linked) {
        if (!run(m_db, QStringLiteral("INSERT OR IGNORE INTO DifferentClasses "
                                      "SELECT ?, ?, OtherProjectID, OtherClassID FROM DifferentClasses "
                                      "WHERE ProjectID = ? AND ClassID = ?"),
                 QVariantList{member.projectId, member.classId} + key, error)
            || !run(m_db, QStringLiteral("INSERT OR IGNORE INTO DifferentClasses "
                                         "SELECT ProjectID, ClassID, ?, ? FROM DifferentClasses "
                                         "WHERE OtherProjectID = ? AND OtherClassID = ?"),
                    QVariantList{member.projectId, member.classId} + key, error))
            return false;
    }
    return run(m_db, QStringLiteral("DELETE FROM Examples WHERE ProjectID = ? AND ClassID = ?"), key, error)
           && run(m_db, QStringLiteral("DELETE FROM ClassObjects WHERE ProjectID = ? AND ClassID = ?"), key, error)
           && run(m_db, QStringLiteral("DELETE FROM DifferentClasses WHERE ProjectID = ? AND ClassID = ?"), key, error)
           && run(m_db, QStringLiteral("DELETE FROM DifferentClasses WHERE OtherProjectID = ? AND OtherClassID = ?"),
                  key, error);
}

bool ExampleStore::forgetProject(int projectId, const std::optional<ProjectMove> &moveTo, QString *error)
{
    if (moveTo && moveTo->projectId == projectId) {
        *error = QStringLiteral("a deleted project cannot take its own examples");
        return false;
    }
    return change([&] {
        if (moveTo && !moveExamples(projectId, *moveTo, error))
            return false;
        QSqlQuery query(m_db);
        if (!run(query, QStringLiteral("SELECT ClassID FROM ClassObjects WHERE ProjectID = ? "
                                       "UNION SELECT ClassID FROM DifferentClasses WHERE ProjectID = ?"),
                 {projectId, projectId}, error))
            return false;
        QList<int> classIds;
        while (query.next())
            classIds.append(query.value(0).toInt());
        if (!readToTheEnd(query, error))
            return false;
        for (const int classId : std::as_const(classIds)) {
            if (!dropClass({projectId, classId}, error))
                return false;
        }
        return dropUnusedObjects(error);
    }, error);
}

// Gives the examples of a project to the classes their boxes got in another, inside a change.
// Those that find no place there stay.
bool ExampleStore::moveExamples(int projectId, const ProjectMove &moveTo, QString *error)
{
    struct Stored {
        QVariant id;
        int classId = 0;
        QRectF rect;
        QString photoHash;
        QString modelId;
    };
    const auto ofProject = [&](int id) -> std::optional<QList<Stored>> {
        QSqlQuery query(m_db);
        if (!run(query, QStringLiteral("SELECT ExampleID, ClassID, X, Y, Width, Height, PhotoHash, ModelID "
                                       "FROM Examples WHERE ProjectID = ? ORDER BY ExampleID"),
                 {id}, error))
            return std::nullopt;
        QList<Stored> stored;
        while (query.next()) {
            stored.append({query.value(0), query.value(1).toInt(), rectAt(query, 2), query.value(6).toString(),
                           query.value(7).toString()});
        }
        if (!readToTheEnd(query, error))
            return std::nullopt;
        return stored;
    };
    const auto moving = ofProject(projectId);
    const auto present = ofProject(moveTo.projectId);
    if (!moving || !present)
        return false;
    QHash<std::pair<QString, QString>, QList<Box>> remembered; // {photo, model}: boxes
    for (const Stored &example : *present)
        remembered[{example.photoHash, example.modelId}].append({example.rect, example.classId});

    QSet<std::pair<int, QString>> grown; // {class, model}
    for (const Stored &example : *moving) {
        const auto number = moveTo.classNumbers.constFind(example.classId);
        if (number == moveTo.classNumbers.cend())
            continue;
        // A box of another name at the same place is another box: the photo has both now
        const QList<Box> boxes = remembered.value({example.photoHash, example.modelId});
        const bool known = std::any_of(boxes.cbegin(), boxes.cend(), [&](const Box &box) {
            return box.classId == *number && sameBox(box.rect, example.rect);
        });
        if (known)
            continue;
        if (!ensureObject({moveTo.projectId, *number}, error)
            || !run(m_db, QStringLiteral("UPDATE Examples SET ProjectID = ?, ClassID = ? WHERE ExampleID = ?"),
                    {moveTo.projectId, *number, example.id}, error))
            return false;
        grown.insert({*number, example.modelId});
    }
    return std::all_of(grown.cbegin(), grown.cend(), [&](const std::pair<int, QString> &entry) {
        return trim({moveTo.projectId, entry.first}, entry.second, error);
    });
}

std::optional<QList<ExampleStore::Example>> ExampleStore::examples(const QString &modelId, QString *error,
                                                                  const std::optional<SavedBox> &leaveOut) const
{
    QSqlQuery query(m_db);
    query.setForwardOnly(true);
    if (!run(query, QStringLiteral("SELECT ProjectID, ClassID, Fingerprint, X, Y, Width, Height, PhotoHash "
                                   "FROM Examples WHERE ModelID = ? ORDER BY ExampleID"),
             {modelId}, error))
        return std::nullopt;
    QList<Example> found;
    while (query.next()) {
        if (leaveOut && query.value(0).toInt() == leaveOut->projectId
            && query.value(7).toString() == leaveOut->photoHash && sameBox(rectAt(query, 3), leaveOut->rect))
            continue;
        found.append({{query.value(0).toInt(), query.value(1).toInt()},
                      unpacked(query.value(2).toByteArray())});
    }
    if (!readToTheEnd(query, error))
        return std::nullopt;
    return found;
}

std::optional<QHash<ClassRef, int>> ExampleStore::classObjects(QString *error) const
{
    QSqlQuery query(m_db);
    if (!run(query, QStringLiteral("SELECT ProjectID, ClassID, ObjectID FROM ClassObjects"), {}, error))
        return std::nullopt;
    QHash<ClassRef, int> objects;
    while (query.next())
        objects.insert({query.value(0).toInt(), query.value(1).toInt()}, query.value(2).toInt());
    if (!readToTheEnd(query, error))
        return std::nullopt;
    return objects;
}

std::optional<int> ExampleStore::objectOf(const ClassRef &ref) const
{
    QString error;
    QSqlQuery query(m_db);
    if (!run(query, QStringLiteral("SELECT ObjectID FROM ClassObjects WHERE ProjectID = ? AND ClassID = ?"),
             {ref.projectId, ref.classId}, &error)
        || !query.next())
        return std::nullopt;
    return query.value(0).toInt();
}

std::optional<int> ExampleStore::ensureObject(const ClassRef &ref, QString *error)
{
    if (const std::optional<int> known = objectOf(ref))
        return known;
    QSqlQuery query(m_db);
    if (!run(query, QStringLiteral("INSERT INTO Objects DEFAULT VALUES"), {}, error))
        return std::nullopt;
    const int objectId = query.lastInsertId().toInt();
    if (!run(query, QStringLiteral("INSERT INTO ClassObjects (ProjectID, ClassID, ObjectID) VALUES (?, ?, ?)"),
             {ref.projectId, ref.classId, objectId}, error))
        return std::nullopt;
    return objectId;
}

bool ExampleStore::dropUnusedObjects(QString *error)
{
    return run(m_db, QStringLiteral("DELETE FROM Objects WHERE ObjectID NOT IN (SELECT ObjectID FROM ClassObjects)"),
               {}, error);
}

std::optional<QList<ClassRef>> ExampleStore::linkedTo(const ClassRef &ref, QString *error) const
{
    QSqlQuery query(m_db);
    if (!run(query, QStringLiteral("SELECT o.ProjectID, o.ClassID FROM ClassObjects c "
                                   "JOIN ClassObjects o ON o.ObjectID = c.ObjectID "
                                   "WHERE c.ProjectID = ? AND c.ClassID = ? AND o.ProjectID <> c.ProjectID "
                                   "ORDER BY o.ProjectID"),
             {ref.projectId, ref.classId}, error))
        return std::nullopt;
    QList<ClassRef> others;
    while (query.next())
        others.append({query.value(0).toInt(), query.value(1).toInt()});
    if (!readToTheEnd(query, error))
        return std::nullopt;
    return others;
}

bool ExampleStore::canLink(const ClassRef &first, const ClassRef &second) const
{
    QString error;
    const auto ofFirst = linkedTo(first, &error);
    const auto ofSecond = linkedTo(second, &error);
    if (!ofFirst || !ofSecond || first.projectId == second.projectId)
        return false;
    if (!ofFirst->isEmpty() && !ofSecond->isEmpty())
        return false;
    const std::optional<bool> changedMind = saidDifferent(first, second);
    if (!changedMind)
        return false;
    const auto rulesOut = [&](const QList<ClassRef> &group, const ClassRef &joining) {
        return std::any_of(group.cbegin(), group.cend(), [&](const ClassRef &member) {
            return member.projectId == joining.projectId || (!*changedMind && areDifferent(member, joining));
        });
    };
    // Also false when they are linked to each other
    return !rulesOut(*ofFirst, second) && !rulesOut(*ofSecond, first);
}

bool ExampleStore::link(const ClassRef &first, const ClassRef &second, QString *error)
{
    const auto ofFirst = linkedTo(first, error);
    if (!ofFirst)
        return false;
    if (ofFirst->contains(second))
        return true;
    if (!canLink(first, second)) {
        *error = QStringLiteral("these classes cannot be one object with the classes they are linked to");
        return false;
    }
    const bool firstJoins = ofFirst->isEmpty();
    const ClassRef &joining = firstJoins ? first : second;
    const ClassRef &staying = firstJoins ? second : first;
    const auto others = linkedTo(staying, error);
    if (!others)
        return false;
    const QList<ClassRef> group = *others + QList<ClassRef>{staying};
    return change([&] {
        const std::optional<int> objectId = ensureObject(staying, error);
        return objectId
               && run(m_db, QStringLiteral("INSERT OR REPLACE INTO ClassObjects (ProjectID, ClassID, ObjectID) "
                                           "VALUES (?, ?, ?)"),
                      {joining.projectId, joining.classId, *objectId}, error)
               && std::all_of(group.cbegin(), group.cend(),
                              [&](const ClassRef &member) { return unmarkDifferent(joining, member, error); })
               && dropUnusedObjects(error);
    }, error);
}

bool ExampleStore::unlink(const ClassRef &ref, QString *error)
{
    const auto others = linkedTo(ref, error);
    if (!others)
        return false;
    if (others->isEmpty())
        return true;
    return change([&] {
        return run(m_db, QStringLiteral("DELETE FROM ClassObjects WHERE ProjectID = ? AND ClassID = ?"),
                   {ref.projectId, ref.classId}, error)
               && ensureObject(ref, error)
               && std::all_of(others->cbegin(), others->cend(),
                              [&](const ClassRef &other) { return markDifferent(ref, other, error); });
    }, error);
}

bool ExampleStore::markDifferent(const ClassRef &first, const ClassRef &second, QString *error)
{
    const QString sql = QStringLiteral("INSERT OR IGNORE INTO DifferentClasses (ProjectID, ClassID, OtherProjectID, "
                                       "OtherClassID) VALUES (?, ?, ?, ?)");
    return run(m_db, sql, {first.projectId, first.classId, second.projectId, second.classId}, error)
           && run(m_db, sql, {second.projectId, second.classId, first.projectId, first.classId}, error);
}

bool ExampleStore::unmarkDifferent(const ClassRef &first, const ClassRef &second, QString *error)
{
    const QString sql = QStringLiteral("DELETE FROM DifferentClasses WHERE ProjectID = ? AND ClassID = ? "
                                       "AND OtherProjectID = ? AND OtherClassID = ?");
    return run(m_db, sql, {first.projectId, first.classId, second.projectId, second.classId}, error)
           && run(m_db, sql, {second.projectId, second.classId, first.projectId, first.classId}, error);
}

bool ExampleStore::setDifferent(const ClassRef &first, const ClassRef &second, QString *error)
{
    const auto ofFirst = linkedTo(first, error);
    if (!ofFirst)
        return false;
    if (first == second || ofFirst->contains(second)) {
        *error = QStringLiteral("these classes are one object: undo the link first");
        return false;
    }
    return change([&] { return markDifferent(first, second, error); }, error);
}

bool ExampleStore::areDifferent(const ClassRef &first, const ClassRef &second) const
{
    return saidDifferent(first, second).value_or(true);
}

std::optional<bool> ExampleStore::saidDifferent(const ClassRef &first, const ClassRef &second) const
{
    QString error;
    QSqlQuery query(m_db);
    if (!run(query, QStringLiteral("SELECT COUNT(*) FROM DifferentClasses WHERE ProjectID = ? AND ClassID = ? "
                                   "AND OtherProjectID = ? AND OtherClassID = ?"),
             {first.projectId, first.classId, second.projectId, second.classId}, &error)
        || !query.next())
        return std::nullopt;
    return query.value(0).toInt() > 0;
}
