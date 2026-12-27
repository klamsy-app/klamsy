#include "sqldatamanager.h"
#include <QSqlRecord>
#include "qsqlquery.h"
#include "version.h"
#include <QDateTime>
#include <QSqlError>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QVector>
#include <algorithm>
#include "common.h"
#include "brand.h"

static std::optional<QString> backupDatabase(const QString& originalDbPath)
{
    // Get the current date and time
    QDateTime now = QDateTime::currentDateTime();
    QString timestamp = now.toString("yyyyMMdd_HHmmss");

    // Create a backup file name with a timestamp
    QString backupFileName = QString("app_backup_%1.db").arg(timestamp);

    // Copy the original database file to the backup file
    if (QFile::copy(originalDbPath, backupFileName)) {
        qDebug() << "Database backup created successfully: " << backupFileName;
        return backupFileName;
    } else {
        qDebug() << "Error: Failed to create database backup";
        return std::nullopt;
    }
}

bool SqlDataManager::annotationsHavePackId = false;

SqlDataManager::SqlDataManager(QObject *parent)
    : SqlDataManager(QString(), parent)
{
}

SqlDataManager::SqlDataManager(const QString &databaseName, QObject *parent) : QObject(parent)
{
    // A database saved under an earlier file name (whatsmine.db, then mineeye.db) is renamed
    // once, so the annotations in it stay available. If the rename fails, the old file is used
    // as it is and the rename is tried again on the next start.
    QString dbName = databaseName;
    if (dbName.isEmpty()) {
        dbName = QString::fromUtf8(Brand::databaseFile());
        if (!QFile::exists(dbName)) {
            for (const QString &oldName : {QStringLiteral("whatsmine.db"), QStringLiteral("mineeye.db")}) {
                if (!QFile::exists(oldName))
                    continue;
                if (!QFile::rename(oldName, dbName)) {
                    qDebug() << "Error: could not rename" << oldName << "to" << dbName;
                    dbName = oldName;
                }
                break;
            }
        }
    }

    // Unique connection name so tests can open several :memory: databases in one process.
    const QString connName =
        QStringLiteral("SqlDataManager_%1").arg(reinterpret_cast<quintptr>(this), 0, 16);
    db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
    db.setDatabaseName(dbName);

    if (!db.open())
    {
        qDebug() << "Error: Connection with database failed";
    }
    else
    {
        qDebug() << "Database: Connection ok";
    }
}

SqlDataManager::~SqlDataManager()
{
    const QString connName = db.connectionName();
    db.close();
    db = QSqlDatabase();
    if (!connName.isEmpty())
        QSqlDatabase::removeDatabase(connName);
}

bool SqlDataManager::hasColumn(const QString &table, const QString &column)
{
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
        return false;
    while (query.next()) {
        if (query.value("name").toString() == column)
            return true;
    }
    return false;
}

bool SqlDataManager::initialize()
{
    qDebug() << "[SqlDataManager::initialize]";

    if (!db.open())
    {
        qDebug() << "Error: Unable to open database";
        return false;
    }

    QSqlQuery query(db);

    // TODO move these queries to some initialisation process that is happened after the first run
    query.exec("CREATE TABLE IF NOT EXISTS schema_version ("
               "version TEXT PRIMARY KEY)");

    // Create Users Table
    query.exec("CREATE TABLE IF NOT EXISTS Users ("
               "UserID INTEGER PRIMARY KEY AUTOINCREMENT, "
               "Username TEXT UNIQUE NOT NULL, "
               "Email TEXT NOT NULL, "
               "FirstName TEXT, "
               "LastName TEXT, "
               "LastAction TEXT, "
               "FirstAction TEXT)");

    // Create Files Table
    query.exec("CREATE TABLE IF NOT EXISTS Files ("
               "FileID INTEGER PRIMARY KEY AUTOINCREMENT, "
               "UserID INTEGER, "
               "FileName TEXT NOT NULL, "
               "FileHash TEXT, "
               "UpdateDate DATETIME, "
               "FOREIGN KEY (UserID) REFERENCES Users(UserID))");

    // Create Annotations Table
    query.exec("CREATE TABLE IF NOT EXISTS Annotations ("
               "AnnotationID INTEGER PRIMARY KEY AUTOINCREMENT, "
               "UserID INTEGER, "
               "FileID INTEGER, "
               "AnnotationName TEXT, "
               "AnnotationXML TEXT, "
               "UpdateDate DATETIME, "
               "FOREIGN KEY (UserID) REFERENCES Users(UserID), "
               "FOREIGN KEY (FileID) REFERENCES Files(FileID))");

    // The model pack an annotation was made with. NULL for annotations made before packs
    // could be switched: those were made with the bundled pack.
    if (!hasColumn(QStringLiteral("Annotations"), QStringLiteral("PackID"))
        && !query.exec("ALTER TABLE Annotations ADD COLUMN PackID TEXT"))
        qWarning() << "Error: cannot add Annotations.PackID, annotations are saved without their model pack:"
                   << query.lastError().text();
    annotationsHavePackId = hasColumn(QStringLiteral("Annotations"), QStringLiteral("PackID"));

    // Create FilesHistory Table
    query.exec("CREATE TABLE IF NOT EXISTS FilesHistory ("
               "HistoryID INTEGER PRIMARY KEY AUTOINCREMENT, "
               "UserID INTEGER, "
               "FileID INTEGER, "
               "Action TEXT, "
               "ActionDate DATETIME, "
               "FOREIGN KEY (UserID) REFERENCES Users(UserID), "
               "FOREIGN KEY (FileID) REFERENCES Files(FileID))");

    // Create AnnotationsHistory Table
    query.exec("CREATE TABLE IF NOT EXISTS AnnotationsHistory ("
               "HistoryID INTEGER PRIMARY KEY AUTOINCREMENT, "
               "UserID INTEGER, "
               "AnnotationID INTEGER, "
               "Action TEXT, "
               "ActionDate DATETIME, "
               "FOREIGN KEY (UserID) REFERENCES Users(UserID), "
               "FOREIGN KEY (AnnotationID) REFERENCES Annotations(AnnotationID))");

    query.exec("CREATE TABLE IF NOT EXISTS Objects ( "
               "Id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "Class INTEGER NOT NULL, "
               "Name TEXT NOT NULL, "
               "Description TEXT )");

    query.exec("CREATE TABLE IF NOT EXISTS SendStatus ("
               "StatusID INTEGER PRIMARY KEY, "
               "StatusName TEXT NOT NULL)");

    // Check if SendStatus table is empty
    if(query.exec("SELECT COUNT(*) FROM SendStatus") && query.next()) {
        int count = query.value(0).toInt();
        if(count == 0) {
            // Table is empty, insert initial data
            for (const auto &[id, name] : {std::pair{int(sendStatus::succeeded), "Success"}, std::pair{int(sendStatus::rescheduled), "ErrorRescheduled"},
                                           std::pair{int(sendStatus::failed), "ErrorFinished"}}) {
                query.prepare("INSERT INTO SendStatus (StatusID, StatusName) VALUES (?, ?)");
                query.addBindValue(int(id));
                query.addBindValue(QString::fromLatin1(name));
                query.exec();
            }
        }
    }

    query.exec("CREATE TABLE IF NOT EXISTS SendHistory ("
               "SendID INTEGER PRIMARY KEY AUTOINCREMENT, "
               "FileID INTEGER NOT NULL, "
               "FileHash TEXT NOT NULL, "
               "SendFileName TEXT, "
               "SendFileDate DATETIME, "
               "SendFileStatus INTEGER, "
               "SendFileComment TEXT, "
               "SendAnnotationDate DATETIME, "
               "SendAnnotationStatus INTEGER, "
               "SendAnnotationComment TEXT, "
               "FOREIGN KEY (FileID) REFERENCES Files(FileID), "
               "FOREIGN KEY (SendFileStatus) REFERENCES SendStatus(StatusID), "
               "FOREIGN KEY (SendAnnotationStatus) REFERENCES SendStatus(StatusID))");

    query.exec("CREATE INDEX IF NOT EXISTS idx_file_hash ON SendHistory(FileHash)");

    // Get current database version
    QString dbVersion = getDatabaseVersion();

    // Check if database version is less than the current application version
    if (dbVersion.isEmpty()) {
        // No version means new database, set initial version
        setDatabaseVersion("0.0.0");
    }
    if (dbVersion < VERSION) {
        // Run migration scripts to update to the new version
        if (isVersionLessThan(dbVersion, "1.1.1")) {
            // Rename column in Files
            query.exec("ALTER TABLE Files RENAME COLUMN annotationsentdate TO SentDate");

            // Rename column in Annotations
            query.exec("ALTER TABLE Annotations RENAME COLUMN annotationsentdate TO SentDate");

            // Set new version after migration
            setDatabaseVersion("VERSION");
            qDebug() << "update to " << VERSION << "1.1.1. OK";
        }

        if (isVersionLessThan(dbVersion, "1.1.3")) {
            // Rename column in Files
            query.exec("ALTER TABLE Files RENAME COLUMN SentDate TO UpdateDate");

            // Rename column in Annotations
            query.exec("ALTER TABLE Annotations RENAME COLUMN SentDate TO UpdateDate");

            // Set new version after migration
            setDatabaseVersion("VERSION");
            qDebug() << "update to " << VERSION << "1.1.3. OK";
        }

        if (isVersionLessThan(dbVersion, "1.1.5")) {
            query.exec("Drop TABLE SendHistory");


            query.exec("CREATE TABLE IF NOT EXISTS SendHistory ("
                       "SendID INTEGER PRIMARY KEY AUTOINCREMENT, "
                       "FileID INTEGER NOT NULL, "
                       "FileHash TEXT NOT NULL UNIQUE, "  // Added UNIQUE constraint here
                       "SendFileName TEXT, "
                       "SendFileDate DATETIME, "
                       "SendFileStatus INTEGER, "
                       "SendFileComment TEXT, "
                       "SendAnnotationDate DATETIME, "
                       "SendAnnotationStatus INTEGER, "
                       "SendAnnotationComment TEXT, "
                       "FOREIGN KEY (FileID) REFERENCES Files(FileID), "
                       "FOREIGN KEY (SendFileStatus) REFERENCES SendStatus(StatusID), "
                       "FOREIGN KEY (SendAnnotationStatus) REFERENCES SendStatus(StatusID))");

            query.exec("CREATE INDEX IF NOT EXISTS idx_file_hash ON SendHistory(FileHash)");

            // Set new version after migration
            setDatabaseVersion("VERSION");
            qDebug() << "update to " << VERSION << "1.1.5. OK";
        }

        // Here you can add future migrations for subsequent versions

        if (isVersionLessThan(dbVersion, "1.1.6")) {
            // Persist photo FileHash by path + size + mtime so restart does not re-decode.
            query.exec("CREATE TABLE IF NOT EXISTS FilePathHash ("
                       "Path TEXT PRIMARY KEY NOT NULL, "
                       "Size INTEGER NOT NULL, "
                       "MtimeMs INTEGER NOT NULL, "
                       "FileHash TEXT NOT NULL)");
            setDatabaseVersion("1.1.6");
            qDebug() << "update to 1.1.6 FilePathHash OK";
        }

        if (dbVersion != VERSION) {
            setDatabaseVersion(VERSION);
        }
    }
    // New installs may skip the version ladder above; ensure the cache table exists.
    query.exec("CREATE TABLE IF NOT EXISTS FilePathHash ("
               "Path TEXT PRIMARY KEY NOT NULL, "
               "Size INTEGER NOT NULL, "
               "MtimeMs INTEGER NOT NULL, "
               "FileHash TEXT NOT NULL)");
    // The queue asks of every photo whether it has boxes: without this each asks all of them.
    // After the updates above, which may rebuild the table
    query.exec("CREATE INDEX IF NOT EXISTS idx_annotations_file ON Annotations(FileID)");
    // Selecting and removing find each photo by its path
    query.exec("CREATE INDEX IF NOT EXISTS idx_files_name ON Files(FileName)");
    qDebug() << "[SqlDataManager::initialize]: OK";
    return true;
}


