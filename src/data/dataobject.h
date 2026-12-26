// Copyright (C) 2017 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

#ifndef DATAOBJECT_H
#define DATAOBJECT_H

#include <atomic>
#include <map>
#include <memory>

#include <QDateTime>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QUuid>
#include <QVariantMap>
#include <QCryptographicHash>
#include <QDate>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QQmlFile>
#include <QPointer>
#include <QDomDocument>
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include <QTimer>
#include <QThread>
#include <QtConcurrent>
#include <QRegularExpression>

#include "detectionmerge.h"
#include "projectstore.h"
#include "javanativeutils.h"
#include "sqldatamanager.h"
#include "imagedata.h"
#include "packmanager.h"
#include "googlecloud.h"

#include <memory>



//![0]
class DataController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap imagesPredictions READ getImagesPredictions WRITE setImagesPredictions NOTIFY imagesPredictionsChanged)

private:
    std::unique_ptr<CloudApi> cloudApi; // Move outside - there should be dedicated ApiRequestor class that will handle calls to APIs
    QPointer<PackManager> packManager;
    QHash<QString, QString> editPackOfPhoto; // hash -> pack of an annotation deleted to be saved again
    QSet<QString> cloudFoundNothing; // "hash|pack id": a cloud pack's server found nothing; not sent again this session
    QString lastRecognizedPath; // photo of the latest predictionsComputed / recognitionUnavailable
    QSet<QString> recognitionsInFlight; // hashes recognizeInBackground is running for

    // The rest of an open batch is added one photo at a time on a worker, so the screen
    // never waits; each photo's thumbnail joins the strip as soon as it is ready
    struct OpenQueueItem {
        QString imagePath;
        bool recognizeIfMissing = true;
    };
    struct QueuedRecognition {
        QString imagePath;
        QString fileHash;
    };
    QQueue<OpenQueueItem> openQueue;
    bool openPrepRunning = false;
    quint64 openBatch = 0; // bumped when the session is cleared; drops work for the old one
    // Batch photos are recognised one after another, so only one decoded photo waits at a time
    QQueue<QueuedRecognition> recognizeQueue;
    QString queuedRecognitionPath; // empty when no batch recognition is running
    void openNextQueued();
    void recognizeNextQueued();
    bool openHashedImage(const QString &imagePath, const QString &localPath, const QString &fileHash,
                         const QSize &uprightSize, bool recognizeIfMissing, bool queueRecognition);

    // Every end of recognizeInBackground goes through one of these, so a waiting capture
    // always hears back and can tell whether the result is for its photo
    void finishRecognition(const QString &imagePath);
    void failRecognition(const QString &imagePath, const QString &message);

    QString activePackId() const { return packManager ? packManager->activeId() : QString(); }

