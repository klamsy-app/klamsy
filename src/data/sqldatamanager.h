#ifndef SQLDATAMANAGER_H
#define SQLDATAMANAGER_H

#include <optional>
#include <utility>

#include <QObject>
#include <QSqlDatabase>
#include <QSqlRecord>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QSqlError>

#include "sharedstructs.h"
#include "uploaddestination.h"
#include "version.h"


// What was taken out of the database when a photo left a project, to put it back
struct RemovedPhoto
{
    QString annotationsTable;
    QString sendTable;
    QList<QSqlRecord> annotations;
    QList<QSqlRecord> memberships;
    QList<QSqlRecord> sends;
};

class SqlDataManager : public QObject
{
    Q_OBJECT
public:
    // The project whose boxes are read and written. Unset: a photo's only annotation, and a
    // new one joins the project of its model pack.
    void setProject(std::optional<int> projectId) { m_project = projectId; }
    std::optional<int> project() const { return m_project; }
    explicit SqlDataManager(QObject *parent = nullptr);
    // Open this SQLite path (e.g. ":memory:" for tests) instead of the brand database file.
    explicit SqlDataManager(const QString &databaseName, QObject *parent = nullptr);
    ~SqlDataManager() override;
    bool initialize(); // Initialize the database
    QSqlDatabase database() const { return db; }

    // User methods
    bool insertUser(UserRecord &userRecord);
    bool updateUser(const UserRecord &userRecord);
    UserRecord selectUser(const QString &userID);

    // File methods
    int addFile(const FileRecord &fileRecord);
    bool updateFile(const FileRecord &fileRecord);
    bool deleteFile(const QString &fileID);
    FileRecord selectFile(const QString &fileID);

    // Annotation methods
    bool addAnnotation(const AnnotationRecord &annotationRecord);
    bool updateAnnotation(const AnnotationRecord &annotationRecord);
    bool deleteAnnotation(const QString &annotationID);
    bool deleteAnnotationsByFileId(const QString &fileId);
    // Takes a photo out of the open project: its boxes there, its place in it and its send
    // history there. The file and other projects stay. All or nothing
    std::optional<RemovedPhoto> takePhotoFromProject(int fileId);
    // The boxes of a photo, taken off it and kept to be put back
    std::optional<RemovedPhoto> takeBoxesOfPhoto(int fileId);
    // The photo whose file is gone leaves every project; its Files row stays
    bool forgetPhoto(int fileId);
    QList<QByteArray> annotationsInAllProjects(int fileId) const;
    // Whether the photo has an annotation again in the open project
    bool hasAnnotation(int fileId) const;
    bool hasBoxes(int fileId) const;
    bool putPhotoBack(const RemovedPhoto &removed);
    AnnotationRecord selectAnnotation(const QString &annotationID);

    // File History methods
    int insertIntoFilesHistory(const FileHistoryRecord &record);

    // Annotation History methods
    bool insertIntoAnnotationsHistory(const AnnotationsHistoryRecord &record);
    QSqlError lastError() {return error;}

    std::pair<bool, int> isFilesContainsFile(const QString &fileHash);
    bool annotationExistsByFileId(const int fileId);
    AnnotationRecord getAnnotationByHash(const QString &hash);
    bool updateAnnotationByFileId(const AnnotationRecord &annotationRecord);
    QByteArray getPredictionsByFileId(int fileId);
    // The pack the photo's annotation was made with (bundledPackId for one made before packs
    // could be switched), or std::nullopt when the photo has no annotation
    std::optional<QString> annotationPackId(int fileId, const QString &bundledPackId);
    // Sets PackID on the annotations that have none
    bool assignPackToUnmarkedAnnotations(const QString &packId);