// User methods
bool SqlDataManager::insertUser(UserRecord &userRecord)
{
    QSqlQuery query(db);
    query.prepare("INSERT INTO Users (UserName, Email, FirstName, LastName, LastAction, FirstAction) VALUES (?, ?, ?, ?, ?, ?)");
    //query.addBindValue(userRecord.userId); autoincrement
    query.addBindValue(userRecord.userName);
    query.addBindValue(userRecord.email);
    query.addBindValue(userRecord.firstName);
    query.addBindValue(userRecord.lastName);
    query.addBindValue(userRecord.lastAction);
    query.addBindValue(userRecord.firstAction);

    bool result = query.exec();
    if (!result) {
        qDebug() << "Error inserting user: " << query.lastError().text();
    } else {
        userRecord.userId = query.lastInsertId().toInt();
        qDebug() << "Inserted user with UserId:" << userRecord.userId;
    }

    return result;
}

bool SqlDataManager::updateUser(const UserRecord &userRecord)
{
    QSqlQuery query(db);
    query.prepare("UPDATE Users SET Email = ?, FirstName = ?, LastName = ?, LastAction = ?, FirstAction = ? WHERE userName = ?");
    query.addBindValue(userRecord.email);
    query.addBindValue(userRecord.firstName);
    query.addBindValue(userRecord.lastName);
    query.addBindValue(userRecord.lastAction);
    query.addBindValue(userRecord.firstAction);
    query.addBindValue(userRecord.userName);

    bool result = query.exec();
    if (!result) {
        qDebug() << "Error updating user: " << query.lastError().text();
    }

    return result;
}

UserRecord SqlDataManager::selectUser(const QString &userName)
{
    QSqlQuery query(db);
    UserRecord userRecord;

    qDebug() << "Selecting the user";

    query.prepare("SELECT * FROM Users WHERE UserName = ?");
    query.addBindValue(userName);

    if (query.exec()) {
        if (query.next()) {
            userRecord.userId = query.value("UserID").toInt();
            userRecord.userName = query.value("UserName").toString();
            userRecord.email = query.value("Email").toString();
            userRecord.firstName = query.value("FirstName").toString();
            userRecord.lastName = query.value("LastName").toString();
            userRecord.lastAction = query.value("LastAction").toString();
            userRecord.firstAction = query.value("FirstAction").toString();

            qDebug() << "User found:";
            qDebug() << "UserID: " << userRecord.userId;
            qDebug() << "LastAction: " << userRecord.lastAction;
            qDebug() << "FirstAction: " << userRecord.firstAction;
        } else {
            qDebug() << "User not found";
        }
    } else {
        qDebug() << "Error selecting user: " << query.lastError().text();
    }

    return userRecord;
}


int SqlDataManager::addFile(const FileRecord &fileRecord)
{
    int fileId = -1;
    QSqlQuery query(db);
    query.prepare("INSERT INTO Files (UserID, FileName, FileHash, UpdateDate) VALUES (?, ?, ?, ?)");
    query.addBindValue(fileRecord.userID);
    query.addBindValue(fileRecord.fileName);
    query.addBindValue(fileRecord.fileHash);
    query.addBindValue(fileRecord.updateDate.toString(Qt::ISODate));

    if (!query.exec()) {
        qDebug() << "Error adding file: " << query.lastError().text();
    } else {
        fileId = query.lastInsertId().toInt(); // Get the last inserted FileID // TODO - check if this returns fileId after insert
    }
    error = query.lastError();

    return fileId;
}

bool SqlDataManager::updateFile(const FileRecord &fileRecord)
{
    QSqlQuery query(db);
    query.prepare("UPDATE Files SET FileName = ? WHERE FileID = ?");
    query.addBindValue(fileRecord.fileName);
    query.addBindValue(fileRecord.fileID);

    bool result = query.exec();
    if (!result) {
        qDebug() << "Error updating file: " << query.lastError().text();
    }

    return result;
}

bool SqlDataManager::deleteFile(const QString &fileID)
{
    QSqlQuery query(db);
    query.prepare("DELETE FROM Files WHERE FileID = ?");
    query.addBindValue(fileID);

    bool result = query.exec();
    if (!result) {
        qDebug() << "Error deleting file: " << query.lastError().text();
    }

    return result;
}

FileRecord SqlDataManager::selectFile(const QString &fileID)
{
    QSqlQuery query(db);
    FileRecord fileRecord;

    query.prepare("SELECT * FROM Files WHERE FileID = ?");
    query.addBindValue(fileID);

    if (query.exec()) {
        if (query.next()) {
            fileRecord.fileID = query.value("FileID").toInt();
            fileRecord.userID = query.value("UserID").toInt();
            fileRecord.fileName = query.value("FileName").toString();
            fileRecord.fileHash = query.value("FileHash").toString();
            fileRecord.updateDate = QDateTime::fromString(query.value("UpdateDate").toString(), Qt::ISODate);
        }
    } else {
        qDebug() << "Error selecting file: " << query.lastError().text();
    }

    return fileRecord;
}

std::pair<bool, int> SqlDataManager::isFilesContainsFile(const QString& fileHash)
{
    int fileID = -1; // Initialize to -1, signifying failure or no insertion
    bool exists = false;

    // First, check if the file already exists in the database
    QSqlQuery query(db);
    query.prepare("SELECT FileID FROM Files WHERE FileHash = ?");
    query.addBindValue(fileHash);
    if (query.exec() && query.next()) {
        fileID = query.value(0).toInt(); // File already exists, get its FileID
        exists = true;
    }

    error = query.lastError();
    if (lastError().isValid()) {
        qDebug() << lastError().text();
        qDebug() << lastError();
        qDebug() << lastError().type();
    }
    return {exists, fileID}; // TODO check this call is going twice for added file
}

bool SqlDataManager::annotationExistsByFileId(const int fileId) {
    QSqlQuery query(db);
    query.prepare("SELECT COUNT(*) FROM Annotations WHERE fileId = ?" + projectCondition());
    query.addBindValue(fileId);

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }

    if (query.next()) {
        int count = query.value(0).toInt();
        return count > 0;
    }

    return false;
}