public:

    explicit DataController(QPointer<SqlDataManager> sqlManager_, QObject *parent = nullptr);

    void populateXmlDocOLD(QDomDocument &xmlDoc, const QString &hash, const QString &fileName);

    QVariantMap getImagesPredictions() const
    {
        return imagesPredictions;
    }

    void setImagesPredictions(const QVariantMap& predictions)
    {
        if (imagesPredictions != predictions) {
            imagesPredictions = predictions;
            emit imagesPredictionsChanged();
        }
    }

    void addPredictionVariantMap(const QString& path, const QList<QVariantMap>& prediction)
    {
        auto hash = getImageHashByPath(path);
        qDebug() << "[addPredictionVariantMap] adding into imagesPredictions, hash:" << hash << ", prediction:" << prediction;
        QVariantList predictionList;
        for (const QVariantMap& map : prediction) {
            predictionList.append(QVariant::fromValue(map));
        }
        if (!prediction.empty()) {
            qDebug() << "[addPredictionVariantMap] prediction !empty, replacing/inserting";
            imagesPredictions[hash] = QVariant::fromValue(predictionList);
        } else if (imagesPredictions.contains(hash)){
            qDebug() << "[addPredictionVariantMap] prediction empty, deleting";
            imagesPredictions.remove(hash); // If predictions are empty, remove it
        }
    }

    QPair<int, QSharedPointer<ImageData>> sqlAddImage(const QString &key, const QSharedPointer<ImageData> value)
    {
        auto result = sqlManager->isFilesContainsFile(key);
        bool exists = result.first;
        int fileId = result.second; // -1 if not exists
        if (exists) {
            qDebug() << "The File record has been not inserted, file hash (key):" << key;
            // Keep UpdateDate as the capture/insert time; reopening must not rewrite every row.
        } else {
            qDebug() << "The File record to be inserted, file hash (key):" << key;
            FileRecord fileRecord;
            fileRecord.fileHash = key;
            fileRecord.fileName = value->path();
            fileRecord.userID = settings.userId;
            fileRecord.updateDate = QDateTime::currentDateTime();

            fileId = sqlManager->addFile(fileRecord);
        }

        if (fileId != -1) {// we inserted some record or it existed.
            qDebug() << "The File History record to be inserted, file hash (key):" << key;
            FileHistoryRecord fileHistoryRecord;
            fileHistoryRecord.userID = settings.userId;
            fileHistoryRecord.fileID = fileId;
            fileHistoryRecord.action = exists ? "OPEN" : "CREATE";
            fileHistoryRecord.actionDate = QDateTime::currentDateTime();

            sqlManager->insertIntoFilesHistory(fileHistoryRecord);
        } else {
            qDebug() << "The File History record has no been inserted, file hash (key):" << key;
        }

        // Ensure a SendHistory row exists; never overwrite send columns on open (re-open must
        // not reset a completed send back to "never sent" and re-upload the photo).
        if (fileId != -1) {
            SendHistoryRecord sendHistoryRecord;
            sendHistoryRecord.fileID = fileId;
            sendHistoryRecord.fileHash = key;
            sqlManager->insertSendHistoryIfAbsent(sendHistoryRecord);
        } else {
            qDebug() << "The SendHistory record has not been inserted, file hash (key):" << key;
        }

        return std::make_pair(fileId, value);
    }

    Q_INVOKABLE void clearOpenedFilesAndPredictions() {
        qDebug() << "removing " << openedImages.count() << " items from openedImages";
        qDebug() << "removing " << imagesPredictions.count() << " items from imagesPredictions";
        qDebug() << "removing " << sendingResizedFiles.count() << " items from sendingResizedFiles";

        for (auto key : openedImages.keys()) {
            auto data = openedImages[key];
            qDebug() << "ImageData for" << key << "-> path:" << data->path()
                     << ", normalizedFileName:" << data->getNormalizedFileName()
                     << ", width:" << data->getWidth() << ", height:" << data->getHeight()
                     << ", originalWidth:" << data->getOriginalWidth() << ", originalHeight:" << data->getOriginalHeight()
                     << ", compressionFactor:" << data->getCompressionFactor() << ", originalName:" << data->getOriginalPath();
        }
        qDebug() << "sendingResizedFiles:" << sendingResizedFiles;

        // Photos of an open batch that were not added yet belong to the old session
        openQueue.clear();
        recognizeQueue.clear();
        ++openBatch;

        // Clear the containers
        imagesPredictions.clear();
        openedImages.clear();
        sendingResizedFiles.clear();
        m_pathToHash.clear();

        qDebug() << "now there are << " << openedImages.count() << " in openedImages";
        qDebug() << "now there are << " << imagesPredictions.count() << " in imagesPredictions";
        qDebug() << "now there are << " << sendingResizedFiles.count() << " in sendingResizedFiles";
    }

    // After a send batch: drop only hashes the batch loaded; keep the user's opened photos and
    // their predictions. Always clears temporary resized upload copies.
    void clearOpenedExcept(const QStringList &keepHashes) {
        const QSet<QString> keep(keepHashes.begin(), keepHashes.end());
        const QStringList openedKeys = openedImages.keys();
        for (const QString &hash : openedKeys) {
            if (keep.contains(hash))
                continue;
            openedImages.remove(hash);
            imagesPredictions.remove(hash);
        }
        for (auto it = imagesPredictions.begin(); it != imagesPredictions.end();) {
            if (keep.contains(it.key()))
                ++it;
            else
                it = imagesPredictions.erase(it);
        }
        sendingResizedFiles.clear();
    }


    Q_INVOKABLE std::optional<int> addOpenedImage(const QString& imagePath, int imageWidth, int imageHeight, const QString& hash)
    {
        // TODO - add for this method sending signal to QML for show some progress
        QSharedPointer<ImageData> imageData = QSharedPointer<ImageData>::create();
        imageData->setPath(imagePath);
        imageData->setOriginalName(imagePath); // TODO check how write here original name - not Media deice's one
        imageData->setFullSize(imageWidth, imageHeight);

        // Extract the file name from the full file path
        QFileInfo fileInfo(QQmlFile::urlToLocalFileOrQrc(imagePath));
        QString fileName = fileInfo.fileName(); // This gets the file name with extension
        qDebug() << "extracted fileName = "  << fileName;
        // Now call the function with just the file name
        const QString normalizedFileName = generateNormalizedFileNameByFilePath(hash, imagePath);

        imageData->setNormalizedFileName(normalizedFileName);

        auto pair = sqlAddImage(hash, imageData);
        int fileId = std::get<0>(pair);
        openedImages.insert(hash, imageData);

        // process of getting normalized name is coerent wite openImages, so we are doing it only after inserting into openImages with help of insertOpenImagesAndAddSql
        // which seems not optimal. TODO Create an alternative method to get NormalizedFileName before inserting into openedImages
        generateAndStoreNormalizedFileName(hash); // This updates OpenImages after previous insert

        /*auto result = sqlManager->isFilesContainsFile(hash);
        bool exists = result.first;
        int fileId = result.second; // -1 if not exists
        if (!exists) {*/
        if (fileId == -1) {
            qDebug() << "addOpenedImage: no file in the database, file hash (key):" << hash;
            return std::nullopt;
        }

        sqlManager->joinOpenProject(fileId);

        qDebug() << "image Height = " << imageData->getHeight();
        qDebug() << "Adding file name to openedImagesProperties:" << imagePath;
        qDebug() << "hash:" << hash;

        return fileId;
    }

    // The boxes the open project has on these photos
    Q_INVOKABLE int boxesInProject(const QStringList &imagePaths);
    // The boxes these photos have in all projects together
    Q_INVOKABLE int boxesInAllProjects(const QStringList &imagePaths);
    // Of the last clearAnnotations: the photos whose boxes were taken, and how many kept theirs
    Q_INVOKABLE QStringList clearedPaths() const { return m_clearedPaths; }
    Q_INVOKABLE int photosNotCleared() const { return m_notCleared; }
    // Takes photos out of the open project, with their boxes in it; "staying" are the photos
    // left in the strip, one of which may be a copy of the same picture. False when a photo
    // could not be taken out. undoRemoveFromProject() brings back the last such removal
    Q_INVOKABLE bool removeFromProject(const QStringList &imagePaths, const QStringList &staying = {});
    Q_INVOKABLE bool undoRemoveFromProject();
    Q_INVOKABLE int boxesOfProject(int projectId) const;
    // Forgets photos whose files are gone, in every project; those with the content of one of
    // "staying", which is still shown from another file, are kept
    Q_INVOKABLE void forgetPhotos(const QStringList &imagePaths, const QStringList &staying = {});
    // Takes the boxes of these photos off them in the open project, until the next such call
    Q_INVOKABLE bool clearAnnotations(const QStringList &imagePaths);
    Q_INVOKABLE bool undoClearAnnotations();
    // The photos of the open project: what its strip holds
    Q_INVOKABLE QStringList photosOfProject() const;
    // The strips an older version kept in the settings: their photos that belong to no project
    // join the strip's one, the lists without a project the open one. The lists are then dropped
    Q_INVOKABLE void adoptSavedStrips();

    Q_INVOKABLE void removeOpenedFileName(const QString& imagePath)
    {
        QString hash = getImageHashByPath(imagePath);
        if (!openedImages.contains(hash)) {
            qDebug() << "the key does not exists, omitting";
            return;
        }

        openedImages.remove(hash);
        qDebug() << "Removing file name from openedImagesProperties:" << imagePath;
        qDebug() << "hash:" << hash;

        // remove also prediction
        if (imagesPredictions.contains(hash)) {
            imagesPredictions.remove(hash);
        }
        if (sendingResizedFiles.contains(hash)) {
            sendingResizedFiles.remove(hash);
        }
        //emit imagesPredictionsChanged();
    }

    QString getAnnotationName(const QString& baseName) {
        return baseName + ".xml";
    }

    Q_INVOKABLE void insertOrUpdatePrediction (const QString& imagePath, QVariantList prediction)
    {
        QString hash = getImageHashByPath(imagePath);
        qDebug() << "insertOrUpdatePrediction:" << imagePath;
        qDebug() << "prediction" << prediction;
        if (prediction.empty()) {
            qDebug() << "[insertOrUpdatePrediction] add empty" << prediction;
            imagesPredictions.insert(hash, QString("EMPTY")); // imnitialize with null string // TODO Is it needed to add an empty prediction
        }
        else {
            qDebug() << "[insertOrUpdatePrediction] inserting into imagesPredictions, hash:" << hash << ", prediction:" << prediction;
            imagesPredictions.insert(hash, prediction);
        }

        qDebug() << "check container...";
        for (auto p : imagesPredictions) {
            qDebug() << "[insertOrUpdatePrediction]" << p;
        }

        QDomDocument xmlDoc;
        auto imageData = generateAndStoreNormalizedFileName(hash);
        const QString normalizedFileName = imageData->getNormalizedFileName();
        qDebug() << "check container 2 ...";
        for (auto p : imagesPredictions) {
            qDebug() << "[insertOrUpdatePrediction]" << p;
        }

        keepBoxIds(hash);
        populateXmlDoc(xmlDoc, hash, normalizedFileName, false/*resized*/, true/*withBoxIds*/); // imagesPredictions is used there for population of xmlDoc

        qDebug() << "check container 3...";
        for (auto p : imagesPredictions) {
            qDebug() << "[insertOrUpdatePrediction]" << p;
        }
        const QString annotationFileName = getAnnotationName(normalizedFileName);
        saveAnnotationToDatabase(xmlDoc, annotationFileName, hash);

        qDebug() << "Adding prediction for key:" << imagePath;
        emit imagesPredictionsChanged();
    }

    // keepPack: the annotation is deleted to be saved again (an edit), so the saved one keeps the
    // pack it was made with. Otherwise the next annotation of the photo is the active pack's.
    // For a deleted annotation that is given back: the next save of the photo is this pack's
    Q_INVOKABLE void keepPackOfNextSave(const QString &imagePath, const QString &packId)
    {
        if (!packId.isEmpty())
            editPackOfPhoto.insert(getImageHashByPath(imagePath), packId);
    }

    Q_INVOKABLE void deletePrediction(const QString& imagePath, bool keepPack = false)
    {
        QString hash = getImageHashByPath(imagePath);
        qDebug() << "deletePrediction for imagePath:" << imagePath << "\n hash: " << hash;
        auto it = imagesPredictions.find(hash);
        if (it != imagesPredictions.end()){
            const QString packId = photoPackIdByHash(hash);
            if (keepPack && !packId.isEmpty())
                editPackOfPhoto.insert(hash, packId);
            else
                editPackOfPhoto.remove(hash);
            imagesPredictions.erase(it);
            deleteAnnotationsByHash(hash); // delete from the DB
            emit photoPackChanged(imagePath);
        } else {
            qDebug() << QString("imagesPredictions does not contain the hash/path %1/%2").arg(hash, imagePath);
        }
    }

    /*Q_INVOKABLE*/ bool ifConstainsPredictionsByFileName(const QString& imagePath) const
    {
        QString hash = getImageHashByPath(imagePath);
        return imagesPredictions.contains(hash);
    }

    Q_INVOKABLE QList<QVariantMap> getImagesPredictionsByFileName(const QString& imagePath) const
    {
        qDebug() << "Retrieving predictions for key:" << imagePath;
        const QString hash = getImageHashByPath(imagePath);
        qDebug() << "hash:" << hash;

        return getImagesPredictionsByFileNameHash(hash);
    }

    // TODO clean the log messages here
    QList<QVariantMap> getImagesPredictionsByFileNameHash(const QString& hash) const {
        QList<QVariantMap> predictions;

        qDebug() << "[getImagesPredictionsByFileNameHash] Requested hash:" << hash;

        if (imagesPredictions.contains(hash)) {
            qDebug() << "[getImagesPredictionsByFileNameHash] Found predictions for hash: " << imagesPredictions.value(hash);
            QVariantList predictionList = imagesPredictions.value(hash).toList();
            qDebug() << "[getImagesPredictionsByFileNameHash] predictionList: " << predictionList;
            for (const QVariant& variant : predictionList) {
                qDebug() << "[getImagesPredictionsByFileNameHash] variant: " << variant;
                // A prediction is stored either as a QVariantMap or as a QVariant wrapping one;
                // take whichever form decodes, once.
                QVariantMap map = variant.toMap();
                if (map.isEmpty())
                    map = variant.value<QVariant>().value<QVariantMap>();
                if (!map.isEmpty()) {
                    predictions.append(map);
                } else {
                    qDebug() << "[getImagesPredictionsByFileNameHash] Prediction is EMPTY, FIXIT";
                }
            }
        } else {
            qDebug() << "[getImagesPredictionsByFileNameHash] No predictions found for hash";
        }

        // TODO here could be empty QMap(), find out how it is possible, here just delete
        qDebug() << "[getImagesPredictionsByFileNameHash] Predictions count:" << predictions.size();
        for (int i = 0; i < predictions.size(); ++i) {
            qDebug() << "[getImagesPredictionsByFileNameHash] Prediction" << i << ":" << predictions.at(i);
            if (predictions.at(i).isEmpty()) {
                predictions.removeAt(i);
                qDebug() << "[getImagesPredictionsByFileNameHash] Prediction is emty again FIXIT" << i << ":" << predictions.at(i);
            }
        }

        return predictions;
    }


    void setImagesPredictionsByFileNameHash(const QString &hash, const QList<QVariantMap> &predictions)
    {
        qDebug() << "[setImagesPredictionsByFileNameHash] , hash = " << hash << ", predictions: " << predictions;
        if (predictions.isEmpty()) {
            // Remember a known-empty Annotations row so restore does not look like "not loaded".
            imagesPredictions.insert(hash, QStringLiteral("EMPTY"));
            return;
        }
        QVariantList predictionList;
        for (const QVariantMap &prediction : predictions) {
            predictionList.append(QVariant(prediction));
        }

        if (imagesPredictions.contains(hash)) {
            // Replace existing predictions
            qDebug() << "[setImagesPredictionsByFileNameHash] replace into imagesPredictions, hash:" << hash << ", predictionList:" << predictionList;
            imagesPredictions[hash] = predictionList;
        } else {
            // Insert new predictions
            qDebug() << "[setImagesPredictionsByFileNameHash] inserting into imagesPredictions, hash:" << hash << ", predictionList:" << predictionList;
            imagesPredictions.insert(hash, predictionList);
        }
        qDebug() << "Updated predictions:" << imagesPredictions[hash];
    }

    QString getImageHashByPath(const QString& path) const
    {
        if (path.isEmpty())
            return QString();
        if (m_pathToHash.contains(path))
            return m_pathToHash.value(path);
        for (const auto& key : openedImages.keys()) {
            auto imageData = openedImages.value(key);
            if (imageData && imageData->path() == path) {
                m_pathToHash.insert(path, key);
                return key;
            }
        }
        return QString();
    }


    QString getImagePathHash(const QString& hash) const
    {
        if (!openedImages.contains(hash)) return QString{};
        auto imageData = openedImages.value(hash);
        return imageData->path();
    }

    QString  getImageOriginalPathHash(const QString& hash) const
    {
        if ( !openedImages.contains(hash)) return QString{};
        auto  imageData = openedImages.value(hash);
        return imageData->getOriginalPath();
    }

    // TODO change - is not working, since there is no full hash in the file
    Q_INVOKABLE QString getOriginalPathFromHashFilename(const QString& hashFilename) const {
        // Find the position of the second underscore from the end
        int lastUnderscoreIndex = hashFilename.lastIndexOf('_');
        int secondLastUnderscoreIndex = hashFilename.lastIndexOf('_', lastUnderscoreIndex - 1);

        // Extract the hash from the filename
        int lastSlashIndex = hashFilename.lastIndexOf('/');
        QString hash = hashFilename.mid(lastSlashIndex + 1, secondLastUnderscoreIndex - lastSlashIndex - 1);

        qDebug() << "getOriginalPathFromHashFilename" << hash;
        // Use the extracted hash to get the original path
        QString originalName =  getImageOriginalPathHash(hash);
        qDebug() << "originalName" << originalName;
        QString fileName = getFolderAndFileName(originalName);
        qDebug() << "fileName" << fileName;
        return fileName;
    }

    // TODO - this method is not used, maybe it is better to use it once from QML rather to call N-times set for one file from QML
    Q_INVOKABLE void setOpenedFilesList(const QStringList &fileNames)
    {
        openedImages.clear(); // Clear the existing mapping

        foreach (const QString &fileName, fileNames) {
            //addOpenedImage(fileName);
        }

        // Emit a signal or perform any other necessary actions
        //emit openedFilesListChanged();
    }

    QStringList getOpenedImagesNameHashes()
    {
        return openedImages.keys();
    }

    QString generateNormalizedFileName (const QString& originalFileNameHash) {
        auto list = getObjectClassesFromPredictions(originalFileNameHash);
        qDebug() << "generateNormalizedFileName list of classes = " << list << ", count=" << list.size();
        return generateFileNameWithAnnotations(originalFileNameHash, list);
    }

    QString generateNormalizedFileNameByFilePath (const QString& hash, const QString& originalFilePath) {
        qDebug() << "generateNormalizedFileNameByFilePath hash" << hash;
        qDebug() << "generateNormalizedFileNameByFilePath originalFileName" << originalFilePath;
        auto list = getObjectClassesFromPredictions(hash); // TODO check if it is already set at this moment (if there was an inference or it will be set only after)
        qDebug() << "generateNormalizedFileNameByFilePath  list: " << list;
        return generateFileNameWithAnnotations(hash, list, originalFilePath);
    }

    // todo include bitmask or concatenated string from names of the types that are on the image
    QSharedPointer<ImageData> generateAndStoreNormalizedFileName(const QString& originalFileNameHash) {
        qDebug() << "[generateAndStoreNormalizedFileName] Generating for hash:" << originalFileNameHash;

        const QString& normalizedFileName = generateNormalizedFileName(originalFileNameHash);
        qDebug() << "[generateAndStoreNormalizedFileName] Normalized FileName:" << normalizedFileName;

        QSharedPointer<ImageData> imageData;
        if (openedImages.contains(originalFileNameHash)) {
            imageData = openedImages.value(originalFileNameHash);
            imageData->setNormalizedFileName(normalizedFileName);
            qDebug() << "[generateAndStoreNormalizedFileName] Updated existing imageData with normalized filename";
        } else {
            const QString originalFileNameInFileSystem = getImagePathHash(originalFileNameHash);
            imageData = QSharedPointer<ImageData>::create();
            imageData->setPath(originalFileNameInFileSystem);
            imageData->setNormalizedFileName(normalizedFileName);
            openedImages.insert(originalFileNameHash, imageData);
            qDebug() << "[generateAndStoreNormalizedFileName] Created new imageData and added to openedImages";
        }

        // Additional logging to inspect the ImageData object
        qDebug() << "[generateAndStoreNormalizedFileName] ImageData Details - Path:" << imageData->path()
                 << ", Normalized FileName:" << imageData->getNormalizedFileName()
                 << ", Width:" << imageData->getWidth() << ", Height:" << imageData->getHeight();

        return imageData;
    }


    /*QString getNormalizedFileName(const QString& originalFileNameHash) {
        auto dataPtr = openedImages.value(originalFileNameHash);
        if (!dataPtr) {
            qDebug() << "No data in openedImages by hash " << originalFileNameHash;
            return QString();
        }
        auto path = dataPtr->getNormalizedFileName();
        if (path.isEmpty()) {
            qDebug() << "No normalized name in openedImages by hash " << originalFileNameHash;
            return QString();
        }
        return path;
    }*/

    // The account is given only for the brand's own server: no other name ever holds it
    QString getNormalizedFileName(const QString& originalFileNameHash, bool isResized,
                                  const QString &account = {}) {
        auto dataPtr = openedImages.value(originalFileNameHash);
        if (!dataPtr) {
            qDebug() << "No data in openedImages by hash " << originalFileNameHash;
            return QString();
        }

        QString path = dataPtr->getNormalizedFileName();
        qDebug() << "getNormalizedFileName: " << path;
        // Normalized name is created only when annotations
        if (path.isEmpty()) {
            qDebug() << "No normalized name in openedImages by hash, creatin a new one " << originalFileNameHash;
            path = generateAndStoreNormalizedFileName(originalFileNameHash)->getNormalizedFileName();
        }

        if (!account.isEmpty()) {
            path = generateFileNameWithAnnotations(originalFileNameHash,
                                                   getObjectClassesFromPredictions(originalFileNameHash),
                                                   {}, account);
        }

        if (isResized) {
            const PhotoUploadEncoding enc = uploadEncodingForHash(originalFileNameHash);
            path = UploadDestination::fileNameWithResizedSide(
                path, QSize(dataPtr->getWidth(), dataPtr->getHeight()),
                QSize(enc.imageWidth, enc.imageHeight));
            qDebug() << "getNormalizedFileName resized path: " << path;
        }

        return path;
    }




    Q_INVOKABLE void setOpenedImagesProperties (const QString& imagePath, int width, int height) {
        QString hash = getImageHashByPath(imagePath);

        if (openedImages.contains(hash)) {
            auto imageData = openedImages.value(hash);
            imageData->setFullSize(width, height);
        } else {
            auto pair = sqlAddImage(hash, QSharedPointer<ImageData>::create(width, height));
            auto imageData = std::get<1>(pair);
            openedImages.insert(hash, imageData);
        }
    }

    ImageData getOpenedImageData (const QString& hash) {
        if (!openedImages.contains(hash)) {
            return ImageData{};
        }

        QSharedPointer<ImageData> dataPtr = openedImages.value(hash);
        if (dataPtr) {
            return *dataPtr;  // Dereference the shared pointer to return the actual ImageData object
        } else {
            return ImageData{};  // Return a default-constructed ImageData object if the shared pointer is null
        }
    }

    // In your AiModelController or a relevant class
    QDomDocument getXmlDocByHash(const QString &hash)
    {
        AnnotationRecord annotationRecord = sqlManager->getAnnotationByHash(hash);

        QDomDocument xmlDoc;
        if (!xmlDoc.setContent(annotationRecord.annotationXML)) {
            qDebug() << "Failed to parse the XML content";
        }

        return xmlDoc;
    }

    bool saveAnnotationToDatabase(const QDomDocument &xmlDoc, const QString &annotationName, const QString &hash)
    {
        qDebug() << "[saveAnnotationToDatabase  hash]:" << hash << "\n" << xmlDoc.toString(); // TODO delete
        if (!sqlManager) {
            qDebug() << "saveAnnotationToDatabase: no sqlManager";
            return false;
        }
        auto result = sqlManager->isFilesContainsFile(hash);
        bool exists = result.first;
        int fileId = result.second; // -1 if not exists
        if (!exists) {
            qDebug() << "The File record has not been not found, file hash (key):" << hash;
        }

        AnnotationRecord newRecord;

        // Populate the AnnotationRecord
        newRecord.userID = settings.userId;
        newRecord.fileID = fileId;
        newRecord.annotationName = annotationName;
        newRecord.annotationXML = xmlDoc.toString();
        newRecord.updateDate = QDateTime::currentDateTime();
        // Used for a new annotation only: an update keeps the pack of the row
        const QString keptPack = editPackOfPhoto.take(hash);
        newRecord.packID = keptPack.isEmpty() ? filingModelId() : keptPack;

        // Same SqlDataManager as Files (never a fresh default brand database connection).
        if (sqlManager->annotationExistsByFileId(fileId)) {
            return sqlManager->updateAnnotationByFileId(newRecord);
        }
        if (!sqlManager->project())
            ensureProjectOfPack(newRecord.packID);
        const bool added = sqlManager->addAnnotation(newRecord);
        if (openedImages.contains(hash))
            emit photoPackChanged(openedImages.value(hash)->path());
        return added;
    }

    bool deleteAnnotationsByHash(const QString &hash) {
        // First, find the file ID associated with the hash
        if (!sqlManager) {
            qDebug() << "deleteAnnotationsByHash: no sqlManager";
            return false;
        }
        auto result = sqlManager->isFilesContainsFile(hash);
        bool exists = result.first;
        int fileId = result.second; // -1 if not exists

        if (!exists) {
            qDebug() << "No record found for hash:" << hash;
            return false;
        }

        return sqlManager->deleteAnnotationsByFileId(QString::number(fileId));
    }


    QList<QVariantMap> convertXmlToPredictions(const QDomDocument &xmlDoc) const {
        QList<QVariantMap> predictions;
        QDomNodeList objectNodes = xmlDoc.elementsByTagName("object");

        for(int i = 0; i < objectNodes.count(); ++i) {
            QDomElement objectElem = objectNodes.at(i).toElement();
            QVariantMap prediction;

            QDomElement nameElem = objectElem.firstChildElement("name");
            prediction["class"] = nameElem.text();

            QDomElement bndboxElem = objectElem.firstChildElement("bndbox");
            double xmin = bndboxElem.firstChildElement("xmin").text().toDouble();
            double xmax = bndboxElem.firstChildElement("xmax").text().toDouble();
            double ymin = bndboxElem.firstChildElement("ymin").text().toDouble();
            double ymax = bndboxElem.firstChildElement("ymax").text().toDouble();

            prediction["x"] = (xmin + xmax) / 2;
            prediction["y"] = (ymin + ymax) / 2;
            prediction["width"] = xmax - xmin;
            prediction["height"] = ymax - ymin;

            // Annotations saved before the confidence element existed carry none; show them as 1.
            QDomElement confidenceElem = objectElem.firstChildElement("confidence");
            bool confidenceOk = false;
            const double confidence = confidenceElem.text().toDouble(&confidenceOk);
            prediction["confidence"] = confidenceOk ? confidence : 1.0;
            const QString source = objectElem.firstChildElement(DetectionMerge::sourceKey).text();
            if (!source.isEmpty())
                prediction[DetectionMerge::sourceKey] = source;
            const QString id = objectElem.firstChildElement(QStringLiteral("id")).text();
            if (!id.isEmpty())
                prediction[QStringLiteral("boxId")] = id;

            predictions.append(prediction);
        }
        return predictions;
    }

    // True when the latest predictionsComputed or recognitionUnavailable was for this photo
    // (a file URL or a local path).
    Q_INVOKABLE bool lastRecognitionWasFor(const QString &imagePath) const;

    Q_INVOKABLE QString getVersion() {
        return sqlManager->getDatabaseVersion();
    }

    Q_INVOKABLE void importXmlAnnotations(const QString& annotationsPath);


    Q_INVOKABLE QString contentUriToFileUri(const QString& imagePath) {
        return QQmlFile::urlToLocalFileOrQrc(imagePath);
    }


    /*Q_INVOKABLE QString fileUriToContentUri(const QString& imagePath) {
        return QUrl::fromLocalFile(imagePath).toString();
    }*/

    Q_INVOKABLE QString fileUriToContentUri(const QString& imagePath) {
        auto localFile = QUrl(imagePath).toLocalFile();
        qDebug() << "fileUriToContentUri: " << imagePath << " -> " << localFile;
        //return getUriForFile(localFile);
        return localFile;
    }


    Q_INVOKABLE QString saveImageToGallery(const QByteArray &image, const QString &title) {
        auto result = saveImageToGalleryByteArray(image, title);
        if (result.has_value()) {
            return result.value();
        }
        return QString(); // Return an empty string or handle the failure case as needed
    }

    QByteArray getImageDataByPath(const QString& imagePath) {
        QFile file(QQmlFile::urlToLocalFileOrQrc(imagePath));
        if (!file.open(QIODevice::ReadOnly)) {
            qDebug() << "Unable to open file:" << imagePath;
            return QByteArray();
        }

        QByteArray imageData = file.readAll();
        file.close();

        return imageData;
    }

    Q_INVOKABLE void serviceRewriteHashes(const QString& imagePath, const QString newName);

    // Writes every saved annotation with its photo to a zip in YOLO and COCO format (see
    // annotationexport.h) at destinationUrl, a file:// or content:// URL from a save dialog.
    // Runs on a worker thread and emits annotationsExportFinished.
    Q_INVOKABLE void exportAnnotations(const QString& destinationUrl);

    Q_INVOKABLE void backupDatabase()
    {
        auto opt = sqlManager->backupDatabase();
        if (!opt) {
            qDebug() << "backupDatabase failed";
            emit backupDatabaseFailed(tr("Internal sql backup returned error"));
            return;
        }
        emit backupDatabaseSucceeded(opt.value());
    }

    Q_INVOKABLE void sendDatabaseBackup() // TODO - make all processing of signals from this and above method in QML
    {
        auto name = sqlManager->backupDatabase(); // TODO make async since can take some time
        if (!name) {
            qDebug() << "no upload: database backup failed";
            emit backupDatabaseFailed(tr("Internal backup returned error"));
        } else {
            qDebug() << "Uploading backup " << name.value();
            if (!cloudApi->uploadBackup(name.value(), settings.userName)) { // TODO make async and show a message on completition, write some status while sending
                qDebug() << "no upload: sending is failed";
                emit backupDatabaseFailed(tr("Internal send of backup returned error"));
            }
        }
    }

    Q_INVOKABLE void registerUser(const QString& email, const QString& invite, const QString& login,
                                  int requestId = 0) {
        qDebug() << "Registering user...";
        cloudApi->createUser(email, invite, login, [this, requestId](bool success, QString message, QString referral) {
            emit userCreationFinished(success, message, referral, requestId);
        });
    }

    Q_INVOKABLE void sendPin(const QString& email) {
        qDebug() << "Getting a pin";
        cloudApi->sendPin(email, [this](bool success, QString message, QString pin) {
            // Emit the signal with the operation result
            emit pinSendingFinished(success, message, pin);
        });
    }

    Q_INVOKABLE void fetchObjectsInfo() {
        cloudApi->fetchObjectsInfo([this](bool success, const QString& message, const QList<ObjectInfo>& objectsInfo) {
            bool loginSuccess = true;
            if (success) {
                qDebug() << "fetchObjectsInfo success";
                for (const ObjectInfo& info : objectsInfo) {
                    qDebug() << info.objectClass << ": " << info.name << " - " << info.description;
                }
                batchInsertOrUpdateObjects(objectsInfo);
                emit
            } else {
                // Handle error
                qDebug() << "fetchObjectsInfo error";
                loginSuccess = false;
                qDebug() << message;
            }
            emit fetchObjectsFinished(loginSuccess, message);
            emit objectsSyncedSuccessfully();
        });
    }

    Q_INVOKABLE void uploadLog(const QString& userName) {
        const QString filePath = "log.txt";
        cloudApi->uploadLog(userName, filePath, [this, filePath](bool success, const QString& message) {
            qDebug() << "uploadLog success: " << success << ", message: " << message;

            if (success) {
                // If the upload was successful, reopen the log file in write mode to truncate it
                QFile file(filePath);
                if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    qDebug() << "Log file flushed successfully.";
                    file.close(); // Close the file after truncating
                } else {
                    qWarning() << "Could not open log file for flushing:" << filePath;
                }
            }

            emit uploadLogFinished(success, message);
        });
    }

    // The model packs. A new annotation is saved with the active pack's id. Annotations saved
    // before packs could be switched get the built-in pack's id, the pack they were made with.
    void setPackManager(PackManager *manager)
    {
        packManager = manager;
        connect(manager, &PackManager::activeChanged, this, &DataController::projectModelChanged);
        // A cloud model that was deleted gives back what it switched off
        connect(manager, &PackManager::packsChanged, this, [this]() {
            const auto known = ProjectStore::projects(sqlManager->database());
            for (const ProjectStore::Project &project : known)
                giveBackTicks(project.id);
            if (sqlManager->project())
                settleModel(currentProject());
            emit projectModelChanged();
        });
        if (!bundledPackId().isEmpty())
            sqlManager->assignPackToUnmarkedAnnotations(bundledPackId());
    }

    // {"<class id>": name} of a pack: its labels, and for the bundled pack the synced Objects
    // table's names over them
    Q_INVOKABLE QVariantMap classNamesOfPack(const QString &packId) const;
    // The names an export of the pack's photos writes: deleted classes keep theirs, so that a
    // number never changes its name from one export to the next
    QMap<int, QString> exportNames(const QString &packId) const;
    // The names the pack itself brings, without what a person added, renamed or deleted
    QVariantMap packClassNames(const QString &packId) const;
    ProjectStore::Packs projectPacks() const;
    // The classes the cloud has, by its numbers
    QMap<int, QString> cloudClasses() const;
    QHash<int, int> cloudNumbersOf(const QList<int> &classes, const QList<ProjectStore::Class> &projectClasses) const;
    QList<int> boxClassesOf(const QString &hash);
    QList<ProjectStore::Class> classesForCloud(const QString &hash);
    // The open project; 0 only when the projects could not be made
    Q_PROPERTY(int currentProject READ currentProject NOTIFY currentProjectChanged)
    int currentProject() const;
        Q_PROPERTY(QString currentProjectName READ currentProjectName NOTIFY currentProjectChanged)
    QString currentProjectName() const;
    // False in a project that has no model: nothing is searched for on its photos
    Q_PROPERTY(bool projectHasModel READ projectHasModel NOTIFY projectModelChanged)
    bool projectHasModel() const;
    Q_INVOKABLE bool isModelOfProject(const QString &packId) const;
    // The models that recognise in the open project now: the ticked ones, or a ticked cloud
    // model in use alone
    Q_PROPERTY(QStringList recognisingModels READ recognisingModels NOTIFY projectModelChanged)
    QStringList recognisingModels() const;
    Q_INVOKABLE bool isCloudModel(const QString &packId) const;
    Q_INVOKABLE bool setModelTicked(int projectId, const QString &packId, bool ticked);
    Q_INVOKABLE bool setAllModelsTicked(int projectId, bool ticked);
    // Adds a model to the open project and starts using it
    Q_INVOKABLE bool addModelToProject(const QString &packId);
    // Goes back to a model of the open project when the one in use is not among them
    Q_INVOKABLE void useProjectModel();
    void giveBackTicks(int projectId);
    // Brings the model in use in line with the ticks of the open project, and withdraws the
    // photos waiting for a cloud model that is no longer ticked
    void settleModel(int projectId);
    void withdrawUntickedCloudRequests();
    // What a new box is filed under
    QString filingModelId() const;
    QStringList recognisingModelsOf(int projectId) const;
    // The project is the one of this pack, so the pack's own class names and links are its
    Q_INVOKABLE bool isProjectOfPack(int projectId, const QString &packId) const;
    // Every project, the oldest first: projectId, name, classes (their count)
    Q_INVOKABLE QVariantList ownProjects() const;
    // Makes a project and opens it. classLines has one class per line; modelPackId may be empty.
    // The new project's number, or 0 with nothing made
    Q_INVOKABLE int createProject(const QString &name, const QString &classLines, const QString &modelPackId);
    // Reads a photo of the strip with its stored boxes, without recognising, unless it is open
    Q_INVOKABLE void ensurePhotoOpened(const QString &imagePath);
    // The thumbnail of a photo that has one already, else empty
    Q_INVOKABLE QString thumbnailIfMade(const QString &imagePath) const;
    // The screen of all photos of the open project. Filters: 0 all, 1 without boxes, 2 with
    // boxes, 3 not sent yet
    Q_INVOKABLE QVariantList photoFilterCounts() const;
    Q_INVOKABLE QStringList photosOfFilter(int filter) const;
    // [{day: "2026-12-25", count: 3}], newest first
    Q_INVOKABLE QVariantList photoDays(int filter) const;
    // [{path, boxes}] of one day, newest first
    Q_INVOKABLE QVariantList photosOfDay(int filter, const QString &day, int offset, int limit) const;
    Q_INVOKABLE bool openProject(int projectId);
    // {projectId, name, description, models: [{packId, name, used}]} of a project
    Q_INVOKABLE QVariantMap projectDetails(int projectId) const;
    // Why the project was not saved; empty when it was
    Q_INVOKABLE QString saveProject(int projectId, const QString &name, const QString &description);
    Q_INVOKABLE bool setModelOfProject(int projectId, const QString &packId, bool used);
    // How many of the model's classes go when it is taken out: what the person is asked about
    Q_INVOKABLE int classesLeavingWithModel(int projectId, const QString &packId) const;
    Q_INVOKABLE bool removeModelFromProject(int projectId, const QString &packId);
    // The projects that can take the boxes of a project being deleted: {projectId, name}
    Q_INVOKABLE QVariantList projectsToKeepBoxes(int projectId) const;
    // moveTo is the project that takes the boxes, 0 to delete them
    Q_INVOKABLE bool deleteProject(int projectId, int moveTo);
    // Copies a photo of the open project and its boxes to another. Why it was not copied; empty
    // when it was
    Q_INVOKABLE QString copyPhotoToProject(const QString &imagePath, int projectId);
    // The other projects the photo was put into, by name
    Q_INVOKABLE QStringList otherProjectsUsing(const QString &imagePath);
    // The pack a new project's settings are copied from; empty without a model
    QString firstModelOfProject(int projectId) const;
    // While photos are being sent the app stays in its project: the boxes, class names and
    // send history of the later photos are read from the project that is open
    Q_PROPERTY(bool projectLocked READ projectLocked NOTIFY projectLockedChanged)
    bool projectLocked() const { return m_projectLocked; }
    void setProjectLocked(bool locked);
    // Opens the project that was open when the app was closed
    void restoreProject();
    // Before a new annotation of a pack is written: a pack installed since the start has no
    // project yet, and its first boxes would belong to none
    void ensureProjectOfPack(const QString &packId);
    // The number of the class with this name for boxes of the photo, adding the class when
    // there is none; -1 when it could not be added
    Q_INVOKABLE int addClass(const QString &imagePath, const QString &name);
    // Looks for the object inside a box a person drew, given by its centre and size in photo
    // pixels. tightBoxFound() follows with the request number, only if the model has a tighter one
    Q_INVOKABLE void findTightBox(const QString &imagePath, qreal x, qreal y, qreal width, qreal height,
                                  int request);
    // addClass() for boxes of a pack's project
    Q_INVOKABLE int addClassToPack(const QString &packId, const QString &name);
    // The classes of a pack's project by name, each with the number of its boxes and photos
    Q_INVOKABLE QVariantList projectClasses(const QString &packId);
    // {"classes", "boxes"}: how many classes a model added that no person used, and their boxes
    Q_INVOKABLE QVariantMap unusedModelClasses(const QString &packId);
    Q_INVOKABLE bool deleteUnusedModelClasses(const QString &packId);
    // A pack's labels under the class numbers its project uses
    Q_INVOKABLE QVariantMap projectLabels(const QString &packId, const QVariantMap &labels) const;
    // The on-device packs a pack's project can also use: {packId, name, used}
    Q_INVOKABLE QVariantList projectModels(const QString &packId);
    Q_INVOKABLE bool setProjectModel(const QString &packId, const QString &modelPackId, bool used);
    // Why the class was not renamed; empty when it was
    Q_INVOKABLE QString renameProjectClass(const QString &packId, int classId, const QString &name);
    // Removes a class of a pack's project. Its boxes get the class moveTo, or are removed with
    // it when moveTo is negative
    Q_INVOKABLE bool deleteProjectClass(const QString &packId, int classId, int moveTo);

    // The pack the photo's annotation was made with, or an empty string when it has none
    Q_INVOKABLE QString photoPackId(const QString &imagePath) const;
    // classNamesOfPack() of the photo's pack, plus "#<id>" for the photo's classes that pack
    // does not name (for example when it has been deleted), so that every box can be edited
    Q_INVOKABLE QVariantMap classNamesForPhoto(const QString &imagePath, const QString &packId) const;
    QString photoPackIdByHash(const QString &hash) const;
    // Whether the photo's annotation was made with a pack other than the built-in one. The
    // cloud collects photos and annotations for the built-in pack's classes only.
    bool annotatedWithOtherPack(const QString &hash) const
    {
        const QString packId = photoPackIdByHash(hash);
        return !packId.isEmpty() && packId != bundledPackId();
    }
    QString bundledPackId() const { return packManager ? packManager->bundledId() : QString(); }
    // The names of the photo's box classes that the cloud does not know; empty when it knows all
    QStringList classesUnknownToServer(const QString &hash);
    // The number the cloud knows each class of the photo's boxes by; none for a class it lacks
    QHash<int, int> cloudClassNumbers(const QString &hash);

    Q_INVOKABLE void getObjectsMap() { // TODO this functionality should not be in Data controller class, create a new class that handles  such sql queries,
        // calls to API should be via aimodelcontroller ot better to create a new class, fetch settings should be via settings manager and sending signal here (in a hurry there is pretty messy and this class should be refactored)
        const QVariantMap objectsMap = classNamesOfPack(activePackId());
        //QTimer::singleShot(1000, [objectsMap, this]() {
            // Suppose the operation was successful
            //bool success = true;
            //QString message = "User created successfully";
            emit objectsMapReady(objectsMap);
        //});
        //emit objectsMapReady(objectsMap);
    }

    Q_INVOKABLE void fetchUserSettings(const QString& userId, bool fromMain = false, int requestId = 0) {
        cloudApi->fetchUserSettings(userId, [this, fromMain, userId, requestId](bool success, const QString& message, const QJsonObject& jsonSettings) {
            if (success) {
                qDebug() << "fetchUserSettings success. JSON keys received:" << jsonSettings.keys();

                // Convert QJsonObject to Settings object
                //Settings updatedSettings;
                //updatedSettings.fromJson(jsonSettings);

                // Log the updated settings for debugging
                //qDebug() << "Updated settings from JSON:" << updatedSettings.toString(); // Assuming toString() is implemented

                // Now, update your current settings with these new settings
                //updateSettings(updatedSettings);

                emit settingsFetched(jsonSettings, fromMain ? false : true /*overrideAll*/);

                if (fromMain)
                    emit fetchSettingsFromMainFinished(true, message, requestId);
                else
                    emit settingsSynced(true, message, requestId);
            } else {
                // Handle error
                qDebug() << "fetchUserSettings error for user: " << userId << ", message: "<< message; // TODO show error to user
                if (fromMain)
                    emit fetchSettingsFromMainFinished(false, message, requestId);
                else
                    emit settingsSynced(false, message, requestId);
            }
        });
    }

    Q_INVOKABLE void scheduleRemoveImage(const QString &imagePath) {
        // Run the removeImage function in a background thread
        auto v = QtConcurrent::run([this, imagePath]() {
            this->removeImage(imagePath);
        });
    }

    void removeImage(const QString &imagePath) {
        QFile file(imagePath);
        if (file.exists()) {
            bool success = file.remove();
            if (!success) {
                // Log error or handle failure to delete file
                qDebug() << "Failed to delete image file:" << imagePath;
            } else {
                qDebug() << "Successfully removed image file:" << imagePath;
            }
        }
    }

    /*Q_INVOKABLE void sendUpdatedFullImages(const int batch = 10, const int limit = 100) {
    }*/
    /*Q_INVOKABLE void sendUpdatedFullImages(const int batch = 10, const int limit = 100) {
    }*/
    // Removes only the app's own regenerable files: photo thumbnails under the gallery folder.
    // Photos, gallery copies and the database are never touched.
    Q_INVOKABLE bool clearCache() {
        const bool havePictures =
            !QStandardPaths::writableLocation(QStandardPaths::PicturesLocation).isEmpty();
        const QString thumbnailsDir =
            havePictures ? getResizedImagesDirectory(true /*isForThumbnails*/) : QString();
        // An empty path would mean the current directory to QDir.
        const bool success = thumbnailsDir.endsWith(QStringLiteral("/thumbnails"))
                             && QDir(thumbnailsDir).removeRecursively();
        const QString message = success ? tr("Cache cleared. Your photos were not touched.")
                                        : tr("Could not clear the cache");
        emit dataCacheCleaningFinished(success, message);
        return success;
    }

    // The content hash of a photo, opened since the start or not
    QString hashOfPhoto(const QString &imagePath);
    // False when the file has been replaced since its hash was recorded; reads it only when its
    // size or date are new
    bool fileStillHasHash(const QString &imagePath, const QString &hash);
    // Reads the hashes not yet known off the screen's thread, which goes on meanwhile, so that
    // fileStillHasHash then answers at once
    void readHashesInBackground(const QStringList &imagePaths);
    // How many photo files have been read to know them, for tests
    static int photoFilesReadForHash();

    // Says once that a model did not run, until the ticks of the models change
    void reportModelFailed(const QString &model);