    void saveImagePathsToDatabase(const QString &originalPath, const QString &resizedPath);
    std::optional<QString> backupDatabase();
    int addObject(const ObjectInfo &objectInfo);
    bool deleteObject(int objectClass);
    ObjectInfo selectObject(int objectClass);
    bool updateObject(int objectClass, const QString &name, const QString &description);
    QVariantMap fetchAllObjects();
    // The annotation XMLs (Pascal VOC) made with pack packId, oldest first; an annotation with no PackID
    // counts as made with bundledPackId. *others is set to the number of the other annotations.
    QList<QByteArray> fetchAnnotationXmlOfPack(const QString &packId, const QString &bundledPackId, int *others);
    QVariantList fetchObjectsNames();
    std::optional<SendHistoryRecord> selectSendHistoryRecordByFileHash(const QString& fileHash);
    // Insert an empty SendHistory row when none exists; leave existing send columns alone.
    bool insertSendHistoryIfAbsent(const SendHistoryRecord &record);
    bool insertOrUpdateSendHistoryRecord(const SendHistoryRecord &record);
    bool updateFileSendByHash(const QString &fileHash, const SendHistoryRecord &record);
    bool updateAnnotationSendByHash(const QString &fileHash, const SendHistoryRecord &record);
    std::optional<SendHistoryRecord> fillSendHistoryRecordFromQuery(const QSqlQuery &query);
    std::vector<std::pair<QString, QString> > selectUnsentFiles(int limit);
    // The open project's photos for the screen of all of them: which are listed, the days they
    // were added on, newest first with how many on each, and one day's photos a page at a time
    enum PhotoFilter { AllPhotos, PhotosWithoutBoxes, PhotosWithBoxes, PhotosNotSent };
    int countPhotos(PhotoFilter filter) const;
    // The paths the filter lists, in the order the strip has them
    QStringList photoPaths(PhotoFilter filter) const;
    // File name and hash of every photo of the open project, as stored
    QList<QPair<QString, QString>> projectImages() const;
    QList<QPair<QString, int>> photoDays(PhotoFilter filter) const;
    // The path of each photo and how many boxes it has, newest first
    QList<QPair<QString, int>> photosOfDay(PhotoFilter filter, const QString &day, int offset, int limit) const;

    // Whether the open project has a photo with this content
    bool projectHasPhoto(const QString &fileHash) const;

public slots:
    QString getDatabaseVersion();
    void setDatabaseVersion(const QString &newVersion);
    bool updateFileUpdateDate(const QString &fileHash, const QDateTime &updateDate);
    // Capture/insert time for a Files row (UpdateDate); invalid when the hash is unknown.
    QDateTime fileUpdateDateForHash(const QString &fileHash);
    // FileID for a stored FileName / path; -1 when unknown.
    int fileIdForFileName(const QString &fileName);
    // Paths ordered by Files.FileID ascending (capture order); unknown ids keep relative order at the end.
    QStringList orderPathsByFileId(const QStringList &paths);
    // Cached FileHash for a local path when size+mtime still match; empty when unknown/stale.
    QString cachedFileHashForPath(const QString &path, qint64 size, qint64 mtimeMs);
    void storeFileHashForPath(const QString &path, qint64 size, qint64 mtimeMs, const QString &hash);
    // Photos that still need a send: never sent, last attempt failed, or boxes changed after the
    // last good send (Annotations.UpdateDate — opening a photo alone does not qualify). When
    // onlyBundledPack, skips photos annotated with a pack other than bundledPackId (GCP); the
    // send sheet passes onlyBundledPack false and routes per pack instead.
    QList<QPair<QString, QString> > selectUnsentFullImages(const QString &bundledPackId,
                                                           const int limit = maxPhotosPerSync,
                                                           bool onlyBundledPack = true,
                                                           bool withBoxesOnly = false);
    // The photo belongs to the open project from now on, with boxes or without
    void joinOpenProject(int fileId);
    // The hash recorded for the photo of this path, empty for a path without a record
    QString hashOfPhotoFile(const QString &path) const;
    // The paths of the open project's photos, in the order they were added to the app
    QStringList photosOfProject() const;
    // Puts a photo that belongs to no project into the project given
    void adoptPhoto(const QString &path, int projectId);
    // Every photo that has at least one box, sent before or not: the whole dataset
    QList<QPair<QString, QString>> selectAnnotatedImages();
    // Same selection as selectUnsentFullImages, counted by reason for the send-sheet breakdown.
    UploadDestination::SendBreakdownCounts selectUnsentSendBreakdown(
        const QString &bundledPackId, const int limit = maxPhotosPerSync,
        bool onlyBundledPack = true, bool withBoxesOnly = false);

private:
    // FROM and WHERE of the photos of the open project that the filter lists
    QString listedPhotos(PhotoFilter filter) const;
    std::optional<int> m_project;
    // The rows of the chosen project; without one, those of no project a person made: its boxes
    // and history are reached only while it is open
    QString projectCondition() const;
    // Photos that have a box, or whose boxes the server already has and must hear of
    QString withBoxesCondition() const;
    QString outsidePersonsProjects(const QString &column) const;
    QString sendRowsCondition() const;
    QString sendTable() const;
    void joinProject(int annotationId);
    bool sendHistoryHasProjects() const;
    // The project whose send history of a photo is meant: the chosen one, else that of the
    // photo's annotation, else 0. The history the photo had before any project becomes this
    // one's. None before the database keeps history per project
    std::optional<int> sendProject(const QString &fileHash);
    QString sendProjectCondition(const QString &fileHash);
    bool hasColumn(const QString &table, const QString &column);
    static bool annotationsHavePackId; // set by initialize(); the column is added there

    QSqlDatabase db;
    QSqlError error;
};

#endif // SQLDATAMANAGER_H