// Annotation methods

QString SqlDataManager::projectCondition() const
{
    // A number of our own, safe in the statement
    return m_project ? QStringLiteral(" AND ProjectID = %1").arg(*m_project)
                     : outsidePersonsProjects(QStringLiteral("ProjectID"));
}

std::optional<RemovedPhoto> SqlDataManager::takePhotoFromProject(int fileId)
{
    RemovedPhoto removed;
    removed.annotationsTable = QStringLiteral("Annotations");
    if (!db.transaction())
        return std::nullopt;
    const auto take = [this, fileId](const QString &table, const QString &condition, QList<QSqlRecord> *rows) {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT * FROM %1 WHERE FileID = ?%2").arg(table, condition));
        query.addBindValue(fileId);
        if (!query.exec())
            return false;
        while (query.next())
            rows->append(query.record());
        query.prepare(QStringLiteral("DELETE FROM %1 WHERE FileID = ?%2").arg(table, condition));
        query.addBindValue(fileId);
        return query.exec();
    };
    bool done = take(removed.annotationsTable, projectCondition(), &removed.annotations);
    // A database from before projects has neither of these
    if (sendHistoryHasProjects()) {
        removed.sendTable = sendTable();
        done = done && take(QStringLiteral("ProjectPhotos"), projectCondition(), &removed.memberships)
               && take(removed.sendTable, projectCondition(), &removed.sends);
    }
    if (done && db.commit())
        return removed;
    db.rollback();
    return std::nullopt;
}

std::optional<RemovedPhoto> SqlDataManager::takeBoxesOfPhoto(int fileId)
{
    RemovedPhoto removed;
    removed.annotationsTable = QStringLiteral("Annotations");
    if (!db.transaction())
        return std::nullopt;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT * FROM Annotations WHERE FileID = ?") + projectCondition());
    query.addBindValue(fileId);
    bool done = query.exec();
    while (done && query.next())
        removed.annotations.append(query.record());
    query.finish();
    if (done && deleteAnnotationsByFileId(QString::number(fileId)) && db.commit())
        return removed;
    db.rollback();
    return std::nullopt;
}

QList<QByteArray> SqlDataManager::annotationsInAllProjects(int fileId) const
{
    QList<QByteArray> annotations;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE FileID = ?"));
    query.addBindValue(fileId);
    if (query.exec()) {
        while (query.next())
            annotations.append(query.value(0).toByteArray());
    }
    return annotations;
}

bool SqlDataManager::forgetPhoto(int fileId)
{
    if (!db.transaction())
        return false;
    const QStringList tables = db.tables();
    bool done = true;
    for (const QString &table : {QStringLiteral("Annotations"), QStringLiteral("ProjectPhotos"),
                                 QStringLiteral("ProjectSendHistory"), QStringLiteral("SendHistory")}) {
        if (!done || !tables.contains(table))
            continue;
        QSqlQuery query(db);
        query.prepare(QStringLiteral("DELETE FROM %1 WHERE FileID = ?").arg(table));
        query.addBindValue(fileId);
        done = query.exec();
    }
    if (done && db.commit())
        return true;
    db.rollback();
    return false;
}

bool SqlDataManager::hasAnnotation(int fileId) const
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT 1 FROM Annotations WHERE FileID = ?") + projectCondition());
    query.addBindValue(fileId);
    return query.exec() && query.next();
}

bool SqlDataManager::hasBoxes(int fileId) const
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT 1 FROM Annotations WHERE FileID = ? AND AnnotationXML LIKE '%<object>%'")
                  + projectCondition());
    query.addBindValue(fileId);
    return query.exec() && query.next();
}

bool SqlDataManager::putPhotoBack(const RemovedPhoto &removed)
{
    if (!db.transaction())
        return false;
    bool done = true;
    const auto put = [this, &done](const QString &table, const QList<QSqlRecord> &rows) {
        for (const QSqlRecord &row : rows) {
            QStringList columns;
            QStringList marks;
            for (int i = 0; i < row.count(); ++i) {
                columns.append(row.fieldName(i));
                marks.append(QStringLiteral("?"));
            }
            QSqlQuery query(db);
            query.prepare(QStringLiteral("INSERT OR REPLACE INTO %1 (%2) VALUES (%3)")
                              .arg(table, columns.join(QStringLiteral(", ")), marks.join(QStringLiteral(", "))));
            for (int i = 0; i < row.count(); ++i)
                query.addBindValue(row.value(i));
            done = done && query.exec();
        }
    };
    // An annotation without boxes made meanwhile gives way to the one that comes back
    if (!removed.annotations.isEmpty()) {
        QSqlQuery query(db);
        query.prepare(QStringLiteral("DELETE FROM %1 WHERE FileID = ? AND AnnotationXML NOT LIKE '%<object>%'")
                          .arg(removed.annotationsTable)
                      + projectCondition());
        query.addBindValue(removed.annotations.first().value(QStringLiteral("FileID")));
        done = query.exec();
    }
    put(removed.annotationsTable, removed.annotations);
    put(QStringLiteral("ProjectPhotos"), removed.memberships);
    put(removed.sendTable, removed.sends);
    if (done && db.commit())
        return true;
    db.rollback();
    return false;
}

QString SqlDataManager::outsidePersonsProjects(const QString &column) const
{
    // Before the database has projects there is nothing to leave out
    if (!db.record(QStringLiteral("Annotations")).contains(QStringLiteral("ProjectID")))
        return QString();
    return QStringLiteral(" AND IFNULL(%1, 0) NOT IN (SELECT ProjectID FROM Projects WHERE OriginPackID IS NULL)")
        .arg(column);
}

QString SqlDataManager::sendTable() const
{
    return db.tables().contains(QStringLiteral("ProjectSendHistory")) ? QStringLiteral("ProjectSendHistory")
                                                                     : QStringLiteral("SendHistory");
}

bool SqlDataManager::sendHistoryHasProjects() const
{
    return sendTable() != QLatin1String("SendHistory");
}

std::optional<int> SqlDataManager::sendProject(const QString &fileHash)
{
    if (!sendHistoryHasProjects())
        return std::nullopt;
    int project = m_project.value_or(0);
    QSqlQuery query(db);
    if (!m_project) {
        query.prepare(QStringLiteral("SELECT MIN(Annotations.ProjectID) FROM Annotations "
                                     "JOIN Files ON Files.FileID = Annotations.FileID WHERE Files.FileHash = ?")
                      + outsidePersonsProjects(QStringLiteral("Annotations.ProjectID")));
        query.addBindValue(fileHash);
        if (query.exec() && query.next())
            project = query.value(0).toInt();
        // Its boxes may all be deleted: what was sent of it is still that project's
        if (project == 0) {
            query.prepare(QStringLiteral("SELECT MIN(ProjectID) FROM ProjectSendHistory "
                                         "WHERE FileHash = ? AND ProjectID <> 0")
                          + outsidePersonsProjects(QStringLiteral("ProjectID")));
            query.addBindValue(fileHash);
            if (query.exec() && query.next())
                project = query.value(0).toInt();
        }
        // The history the photo had before it had a project becomes that project's
        if (project != 0) {
            query.prepare(QStringLiteral("UPDATE OR IGNORE ProjectSendHistory SET ProjectID = ? "
                                         "WHERE FileHash = ? AND ProjectID = 0"));
            query.addBindValue(project);
            query.addBindValue(fileHash);
            if (!query.exec())
                qWarning() << "Send history not moved into the project:" << query.lastError().text();
        }
    }
    return project;
}

QString SqlDataManager::sendRowsCondition() const
{
    // A row alone does not put a photo into the project: the photo has to be in it
    return m_project ? QStringLiteral("AND SendHistory.ProjectID = %1 AND EXISTS (SELECT 1 FROM ProjectPhotos "
                                      "WHERE ProjectPhotos.FileID = SendHistory.FileID "
                                      "AND ProjectPhotos.ProjectID = %1)").arg(*m_project)
                     : outsidePersonsProjects(QStringLiteral("SendHistory.ProjectID"));
}

QString SqlDataManager::sendProjectCondition(const QString &fileHash)
{
    const std::optional<int> project = sendProject(fileHash);
    return project ? QStringLiteral(" AND ProjectID = %1").arg(*project) : QString();
}