signals:
    void currentProjectChanged();
    void projectModelChanged();
    void projectDeleted(int projectId);
    void projectLockedChanged();
    void imagesPredictionsChanged();
    // The pack the photo's annotation was made with may have changed (photoPackId())
    void photoPackChanged(const QString &imagePath);
    void theFirstFileSaved(const QString& newName, const QString& thumbnailName); // Fired after the first image saved - to show it in the mainImage
    void predictionsComputed(); // Fired when on-device recognition of an opened image has finished
    void recognitionUnavailable(const QString& message); // On-device recognition could not run, e.g. no model pack
    void annotationsExportFinished(bool success, const QString& message);
    void newImageFileSaved(const QString& newName, const QString& thumbnailName); // Fired after other images saved for show them in the ListModel
    void backupDatabaseSucceeded(const QString& name);
    void backupDatabaseFailed(const QString& text);
    void userCreationFinished(bool success, const QString &message, const QString &referral,
                              int requestId);
    void pinSendingFinished(bool success, const QString &message, const QString &pin);
    void fetchObjectsFinished(bool success, QString message);
    void objectsSyncedSuccessfully();
    void objectsMapReady(const QVariantMap& objectsMap);
    // A model added to a project uses these classes a person made, under the same names
    void modelJoinedClasses(const QStringList &names);
    // Boxes that two projects both had on a photo, differing: the later of each was kept
    void boxesJoined(int count);
    void projectMadeWithoutModel();
    void tightBoxFound(int request, qreal x, qreal y, qreal width, qreal height);
    // The class of the object the box is around, only when the model is sure of it
    void boxClassSeen(int request, int classId, qreal confidence);
    // Another model of the project did not run; the boxes of the rest are shown
    void otherModelFailed(const QString &model);
    void settingsSynced(bool success, QString message, int requestId);
    void fetchSettingsFromMainFinished(bool success, QString message, int requestId);
    void settingsFetched(const QJsonObject& newSettingsJson, bool overrideAll); // To SettingsManager
    void dataCacheCleaningFinished(bool success, QString message);
    void uploadLogFinished(bool success, const QString &message);