// A new annotation belongs to the current project, else to the project of its model pack. With
// neither, the next start gives it one.
void SqlDataManager::joinProject(int annotationId)
{
    if (!db.record(QStringLiteral("Annotations")).contains(QStringLiteral("ProjectID")))
        return;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) SELECT ProjectID, "
                                 "FileID FROM Annotations WHERE AnnotationID = ? AND ProjectID IS NOT NULL"));
    query.addBindValue(annotationId);
    if (!query.exec())
        qWarning() << "Photo not added to the project:" << query.lastError().text();

    if (!sendHistoryHasProjects())
        return;
    query.prepare(QStringLiteral("SELECT Files.FileHash, Annotations.ProjectID FROM Annotations "
                                 "JOIN Files ON Files.FileID = Annotations.FileID "
                                 "WHERE AnnotationID = ? AND Annotations.ProjectID IS NOT NULL"));
    query.addBindValue(annotationId);
    if (!query.exec() || !query.next())
        return;
    const QString hash = query.value(0).toString();
    const int project = query.value(1).toInt();
    // A project a person opened starts its own history; the pack's own takes what was there
    if (!m_project) {
        query.prepare(QStringLiteral("UPDATE OR IGNORE ProjectSendHistory SET ProjectID = ? "
                                     "WHERE FileHash = ? AND ProjectID = 0"));
        query.addBindValue(project);
        query.addBindValue(hash);
        if (!query.exec())
            qWarning() << "Send history not moved into the project:" << query.lastError().text();
    }
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO ProjectSendHistory (FileID, FileHash, SendFileName, ProjectID) "
                                 "SELECT FileID, FileHash, SendFileName, ? FROM ProjectSendHistory "
                                 "WHERE FileHash = ? LIMIT 1"));
    query.addBindValue(project);
    query.addBindValue(hash);
    if (!query.exec())
        qWarning() << "No send history for the project:" << query.lastError().text();
}

bool SqlDataManager::addAnnotation(const AnnotationRecord &annotationRecord)
{
    // The project is written with the box: a box without one would go to its pack's project
    const bool inProjects = db.record(QStringLiteral("Annotations")).contains(QStringLiteral("ProjectID"));
    QStringList columns{"UserID", "FileID", "AnnotationName", "AnnotationXML", "UpdateDate"};
    QStringList values{"?", "?", "?", "?", "?"};
    if (annotationsHavePackId) {
        columns << "PackID";
        values << "?";
    }
    if (inProjects) {
        columns << "ProjectID";
        values << "IFNULL(?, (SELECT ProjectID FROM Projects WHERE OriginPackID = IFNULL(?, '')))";
    }
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT INTO Annotations (%1) VALUES (%2)")
                      .arg(columns.join(QStringLiteral(", ")), values.join(QStringLiteral(", "))));
    query.addBindValue(annotationRecord.userID);
    query.addBindValue(annotationRecord.fileID);
    query.addBindValue(annotationRecord.annotationName);
    query.addBindValue(annotationRecord.annotationXML);
    query.addBindValue(annotationRecord.updateDate.toString(Qt::ISODate));
    if (annotationsHavePackId)
        query.addBindValue(annotationRecord.packID.isEmpty() ? QVariant() : QVariant(annotationRecord.packID));
    if (inProjects) {
        query.addBindValue(m_project ? QVariant(*m_project) : QVariant());
        query.addBindValue(annotationsHavePackId && !annotationRecord.packID.isEmpty()
                               ? QVariant(annotationRecord.packID) : QVariant());
    }

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }
    joinProject(query.lastInsertId().toInt());
    return true;
}

bool SqlDataManager::updateAnnotation(const AnnotationRecord &annotationRecord)
{
    QSqlQuery query(db);
    query.prepare("UPDATE Annotations SET AnnotationName = ? WHERE AnnotationID = ?");
    query.addBindValue(annotationRecord.annotationName);
    query.addBindValue(annotationRecord.annotationID);

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }
    return true;
}

bool SqlDataManager::deleteAnnotation(const QString &annotationID)
{
    QSqlQuery query(db);
    query.prepare("DELETE FROM Annotations WHERE AnnotationID = ?");
    query.addBindValue(annotationID);

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }
    return true;
}

bool SqlDataManager::deleteAnnotationsByFileId(const QString &fileId) {
    QSqlQuery query(db);
    query.prepare("DELETE FROM Annotations WHERE FileID = ?" + projectCondition());
    query.addBindValue(fileId);

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }
    return true;
}

// File History methods
int SqlDataManager::insertIntoFilesHistory(const FileHistoryRecord &fileHistoryRecord)
{
    QSqlQuery query(db);
    query.prepare("INSERT INTO FilesHistory (UserID, FileID, Action, ActionDate) VALUES (?, ?, ?, ?)");
    query.addBindValue(fileHistoryRecord.userID);
    query.addBindValue(fileHistoryRecord.fileID);
    query.addBindValue(fileHistoryRecord.action);
    query.addBindValue(fileHistoryRecord.actionDate.toString(Qt::ISODate));

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }
    error = query.lastError();
    return query.lastInsertId().toInt();
}

// Annotation History methods using AnnotationsHistoryRecord
bool SqlDataManager::insertIntoAnnotationsHistory(const AnnotationsHistoryRecord &record)
{
    QSqlQuery query(db);
    query.prepare("INSERT INTO AnnotationsHistory (UserID, AnnotationID, Action, ActionDate) VALUES (?, ?, ?, ?)");
    query.addBindValue(record.userID);
    query.addBindValue(record.annotationID);
    query.addBindValue(record.action);
    query.addBindValue(record.actionDate.toString(Qt::ISODate));

    if (!query.exec()) {
        qDebug() << "Error inserting into AnnotationsHistory: " << query.lastError().text();
        return false;
    }
    return true;
}

AnnotationRecord SqlDataManager::getAnnotationByHash(const QString &hash) {
    QSqlQuery query(db);
    query.prepare("SELECT * FROM Annotations WHERE FileID = (SELECT FileID FROM Files WHERE FileHash = ?)"
                  + projectCondition());
    query.addBindValue(hash);

    AnnotationRecord annotationRecord;

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return annotationRecord;
    }
    if (query.next()) {
        annotationRecord.annotationID = query.value("AnnotationID").toInt();
        annotationRecord.userID = query.value("UserID").toInt();
        annotationRecord.fileID = query.value("FileID").toInt();
        annotationRecord.annotationName = query.value("AnnotationName").toString();
        annotationRecord.annotationXML = query.value("AnnotationXML").toString();
        annotationRecord.updateDate = QDateTime::fromString(query.value("UpdateDate").toString(), Qt::ISODate);
        annotationRecord.packID = query.value("PackID").toString();
    }
    return annotationRecord;
}

bool SqlDataManager::updateAnnotationByFileId(const AnnotationRecord &annotationRecord) {
    QSqlQuery query(db);
    query.prepare("UPDATE Annotations SET AnnotationName = ?, AnnotationXML = ?, UpdateDate = ? WHERE fileId = ? and UserID = ?" + projectCondition());
    query.addBindValue(annotationRecord.annotationName);
    query.addBindValue(annotationRecord.annotationXML);
    query.addBindValue(annotationRecord.updateDate.toString(Qt::ISODate));
    query.addBindValue(annotationRecord.fileID);
    query.addBindValue(annotationRecord.userID);

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return false;
    }    return true;
}

std::optional<QString> SqlDataManager::annotationPackId(int fileId, const QString &bundledPackId)
{
    QSqlQuery query(db);
    query.prepare((annotationsHavePackId ? QStringLiteral("SELECT PackID FROM Annotations WHERE FileID = ?")
                                         : QStringLiteral("SELECT NULL FROM Annotations WHERE FileID = ?"))
                  + projectCondition());
    query.addBindValue(fileId);
    if (!query.exec() || !query.next())
        return std::nullopt;
    return query.value(0).isNull() ? bundledPackId : query.value(0).toString();
}

bool SqlDataManager::assignPackToUnmarkedAnnotations(const QString &packId)
{
    QSqlQuery query(db);
    query.prepare("UPDATE Annotations SET PackID = ? WHERE PackID IS NULL");
    query.addBindValue(packId);
    if (!query.exec()) {
        qDebug() << "assignPackToUnmarkedAnnotations SQL error:" << query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() > 0)
        qDebug() << "Annotations made before model packs could be switched, marked as" << packId << ":" << query.numRowsAffected();
    return true;
}

QByteArray SqlDataManager::getPredictionsByFileId(int fileId)
{
    QByteArray annotationXMLByteArray;

    QSqlQuery query(db);
    query.prepare("SELECT AnnotationXML FROM Annotations WHERE FileID = ?" + projectCondition());
    query.addBindValue(fileId); // Or the FileID corresponding to this hash

    if (!query.exec()) {
        qDebug() << "SQL Error:" << query.lastError().text();
        return annotationXMLByteArray;
    }
    if (query.next()) {
        QString annotationXML = query.value(0).toString();
        annotationXMLByteArray = annotationXML.toUtf8();
    }

    return annotationXMLByteArray;
}

QString SqlDataManager::cachedFileHashForPath(const QString &path, qint64 size, qint64 mtimeMs)
{
    if (path.isEmpty() || size < 0)
        return {};
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "SELECT FileHash FROM FilePathHash WHERE Path = :path AND Size = :size AND MtimeMs = :mtime"));
    query.bindValue(QStringLiteral(":path"), path);
    query.bindValue(QStringLiteral(":size"), size);
    query.bindValue(QStringLiteral(":mtime"), mtimeMs);
    if (!query.exec()) {
        qDebug() << "FilePathHash select failed:" << query.lastError();
        return {};
    }
    if (query.next())
        return query.value(0).toString();
    return {};
}

void SqlDataManager::storeFileHashForPath(const QString &path, qint64 size, qint64 mtimeMs,
                                          const QString &hash)
{
    if (path.isEmpty() || hash.isEmpty() || size < 0)
        return;
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO FilePathHash (Path, Size, MtimeMs, FileHash) "
        "VALUES (:path, :size, :mtime, :hash)"));
    query.bindValue(QStringLiteral(":path"), path);
    query.bindValue(QStringLiteral(":size"), size);
    query.bindValue(QStringLiteral(":mtime"), mtimeMs);
    query.bindValue(QStringLiteral(":hash"), hash);
    if (!query.exec())
        qDebug() << "FilePathHash store failed:" << query.lastError();
}

QString SqlDataManager::getDatabaseVersion() {
    QString version;
    QSqlQuery query(db);
    if (query.exec(QStringLiteral("SELECT version FROM schema_version")) && query.next()) {
        version = query.value(0).toString();
    }
    return version;
}

void SqlDataManager::setDatabaseVersion(const QString& newVersion) {
    QSqlQuery query(db);

    // First, we check if there is any version set
    query.exec("SELECT COUNT(*) FROM schema_version");
    if (query.next() && query.value(0).toInt() == 0) {
        // If there are no rows, we insert the new version
        query.prepare("INSERT INTO schema_version (version) VALUES (:version)");
    } else {
        // If there is already a row, we update it
        query.prepare("UPDATE schema_version SET version = :version WHERE version IS NOT NULL");
    }
    query.bindValue(":version", newVersion);
    if (!query.exec()) {
        qDebug() << "Error updating schema_version:" << query.lastError();
    }
}

void SqlDataManager::saveImagePathsToDatabase(const QString& originalPath, const QString& resizedPath) {
    // Implement the logic to save the paths to the database
}

std::optional<QString> SqlDataManager::backupDatabase() {
    const QString originalDbPath = db.databaseName();
    auto opt = ::backupDatabase(originalDbPath);
    if (!opt) {
        qDebug() << "Failed to backup the database";
    } else {
        qDebug() << "Database backed up successfully: " << opt.value();
    }
    return opt;
}

int SqlDataManager::addObject(const ObjectInfo &objectInfo)
{
    int objectId = -1;
    QSqlQuery query(db);
    query.prepare("INSERT INTO Objects (Class, Name, Description) VALUES (?, ?, ?)");
    query.addBindValue(objectInfo.objectClass);
    query.addBindValue(objectInfo.name);
    query.addBindValue(objectInfo.description);

    if (!query.exec()) {
        qDebug() << "Error adding object: " << query.lastError().text();
    } else {
        objectId = query.lastInsertId().toInt();
    }

    return objectId;
}

bool SqlDataManager::deleteObject(int objectClass)
{
    QSqlQuery query(db);
    query.prepare("DELETE FROM Objects WHERE Class = ?");
    query.addBindValue(objectClass);

    bool result = query.exec();
    if (!result) {
        qDebug() << "Error deleting object: " << query.lastError().text();
    }

    return result;
}

ObjectInfo SqlDataManager::selectObject(int objectClass)
{
    QSqlQuery query(db);
    ObjectInfo objectInfo;

    query.prepare("SELECT Class, Name, Description FROM Objects WHERE Class = ?");
    query.addBindValue(objectClass);

    if (query.exec()) {
        if (query.next()) {
            objectInfo.objectClass = query.value("Class").toInt();
            objectInfo.name = query.value("Name").toString();
            objectInfo.description = query.value("Description").toString();
        }
    } else {
        qDebug() << "Error selecting object: " << query.lastError().text();
    }

    return objectInfo;
}

bool SqlDataManager::updateObject(int objectClass, const QString& name, const QString& description)
{
    if (objectClass < 0) {
        qDebug() << "Invalid object class provided for update.";
        return false;
    }

    QStringList updateParts;
    if (!name.isEmpty()) updateParts << "Name = :name";
    if (!description.isEmpty()) updateParts << "Description = :description";

    if (updateParts.isEmpty()) {
        qDebug() << "No fields provided for update.";
        return false; // Nothing to update
    }

    QString sqlQuery = QString("UPDATE Objects SET %1 WHERE Class = :objectClass").arg(updateParts.join(", "));
    QSqlQuery query(db);
    query.prepare(sqlQuery);

    if (!name.isEmpty()) query.bindValue(":name", name);
    if (!description.isEmpty()) query.bindValue(":description", description);
    query.bindValue(":objectClass", objectClass);

    bool result = query.exec();
    if (!result) {
        qDebug() << "Error updating object: " << query.lastError().text();
    }

    return result;
}

QVariantMap SqlDataManager::fetchAllObjects() {
    QVariantMap objectsMap;

    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT Class, Name FROM Objects")))
        return objectsMap;
    while (query.next()) {
        int objectClass = query.value("Class").toInt();
        QString name = query.value("Name").toString();
        // Assuming class numbers are unique, directly map class to name
        objectsMap[QString::number(objectClass)] = name;
    }

    return objectsMap;
}

QList<QByteArray> SqlDataManager::fetchAnnotationXmlOfPack(const QString &packId, const QString &bundledPackId, int *others) {
    QList<QByteArray> annotations;
    *others = 0;

    QSqlQuery query(db);
    // An open project is exported whole: its boxes share one list of classes, whatever pack made them
    if (m_project) {
        if (!query.exec(QStringLiteral("SELECT AnnotationXML FROM Annotations WHERE ProjectID = %1 "
                                       "ORDER BY UpdateDate, AnnotationID").arg(*m_project))) {
            qDebug() << "fetchAnnotationXmlOfPack SQL error:" << query.lastError().text();
            return annotations;
        }
        while (query.next())
            annotations.append(query.value(0).toByteArray());
        return annotations;
    }
    const QString sql = annotationsHavePackId
        ? QStringLiteral("SELECT AnnotationXML, PackID FROM Annotations WHERE 1%1 ORDER BY UpdateDate, AnnotationID")
              .arg(projectCondition())
        : QStringLiteral("SELECT AnnotationXML, NULL FROM Annotations WHERE 1%1 ORDER BY UpdateDate, AnnotationID")
              .arg(projectCondition());
    if (!query.exec(sql)) {
        qDebug() << "fetchAnnotationXmlOfPack SQL error:" << query.lastError().text();
        return annotations;
    }
    while (query.next()) {
        const QString pack = query.value(1).isNull() ? bundledPackId : query.value(1).toString();
        if (pack == packId)
            annotations.append(query.value(0).toString().toUtf8());
        else
            ++*others;
    }

    return annotations;
}

QVariantList SqlDataManager::fetchObjectsNames() {
    QVariantList objectsList;

    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT name FROM Objects")))
        return objectsList;
    while (query.next()) {
        QVariantMap object;
        object["name"] = query.value(0).toString();
        objectsList.append(object);
    }

    return objectsList;
}

std::optional<SendHistoryRecord> SqlDataManager::fillSendHistoryRecordFromQuery(const QSqlQuery& query) {
    if (query.isValid()) {
        SendHistoryRecord record;
        record.sendID = query.value("SendID").toInt();
        record.fileID = query.value("FileID").toInt();
        record.fileHash = query.value("FileHash").toString();
        record.sendFileName = query.value("SendFileName").toString();
        record.sendFileDate = query.value("SendFileDate").toDateTime();
        record.sendFileStatus = query.value("SendFileStatus").toInt();
        record.sendFileComment = query.value("SendFileComment").toString();
        record.sendAnnotationDate = query.value("SendAnnotationDate").toDateTime();
        record.sendAnnotationStatus = query.value("SendAnnotationStatus").toInt();
        record.sendAnnotationComment = query.value("SendAnnotationComment").toString();
        return record;
    }
    return std::nullopt;
}

std::optional<SendHistoryRecord> SqlDataManager::selectSendHistoryRecordByFileHash(const QString& fileHash) {
    QSqlQuery query(db);
    query.prepare("SELECT SendID, FileID, FileHash, SendFileName, SendFileDate, SendFileStatus, SendFileComment, SendAnnotationDate, SendAnnotationStatus, SendAnnotationComment "
                  "FROM " + sendTable() + " WHERE FileHash = :FileHash" + sendProjectCondition(fileHash));
    query.bindValue(":FileHash", fileHash);

    if (!query.exec()) {
        qDebug() << "Select SendHistory record by fileHash failed:" << query.lastError();
        return std::nullopt;
    }

    if (query.next()) {
        return fillSendHistoryRecordFromQuery(query);
    }

    return std::nullopt;
}