public slots:
    void updateSettings(const Settings& updatedSettings);
    void processFirstImage(const QString& firstOpenedFile, bool recognizeIfMissing = true);

    void processAndSaveImages(const QVariant &imagesVariant, bool recognizeIfMissing = true);
    Q_INVOKABLE QString getFolderAndFileName(const QString& fullPath) const;
    // Created to let GUI(SendingPopup?) elements appear
    /*void processAndSaveImagesWrapper(const QVariant& imagesVariant) {
        qDebug() << "AiModelController::sendUpdatedFullImagesDeferWrapper";
        QTimer::singleShot(500, [this, imagesVariant]() {
            this->processAndSaveImages(imagesVariant);
        });
    }*/

private:
    // size: WxH folder under the gallery root; ignored for thumbnails. Empty size uses settings.
    QString getResizedImagesDirectory(bool isForThumbnails = false,
                                      QSize size = {}) const;
    QImage resizeImage(const QImage &originalImage, int width, int height);
    QByteArray getImageBase64Encoding(const QImage &image, const QString &format = "JPG", int quality = -1);
    QString getImageHash(const QImage &image);
    QString createThumbnail(const QString &originalFilePath);
    void batchInsertOrUpdateObjects(const QList<ObjectInfo> &objectsInfo);
public:
    // Per-photo upload size/quality at post time (does not rewrite shared Image settings).
    struct PhotoUploadEncoding {
        int imageWidth = 0;
        int imageHeight = 0;
        float imageQuality = PhotoDefaults::maxJpegQuality;
    };
    void setUploadEncodingForHash(const QString &hash, const PhotoUploadEncoding &encoding);
    void clearAllUploadEncodings();
    PhotoUploadEncoding uploadEncodingForHash(const QString &hash) const;

    // Timestamp + short hash so two photos resized in the same second never share a path.
    static QString imageCopyFileName(const QString &fileHash, const QDateTime &when)
    {
        const QString stamp = when.toString(QStringLiteral("yyyyMMdd_HHmmss"));
        QString id = fileHash.left(12);
        if (id.isEmpty())
            id = QUuid::createUuid().toString(QUuid::Id128).left(8);
        return stamp + QLatin1Char('_') + id + QStringLiteral(".jpg");
    }
    std::optional<QString> saveCopyOfImage(const QString &imagePath, const bool resized,
                                          const QString &fileHash = {});
    Q_INVOKABLE QString saveCopyOfImageFromQml(const QString &imagePath);
    Q_INVOKABLE bool imageFileExists(const QString &imageUrl) const { return QFile::exists(QQmlFile::urlToLocalFileOrQrc(imageUrl)); }
    // Session restore: oldest → newest by Files.FileID (capture/insert order).
    Q_INVOKABLE QStringList orderImagePathsByCapture(const QStringList &paths)
    {
        if (!sqlManager || paths.isEmpty())
            return paths;
        return sqlManager->orderPathsByFileId(paths);
    }
    // For the photo info sheet: name, folder, bytes, lastModified and the upright size
    // (width, height) of a photo; an empty map when the file is not there.
    Q_INVOKABLE QVariantMap photoDetails(const QString &imageUrl) const
    {
        const QFileInfo info(QQmlFile::urlToLocalFileOrQrc(imageUrl));
        if (!info.exists())
            return {};
        QImageReader reader(info.filePath());
        reader.setAutoTransform(true);
        QSize size = reader.size();
        const int transform = int(reader.transformation());
        if (transform & int(QImageIOHandler::TransformationRotate90))
            size.transpose();
        return QVariantMap{{QStringLiteral("name"), info.fileName()},
                           {QStringLiteral("folder"), info.absolutePath()},
                           {QStringLiteral("bytes"), info.size()},
                           {QStringLiteral("lastModified"), info.lastModified()},
                           {QStringLiteral("width"), size.width()},
                           {QStringLiteral("height"), size.height()}};
    }
    std::optional<QList<QVariantMap>> getPredictions(int fileId, QSize *vocSize = nullptr);
    // Loads Annotations from the DB into imagesPredictions when this session has none (batch send).
    void ensurePredictionsLoaded(const QString &hash);
    // Opens a photo into this session. When recognizeIfMissing is false (session restore),
    // Annotations are loaded as stored — including a row with zero boxes — and the detector
    // never runs. Missing Annotations still stay missing (no new row, no detect).
    bool processImageByPath(const QString& imagePath, bool recognizeIfMissing = true);
    // Runs the active pack's model on a worker thread and saves the result
    void recognizeInBackground(const QString &imagePath, const QString &fileHash, const QImage &image);
    bool processImageByPathHash(const QString& imagePath, const QString& hash);
    void clearresizedFilesForSend() {sendingResizedFiles.clear();}
    void setFileForSend(const QString& hash, const QString& path) {sendingResizedFiles.insert(hash, path);}
    std::optional<QString> getFileForSend(const QString& hash);
    // withBoxIds: for the database only; an id is never exported or uploaded
    void populateXmlDoc(QDomDocument &xmlDoc, const QString &hash, const QString &fileName, const bool resized,
                        const bool withBoxIds = false);
    // Gives every box of the photo an id that stays with it through copies, moves and renames
    void keepBoxIds(const QString &hash);
    QString generateFileNameWithAnnotations(const QString &originalFileNameHash, const QList<int> &objectClasses, const QString originalFilePath = QString(""),
                                              const QString &account = {});
    QList<int> getObjectClassesFromPredictions(const QString &fileHash);