bool SqlDataManager::insertSendHistoryIfAbsent(const SendHistoryRecord& record) {
    QSqlQuery query(db);
    const std::optional<int> project = sendProject(record.fileHash);
    const QString into = project ? QStringLiteral(", ProjectID") : QString();
    const QString value = project ? QStringLiteral(", %1").arg(*project) : QString();
    const QString key = project ? QStringLiteral("FileHash, ProjectID") : QStringLiteral("FileHash");
    query.prepare("INSERT INTO " + sendTable() + " (FileID, FileHash, SendFileName, SendFileDate, SendFileStatus, SendFileComment, SendAnnotationDate, SendAnnotationStatus, SendAnnotationComment" + into + ") "
                  "VALUES (:FileID, :FileHash, :SendFileName, :SendFileDate, :SendFileStatus, :SendFileComment, :SendAnnotationDate, :SendAnnotationStatus, :SendAnnotationComment" + value + ") "
                  "ON CONFLICT(" + key + ") DO NOTHING");
    query.bindValue(":FileID", record.fileID);
    query.bindValue(":FileHash", record.fileHash);
    query.bindValue(":SendFileName", record.sendFileName);
    query.bindValue(":SendFileDate", record.sendFileDate);
    query.bindValue(":SendFileStatus", record.sendFileStatus == -1 ? QVariant() : record.sendFileStatus);
    query.bindValue(":SendFileComment", record.sendFileComment);
    query.bindValue(":SendAnnotationDate", record.sendAnnotationDate);
    query.bindValue(":SendAnnotationStatus", record.sendAnnotationStatus == -1 ? QVariant() : record.sendAnnotationStatus);
    query.bindValue(":SendAnnotationComment", record.sendAnnotationComment);

    if (!query.exec()) {
        qDebug() << "Insert SendHistory if absent failed:" << query.lastError();
        return false;
    }

    return true;
}

bool SqlDataManager::insertOrUpdateSendHistoryRecord(const SendHistoryRecord& record) {
    QSqlQuery query(db);
    const std::optional<int> project = sendProject(record.fileHash);
    const QString into = project ? QStringLiteral(", ProjectID") : QString();
    const QString value = project ? QStringLiteral(", %1").arg(*project) : QString();
    const QString key = project ? QStringLiteral("FileHash, ProjectID") : QStringLiteral("FileHash");
    query.prepare("INSERT INTO " + sendTable() + " (FileID, FileHash, SendFileName, SendFileDate, SendFileStatus, SendFileComment, SendAnnotationDate, SendAnnotationStatus, SendAnnotationComment" + into + ") "
                  "VALUES (:FileID, :FileHash, :SendFileName, :SendFileDate, :SendFileStatus, :SendFileComment, :SendAnnotationDate, :SendAnnotationStatus, :SendAnnotationComment" + value + ") "
                  "ON CONFLICT(" + key + ") DO UPDATE SET "
                  "SendFileName = excluded.SendFileName, "
                  "SendFileDate = excluded.SendFileDate, "
                  "SendFileStatus = excluded.SendFileStatus, "
                  "SendFileComment = excluded.SendFileComment, "
                  "SendAnnotationDate = excluded.SendAnnotationDate, "
                  "SendAnnotationStatus = excluded.SendAnnotationStatus, "
                  "SendAnnotationComment = excluded.SendAnnotationComment");
    query.bindValue(":FileID", record.fileID);
    query.bindValue(":FileHash", record.fileHash);
    query.bindValue(":SendFileName", record.sendFileName);
    query.bindValue(":SendFileDate", record.sendFileDate);
    query.bindValue(":SendFileStatus", record.sendFileStatus == -1 ? QVariant() : record.sendFileStatus);
    query.bindValue(":SendFileComment", record.sendFileComment);
    query.bindValue(":SendAnnotationDate", record.sendAnnotationDate);
    query.bindValue(":SendAnnotationStatus", record.sendAnnotationStatus == -1 ? QVariant() : record.sendAnnotationStatus);
    query.bindValue(":SendAnnotationComment", record.sendAnnotationComment);

    if (!query.exec()) {
        qDebug() << "Insert or update SendHistory record failed:" << query.lastError();
        return false;
    }

    return true;
}

bool SqlDataManager::updateFileSendByHash(const QString& fileHash, const SendHistoryRecord& record) {
    if (record.fileHash.isEmpty() || record.sendFileName.isEmpty() || record.sendFileStatus == -1) {
        qDebug() << "Mandatory fields are not set in SendHistoryRecord";
        return false;
    }

    qDebug() << "Updating SendHistory, record: " << record.toString();
    QSqlQuery query(db);
    query.prepare("UPDATE " + sendTable() + " SET SendFileName = :SendFileName, SendFileDate = :SendFileDate, SendFileStatus = :SendFileStatus, SendFileComment = :SendFileComment "
                  "WHERE FileHash = :FileHash" + sendProjectCondition(fileHash));
    query.bindValue(":FileHash", fileHash);
    query.bindValue(":SendFileName", record.sendFileName);
    query.bindValue(":SendFileDate", record.sendFileDate);
    query.bindValue(":SendFileStatus", record.sendFileStatus >= 0 ? record.sendFileStatus : QVariant()); // check is not needed, but let it be if there will be some changes in the initial check
    query.bindValue(":SendFileComment", record.sendFileComment);

    if (!query.exec()) {
        qDebug() << "Update file information by hash failed:" << query.lastError();
        return false;
    }

    int rowsAffected = query.numRowsAffected();
    if (rowsAffected > 0) {
        qDebug() << "Updated" << rowsAffected << "records in SendHistory for hash:" << fileHash;
        return true;
    } else {
        qDebug() << "No records updated for hash:" << fileHash << ". Ensure the FileHash exists in SendHistory.";
        return false;
    }
}

bool SqlDataManager::updateAnnotationSendByHash(const QString& fileHash, const SendHistoryRecord& record) {
    if (fileHash.isEmpty() || record.sendAnnotationDate.isNull() || record.sendAnnotationStatus < 0) {
        qDebug() << "Mandatory fields are not set for updating SendHistory record.";
        return false;
    }

    QSqlQuery query(db);
    query.prepare("UPDATE " + sendTable() + " SET SendAnnotationDate = :SendAnnotationDate, SendAnnotationStatus = :SendAnnotationStatus, SendAnnotationComment = :SendAnnotationComment "
                  "WHERE FileHash = :FileHash" + sendProjectCondition(fileHash));
    query.bindValue(":FileHash", fileHash);
    query.bindValue(":SendAnnotationDate", record.sendAnnotationDate);
    query.bindValue(":SendAnnotationStatus", record.sendAnnotationStatus >= 0 ? record.sendAnnotationStatus : QMetaType::Int); // Convert -1 to NULL for SQL
    query.bindValue(":SendAnnotationComment", !record.sendAnnotationComment.isEmpty() ? record.sendAnnotationComment : QVariant());

    if (!query.exec()) {
        qDebug() << "Update annotation information by hash failed:" << query.lastError();
        return false;
    } else {
        int numRowsAffected = query.numRowsAffected();
        qDebug() << "Updated" << numRowsAffected << "records in SendHistory for hash:" << fileHash;
        return numRowsAffected > 0;
    }
}


std::vector<std::pair<QString, QString>> SqlDataManager::selectUnsentFiles(int limit) {
    QSqlQuery query(db);
    QString queryString = "SELECT Files.FileName, SendHistory.FileHash "
                          "FROM " + sendTable() + " AS SendHistory "
                          "JOIN Files ON SendHistory.FileID = Files.FileID "
                          "WHERE SendHistory.SendFileDate IS NULL ";
    if (sendHistoryHasProjects())
        queryString += sendRowsCondition() + QLatin1Char(' ');

    if (limit > 0) {
        queryString += "LIMIT " + QString::number(limit);
    }

    query.prepare(queryString);

    std::vector<std::pair<QString, QString>> unsentFiles;

    if (!query.exec()) {
        qDebug() << "Select unsent files failed:" << query.lastError();
        return unsentFiles;
    }

    while (query.next()) {
        QString fileName = query.value(0).toString();
        QString fileHash = query.value(1).toString();
        unsentFiles.push_back(std::make_pair(fileName, fileHash));
    }

    return unsentFiles;
}

bool SqlDataManager::updateFileUpdateDate(const QString &fileHash, const QDateTime &updateDate) {
    QSqlQuery query(db);
    // Prepare the SQL query to update the UpdateDate for a file identified by its hash
    query.prepare("UPDATE Files SET UpdateDate = :updateDate WHERE FileHash = :fileHash");
    query.bindValue(":updateDate", updateDate);
    query.bindValue(":fileHash", fileHash);

    // Execute the query and check for errors
    if (!query.exec()) {
        qDebug() << "Failed to update UpdateDate in Files table for file hash" << fileHash << ":" << query.lastError().text();
        return false; // Return false if the query execution failed
    }

    return true; // Return true if the update was successful
}

QDateTime SqlDataManager::fileUpdateDateForHash(const QString &fileHash) {
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT UpdateDate FROM Files WHERE FileHash = ?"));
    query.addBindValue(fileHash);
    if (!query.exec() || !query.next())
        return {};
    return QDateTime::fromString(query.value(0).toString(), Qt::ISODate);
}

int SqlDataManager::fileIdForFileName(const QString &fileName) {
    if (fileName.isEmpty())
        return -1;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT FileID FROM Files WHERE FileName = ?"));
    query.addBindValue(fileName);
    if (query.exec() && query.next())
        return query.value(0).toInt();
    // Session paths are often file:// URLs while Files.FileName may be the local path.
    const QString local = QUrl(fileName).isLocalFile() ? QUrl(fileName).toLocalFile() : fileName;
    if (local != fileName) {
        query.prepare(QStringLiteral("SELECT FileID FROM Files WHERE FileName = ?"));
        query.addBindValue(local);
        if (query.exec() && query.next())
            return query.value(0).toInt();
    }
    const QString base = QFileInfo(local).fileName();
    if (!base.isEmpty()) {
        query.prepare(QStringLiteral("SELECT FileID FROM Files WHERE FileName LIKE ?"));
        query.addBindValue(QStringLiteral("%/") + base);
        if (query.exec() && query.next())
            return query.value(0).toInt();
        query.prepare(QStringLiteral("SELECT FileID FROM Files WHERE FileName = ?"));
        query.addBindValue(base);
        if (query.exec() && query.next())
            return query.value(0).toInt();
    }
    return -1;
}