private:
    QSet<QString> m_reportedFailedModels;
    // Per project and cloud model with photos waiting to be sent: false once it is unticked
    std::map<std::pair<int, QString>, std::shared_ptr<std::atomic_bool>> m_cloudWanted;
    QList<RemovedPhoto> m_removed;
    QList<RemovedPhoto> m_cleared;
    QStringList m_clearedPaths;
    int m_notCleared = 0;
    // Adds a model to a project or takes it out, with its classes
    bool useModel(int projectId, const QString &packId, bool used);
    static inline const QString currentProjectKey = QStringLiteral("Projects/current");
    void setCurrentProject(int projectId);
    bool m_projectLocked = false;
    void readOpenedPredictions();
    // Boxes held in memory are read again from the database, which a class change rewrote
    void reloadPredictions();
    // What a model found, with the class numbers of the pack's project and without the classes
    // deleted there
    QList<QVariantMap> inProjectClasses(const QString &packId, const QString &modelPackId,
                                        const QList<QVariantMap> &predictions);
    // The boxes a person already drew on the photo
    QList<QVariantMap> personsBoxes(const QString &fileHash) const;

    struct FileIdentityCacheEntry {
        qint64 mtimeMs = 0;
        qint64 size = -1;
        QString hash;
    };

    QString cachedHashForLocalPath(const QString &localPath) const;
    void rememberHashForLocalPath(const QString &localPath, const QString &hash) const;
    void rememberPathHash(const QString &path, const QString &hash) const;

    QVariantMap imagesPredictions;
    QMap<QString, QSharedPointer<ImageData>> openedImages;
    QPointer<SqlDataManager> sqlManager;
    Settings settings;
    QMap<QString, QString> sendingResizedFiles;
    QHash<QString, PhotoUploadEncoding> m_uploadEncodingByHash;
    // MD5 identity cache keyed by absolute path; invalidated when mtime or size change.
    mutable QHash<QString, FileIdentityCacheEntry> m_hashByPathIdentity;
    // Reverse index for getImageHashByPath (path → hash of an opened image).
    mutable QHash<QString, QString> m_pathToHash;

};


#endif // DATAOBJECT_H