QStringList SqlDataManager::orderPathsByFileId(const QStringList &paths) {
    struct Row {
        int fileId = -1;
        int index = 0;
        QString path;
    };
    QVector<Row> rows;
    rows.reserve(paths.size());
    for (int i = 0; i < paths.size(); ++i) {
        Row row;
        row.index = i;
        row.path = paths.at(i);
        row.fileId = fileIdForFileName(paths.at(i));
        rows.push_back(row);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        const bool aKnown = a.fileId >= 0;
        const bool bKnown = b.fileId >= 0;
        if (aKnown != bKnown)
            return aKnown; // known ids first
        if (aKnown && a.fileId != b.fileId)
            return a.fileId < b.fileId;
        return a.index < b.index;
    });
    QStringList out;
    out.reserve(rows.size());
    for (const Row &row : rows)
        out.append(row.path);
    return out;
}

QString SqlDataManager::withBoxesCondition() const
{
    return QStringLiteral(" AND ((SendHistory.SendAnnotationStatus = ") + QString::number(sendStatus::succeeded)
           + QStringLiteral(" AND IFNULL(SendHistory.SendAnnotationComment, '') <> '%1')").arg(sendStatus::nothingToSend)
           + QStringLiteral(" OR EXISTS (SELECT 1 FROM Annotations WHERE Annotations.FileID = Files.FileID")
           + projectCondition() + QStringLiteral(" AND AnnotationXML LIKE '%<object>%'))");
}

QList<QPair<QString, QString>> SqlDataManager::selectUnsentFullImages(const QString &bundledPackId,
                                                                      const int limit,
                                                                      bool onlyBundledPack,
                                                                      bool withBoxesOnly) {
    QList<QPair<QString, QString>> unsentImages;

    // Status-based selection (C7/C10): never sent, last attempt failed/rescheduled, incomplete
    // photo-only success, or Annotations.UpdateDate newer than the last good annotation send.
    // Files.UpdateDate is the capture/insert time and must NOT select a photo by itself.
    QSqlQuery query(db);
    QString queryString = QStringLiteral(R"(
        SELECT Files.FileName, Files.FileHash
        FROM Files
        INNER JOIN %7 AS SendHistory ON Files.FileID = SendHistory.FileID
        LEFT JOIN (
            SELECT FileID, MAX(UpdateDate) AS BoxesUpdateDate
            FROM Annotations WHERE 1 %5
            GROUP BY FileID
        ) Boxes ON Boxes.FileID = Files.FileID
        WHERE (
            (SendHistory.SendFileStatus IS NULL AND SendHistory.SendAnnotationStatus IS NULL)
            OR SendHistory.SendFileStatus IN (%1, %2)
            OR SendHistory.SendAnnotationStatus IN (%1, %2)
            OR (SendHistory.SendFileStatus = %3 AND SendHistory.SendAnnotationStatus IS NULL)
            OR (
                Boxes.BoxesUpdateDate IS NOT NULL
                AND SendHistory.SendAnnotationStatus = %3
                AND SendHistory.SendAnnotationDate IS NOT NULL
                AND Boxes.BoxesUpdateDate > SendHistory.SendAnnotationDate
            )
        )
        %4
        %6
        GROUP BY Files.FileID
        -- A photo that failed goes last: one the server refuses must not hold back the new ones
        ORDER BY COALESCE(MAX(SendHistory.SendFileStatus IN (%1, %2)
                              OR SendHistory.SendAnnotationStatus IN (%1, %2)), 0),
                 Files.FileID
        LIMIT :limit
    )")
                             .arg(sendStatus::rescheduled)
                             .arg(sendStatus::failed)
                             .arg(sendStatus::succeeded);
    // Without the PackID column every annotation counts as the bundled pack's
    const bool filterPack = onlyBundledPack && annotationsHavePackId;
    queryString = queryString.arg(filterPack ? QStringLiteral(R"(
        AND NOT EXISTS (SELECT 1 FROM Annotations
                        WHERE Annotations.FileID = Files.FileID
                        AND COALESCE(Annotations.PackID, :bundled) <> :bundled%1) -- annotated with another model pack
        )").arg(projectCondition()) : QString());

    QString rowsCondition = sendHistoryHasProjects() ? sendRowsCondition() : QString();
    if (withBoxesOnly)
        rowsCondition += withBoxesCondition();
    queryString = queryString.arg(projectCondition(), rowsCondition, sendTable());

    query.prepare(queryString);
    query.bindValue(":limit", limit);
    if (filterPack) {
        // A null QString binds as SQL NULL, and "<> NULL" matches nothing; no bundled pack is ''
        query.bindValue(":bundled", bundledPackId.isNull() ? QStringLiteral("") : bundledPackId);
    }

    if (!query.exec()) {
        qDebug() << "Error selecting unsent or updated full images:" << query.lastError();
        return unsentImages; // Return the empty list if there's a query execution error
    }
    qDebug() << "selected for update";
    while (query.next()) {
        QString fileName = query.value(0).toString();
        QString fileHash = query.value(1).toString();
        qDebug() << fileName << "|" << fileHash;
        unsentImages.append(qMakePair(fileName, fileHash));
    }

    return unsentImages;
}

void SqlDataManager::joinOpenProject(int fileId)
{
    if (!m_project || fileId <= 0)
        return;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) VALUES (?, ?)"));
    query.addBindValue(*m_project);
    query.addBindValue(fileId);
    if (!query.exec())
        qWarning() << "Photo not added to the project:" << query.lastError().text();
}

QString SqlDataManager::hashOfPhotoFile(const QString &path) const
{
    QSqlQuery query(db);
    // The open project's photo of that path first, and of several the newest
    query.prepare(QStringLiteral(
        "SELECT Files.FileHash FROM Files LEFT JOIN ProjectPhotos ON ProjectPhotos.FileID = Files.FileID "
        "AND ProjectPhotos.ProjectID = ? WHERE Files.FileName = ? "
        "ORDER BY ProjectPhotos.FileID IS NULL, Files.FileID DESC LIMIT 1"));
    query.addBindValue(m_project.value_or(0));
    query.addBindValue(path);
    if (!query.exec())
        qWarning() << "Photo not looked up by its path:" << query.lastError().text();
    return query.next() ? query.value(0).toString() : QString();
}

QStringList SqlDataManager::photosOfProject() const
{
    QStringList paths;
    if (!m_project)
        return paths;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    query.prepare(QStringLiteral("SELECT Files.FileName FROM ProjectPhotos JOIN Files ON Files.FileID = "
                                 "ProjectPhotos.FileID WHERE ProjectPhotos.ProjectID = ? ORDER BY Files.FileID"));
    query.addBindValue(*m_project);
    if (!query.exec())
        qWarning() << "Photos of the project not read:" << query.lastError().text();
    while (query.next())
        paths.append(query.value(0).toString());
    return paths;
}

namespace {

const QString dayOfPhoto = QStringLiteral("COALESCE(substr(Files.UpdateDate, 1, 10), '')");

} // namespace

QString SqlDataManager::listedPhotos(PhotoFilter filter) const
{
    QString sql = QStringLiteral(" FROM ProjectPhotos JOIN Files ON Files.FileID = ProjectPhotos.FileID"
                                 " WHERE ProjectPhotos.ProjectID = %1").arg(m_project.value_or(0));
    const QString ofPhoto = QStringLiteral(" FROM Annotations WHERE Annotations.FileID = Files.FileID")
                            + projectCondition();
    const QString hasBoxes = QStringLiteral("EXISTS (SELECT 1") + ofPhoto
                             + QStringLiteral(" AND AnnotationXML LIKE '%<object>%')");
    if (filter == PhotosWithoutBoxes)
        return sql + QStringLiteral(" AND NOT ") + hasBoxes;
    if (filter == PhotosWithBoxes)
        return sql + QStringLiteral(" AND ") + hasBoxes;
    if (filter != PhotosNotSent)
        return sql;
    // Sent: for a photo with boxes the server accepted boxes no older than those it has now; one
    // without boxes went as a file, and was not emptied since
    const QString accepted = QStringLiteral("IFNULL(SendHistory.SendAnnotationStatus, -1) = %1").arg(sendStatus::succeeded);
    const QString changed = QStringLiteral("(SELECT COALESCE(MAX(UpdateDate), '')") + ofPhoto + QStringLiteral(")");
    return sql + QStringLiteral(" AND NOT EXISTS (SELECT 1 FROM ") + sendTable()
           + QStringLiteral(" AS SendHistory WHERE SendHistory.FileID = Files.FileID ")
           + (sendHistoryHasProjects() ? sendRowsCondition() : QString())
           + QStringLiteral(" AND CASE WHEN ") + hasBoxes + QStringLiteral(" THEN ") + accepted
           + QStringLiteral(" AND (SendHistory.SendAnnotationDate IS NULL OR SendHistory.SendAnnotationDate >= ")
           + changed + QStringLiteral(") ELSE IFNULL(SendHistory.SendFileStatus, -1) = %1").arg(sendStatus::succeeded)
           + QStringLiteral(" AND NOT (") + accepted + QStringLiteral(" AND SendHistory.SendAnnotationDate < ")
           + changed + QStringLiteral(") END)");
}

QStringList SqlDataManager::photoPaths(PhotoFilter filter) const
{
    QStringList paths;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT Files.FileName") + listedPhotos(filter)
                    + QStringLiteral(" ORDER BY Files.FileID")))
        qWarning() << "Photos of the filter not read:" << query.lastError().text();
    while (query.next())
        paths.append(query.value(0).toString());
    return paths;
}

QList<QPair<QString, QString>> SqlDataManager::projectImages() const
{
    QList<QPair<QString, QString>> images;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT Files.FileName, Files.FileHash") + listedPhotos(AllPhotos)
                    + QStringLiteral(" ORDER BY Files.FileID")))
        qWarning() << "Photos of the project not read:" << query.lastError().text();
    while (query.next())
        images.append({query.value(0).toString(), query.value(1).toString()});
    return images;
}

int SqlDataManager::countPhotos(PhotoFilter filter) const
{
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT COUNT(*)") + listedPhotos(filter)) || !query.next()) {
        qWarning() << "Photos not counted:" << query.lastError().text();
        return 0;
    }
    return query.value(0).toInt();
}

QList<QPair<QString, int>> SqlDataManager::photoDays(PhotoFilter filter) const
{
    QList<QPair<QString, int>> days;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral("SELECT %1 AS Day, COUNT(*)").arg(dayOfPhoto) + listedPhotos(filter)
                    + QStringLiteral(" GROUP BY Day ORDER BY Day DESC")))
        qWarning() << "Days of the photos not read:" << query.lastError().text();
    while (query.next())
        days.append({query.value(0).toString(), query.value(1).toInt()});
    return days;
}

QList<QPair<QString, int>> SqlDataManager::photosOfDay(PhotoFilter filter, const QString &day, int offset,
                                                       int limit) const
{
    QList<QPair<QString, int>> photos;
    QSqlQuery query(db);
    query.setForwardOnly(true);
    // A box is one object element of the annotation text
    query.prepare(QStringLiteral("SELECT Files.FileName, (SELECT COALESCE(SUM((length(AnnotationXML) - "
                                 "length(replace(AnnotationXML, '<object>', ''))) / length('<object>')), 0) "
                                 "FROM Annotations WHERE Annotations.FileID = Files.FileID%1)").arg(projectCondition())
                  + listedPhotos(filter)
                  + QStringLiteral(" AND %1 = ? ORDER BY Files.FileID DESC LIMIT ? OFFSET ?").arg(dayOfPhoto));
    query.addBindValue(day.isNull() ? QStringLiteral("") : day);
    query.addBindValue(limit);
    query.addBindValue(offset);
    if (!query.exec())
        qWarning() << "Photos of a day not read:" << query.lastError().text();
    while (query.next())
        photos.append({query.value(0).toString(), query.value(1).toInt()});
    return photos;
}

bool SqlDataManager::projectHasPhoto(const QString &fileHash) const
{
    if (!m_project)
        return false;
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT 1 FROM ProjectPhotos JOIN Files ON Files.FileID = ProjectPhotos.FileID "
                                 "WHERE ProjectPhotos.ProjectID = ? AND Files.FileHash = ?"));
    query.addBindValue(*m_project);
    query.addBindValue(fileHash);
    return query.exec() && query.next();
}

void SqlDataManager::adoptPhoto(const QString &path, int projectId)
{
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO ProjectPhotos (ProjectID, FileID) SELECT Projects.ProjectID, Files.FileID "
        "FROM Files JOIN Projects ON Projects.ProjectID = ? WHERE Files.FileName = ? "
        "AND NOT EXISTS (SELECT 1 FROM ProjectPhotos p WHERE p.FileID = Files.FileID)"));
    query.addBindValue(projectId);
    query.addBindValue(path);
    if (!query.exec())
        qWarning() << "Photo not added to the project:" << query.lastError().text();
}

QList<QPair<QString, QString>> SqlDataManager::selectAnnotatedImages()
{
    QList<QPair<QString, QString>> images;
    QSqlQuery query(db);
    // Also a photo whose boxes were all removed after it was sent: the server still has them
    const QString rows = sendHistoryHasProjects() ? sendRowsCondition() : QString();
    if (!query.exec(QStringLiteral("SELECT FileName, FileHash FROM Files WHERE EXISTS "
                                   "(SELECT 1 FROM Annotations WHERE Annotations.FileID = Files.FileID%1 "
                                   "AND AnnotationXML LIKE '%<object>%') "
                                   "OR EXISTS (SELECT 1 FROM %2 AS SendHistory WHERE SendHistory.FileID = Files.FileID %3 "
                                   "AND SendHistory.SendAnnotationStatus = %4 AND EXISTS (SELECT 1 FROM Annotations "
                                   "WHERE Annotations.FileID = Files.FileID%1 "
                                   "AND Annotations.UpdateDate > SendHistory.SendAnnotationDate)) "
                                   "ORDER BY FileID")
                        .arg(projectCondition(), sendTable(), rows, QString::number(sendStatus::succeeded)))) {
        qDebug() << "selectAnnotatedImages SQL error:" << query.lastError().text();
        return images;
    }
    while (query.next())
        images.append(qMakePair(query.value(0).toString(), query.value(1).toString()));
    return images;
}

UploadDestination::SendBreakdownCounts SqlDataManager::selectUnsentSendBreakdown(
    const QString &bundledPackId, const int limit, bool onlyBundledPack, bool withBoxesOnly)
{
    using namespace UploadDestination;
    SendBreakdownCounts counts;

    // Same selection as selectUnsentFullImages; classify each selected FileID by reason.
    QSqlQuery query(db);
    QString queryString = QStringLiteral(R"(
        SELECT
            SendHistory.SendFileStatus,
            SendHistory.SendAnnotationStatus,
            SendHistory.SendAnnotationDate,
            Boxes.BoxesUpdateDate
        FROM Files
        INNER JOIN %7 AS SendHistory ON Files.FileID = SendHistory.FileID
        LEFT JOIN (
            SELECT FileID, MAX(UpdateDate) AS BoxesUpdateDate
            FROM Annotations WHERE 1 %5
            GROUP BY FileID
        ) Boxes ON Boxes.FileID = Files.FileID
        WHERE (
            (SendHistory.SendFileStatus IS NULL AND SendHistory.SendAnnotationStatus IS NULL)
            OR SendHistory.SendFileStatus IN (%1, %2)
            OR SendHistory.SendAnnotationStatus IN (%1, %2)
            OR (SendHistory.SendFileStatus = %3 AND SendHistory.SendAnnotationStatus IS NULL)
            OR (
                Boxes.BoxesUpdateDate IS NOT NULL
                AND SendHistory.SendAnnotationStatus = %3
                AND SendHistory.SendAnnotationDate IS NOT NULL
                AND Boxes.BoxesUpdateDate > SendHistory.SendAnnotationDate
            )
        )
        %4
        %6
        GROUP BY Files.FileID
        LIMIT :limit
    )")
                             .arg(sendStatus::rescheduled)
                             .arg(sendStatus::failed)
                             .arg(sendStatus::succeeded);
    const bool filterPack = onlyBundledPack && annotationsHavePackId;
    queryString = queryString.arg(filterPack ? QStringLiteral(R"(
        AND NOT EXISTS (SELECT 1 FROM Annotations
                        WHERE Annotations.FileID = Files.FileID
                        AND COALESCE(Annotations.PackID, :bundled) <> :bundled%1)
        )").arg(projectCondition()) : QString());

    QString rowsCondition = sendHistoryHasProjects() ? sendRowsCondition() : QString();
    if (withBoxesOnly)
        rowsCondition += withBoxesCondition();
    queryString = queryString.arg(projectCondition(), rowsCondition, sendTable());

    query.prepare(queryString);
    query.bindValue(":limit", limit);
    if (filterPack) {
        query.bindValue(":bundled", bundledPackId.isNull() ? QStringLiteral("") : bundledPackId);
    }

    if (!query.exec()) {
        qDebug() << "Error selecting unsent send breakdown:" << query.lastError();
        return counts;
    }

    while (query.next()) {
        SendSelectionState state;
        state.sendFileStatus = query.value(0).isNull() ? statusUnset : query.value(0).toInt();
        state.sendAnnotationStatus = query.value(1).isNull() ? statusUnset : query.value(1).toInt();
        state.sendAnnotationDate = query.value(2).toDateTime();
        state.boxesUpdateDate = query.value(3).toDateTime();
        addSendReason(counts, classifySendReason(state));
    }
    return counts;
}
