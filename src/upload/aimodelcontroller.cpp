#include "aimodelcontroller.h"
#include "brand.h"
#include "cloudconfig.h"
#include "packmanager.h"
#include "uploaddestination.h"
#include "uploadmanager.h"
#include "qimage.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QTimer>

#include <QUrl>
#include <QNetworkAccessManager>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QNetworkRequest>
#include <QUrlQuery>

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QQmlFile>
#include <QStandardPaths>

#include <QSslSocket>
#include <QtXml/QDomDocument>
#include <QFileInfo>
#include <QImageReader>
#include <QImage>
#include <QByteArray>

#include <algorithm>
#include <QVariantMap>

#include <QJsonDocument>
#include <QPointer>
#include <QSet>
#include <QSharedPointer>
#include <cstring>
#include <functional>
#include <memory>

namespace {
// SQLite takes a negative LIMIT as none
constexpr int wholeQueue = -1;
} // namespace

namespace {
// HTTP success range used when a generic upload destination answers (not the GCP JSON schema)
constexpr int httpSuccessMin = 200;
constexpr int httpSuccessMaxExclusive = 300;

// GCP keeps the account name in the file name; http and Roboflow must not receive the email.
QString fileNameForUpload(DataController &data, const QString &destId, const Settings &settings,
                          const QString &hash, bool resized)
{
    QString name = data.getNormalizedFileName(hash, resized);
    if (!(destId.isEmpty() || destId == QLatin1String(UploadDestination::gcpId)))
        name = UploadDestination::fileNameWithoutUser(name, settings.userName);
    return UploadDestination::sanitizeUploadFileName(name);
}
}

static constexpr int httpTooManyRequests = 429;
static constexpr int httpServerErrors = 500;

void AiModelController::postUploadRequest(const UploadDestination::OutgoingRequest &requestData,
                                          const std::function<void(QNetworkReply *)> &onFinished)
{
    struct Attempt {
        UploadDestination::OutgoingRequest data;
        std::function<void(QNetworkReply *)> done;
        int tries = 0;
    };
    const auto attempt = QSharedPointer<Attempt>::create();
    attempt->data = requestData;
    attempt->done = onFinished;

    // run captures itself so the finished handler can retry; clearUploadRetryRun breaks that
    // cycle after the final reply so Attempt (and data.body) can free.
    const auto run = UploadDestination::makeUploadRetryRun([this, attempt](const auto &run) {
        QNetworkRequest request(attempt->data.url);
        UploadDestination::configureUploadNetworkRequest(&request);
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QVariant(QString::fromUtf8(attempt->data.contentType)));
        for (const auto &header : attempt->data.headers)
            request.setRawHeader(header.first, header.second);
        QNetworkReply *reply = postUploadReply(request, attempt->data.body);
        // Qt 6.7.3 setTransferTimeout aborts as OperationCanceledError. Mark only that cancel
        // when elapsed >= the transfer timeout (a still-progressing reply is not timed out).
        const auto clock = QSharedPointer<QElapsedTimer>::create();
        clock->start();
        connect(reply, &QNetworkReply::finished, this, [this, attempt, reply, run, clock]() {
            if (reply->error() == QNetworkReply::OperationCanceledError
                && uploadTransferElapsedMs(*clock) >= UploadDestination::uploadTransferTimeoutMs) {
                reply->setProperty(UploadDestination::uploadTransferTimedOutProperty, true);
            }
            const bool timedOut = UploadDestination::isUploadTransferTimeout(reply);
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()
                == httpTooManyRequests) {
                m_retryAfterSeconds =
                    qMax(m_retryAfterSeconds, reply->rawHeader("Retry-After").toInt());
            }
            ++attempt->tries;
            if (attempt->tries == 1
                && UploadDestination::isRetryableUploadNetworkError(reply->error(),
                                                                    reply->errorString(),
                                                                    timedOut)) {
                qDebug() << "Upload transient network error, retrying once:" << reply->error()
                         << UploadDestination::withoutQueries(reply->errorString()) << "timedOut=" << timedOut;
                reply->deleteLater();
                (*run)();
                return;
            }
            auto done = std::move(attempt->done);
            attempt->done = {};
            UploadDestination::clearUploadRetryRun(run);
            if (done)
                done(reply);
        });
    });
    (*run)();
}

QNetworkReply *AiModelController::postUploadReply(const QNetworkRequest &request,
                                                  const QByteArray &body)
{
    return manager->post(request, body);
}

qint64 AiModelController::uploadTransferElapsedMs(const QElapsedTimer &clock) const
{
    if (m_uploadTransferElapsedOverrideMs >= 0)
        return m_uploadTransferElapsedOverrideMs;
    return clock.elapsed();
}

QByteArray convertVariantMapToByteArray(const QVariantMap& map)
{
    // Serialize the QVariantMap to JSON
    QJsonDocument jsonDoc = QJsonDocument::fromVariant(map);

    // Convert the JSON document to a QByteArray
    QByteArray byteArray = jsonDoc.toJson();

    return byteArray;
}

QVariantMap convertByteArrayToVariantMap(const QByteArray& byteArray)
{
    // Parse the JSON data from the QByteArray
    QJsonDocument jsonDoc = QJsonDocument::fromJson(byteArray);

    // Convert the JSON document to a QVariantMap
    QVariantMap map = jsonDoc.toVariant().toMap();

    return map;
}

AiModelController::AiModelController(DataController& dataController_, QPointer<SqlDataManager> sqlManager_,
                                     QObject *parent)
    : dataController(dataController_), sqlManager(sqlManager_), QObject{parent}
{
    qDebug() << "Device supports OpenSSL: " << QSslSocket::supportsSsl();

    manager = new QNetworkAccessManager(this);

    connect(this, &AiModelController::sendAnnotationToSaveAnswerReady, this,
            [this](const QVariantMap &, const QString &hash, bool success) {
                if (success)
                    noteUploadSuccess(hash);
            });
    connect(this, &AiModelController::sendAnnotationToSaveAnswerReady, this, &AiModelController::onSendAnnotationToSaveAnswerReady);

    // When the image will be processed (saved on cloud and sent annotations if they exist) there will be a signal imageProcessedSignal
    connect(this, &AiModelController::imageProcessedSignal, this, [&](int sender, QString hash) {
        qDebug() << "AiModelController::sendUpdatedFullImages -> imageProcessedSignal" << "[" << sender << "|" << hash << "]" << "lambda in batchProcess, callbackCounter before=" << callbackCounter;
        callbackCounter--;
        qDebug() << "AiModelController::sendUpdatedFullImages -> imageProcessedSignal lambda in batchProcess, callbackCounter after=" << callbackCounter;
    });
}

void AiModelController::updateSettings(const Settings &updatedSettings)
{
    qDebug() << "updateSettings in AiModelController";
    settings = updatedSettings;
}

void AiModelController::onSendImageToRecognizeFinish(QNetworkReply *rep)
{
    if (!rep) {
        qDebug() << "AiModelController::onSendImageToRecognizeFinish rep ptr is null";
        return;
    }
    qDebug() << "on Finish called";
    int i;
    QString data = static_cast<QString>(rep->readAll()); // bytes
    rep->deleteLater();

    // Parse the data as a JSON document
    QJsonDocument jsonDoc = QJsonDocument::fromJson(data.toUtf8());

    // Get the root object of the JSON document
    //QJsonObject jsonObject = jsonDoc.object();

    // Get the predictions array from the root object
    QJsonArray jsonArray = jsonDoc.object().value("predictions").toArray();


    // Clear the predictions variable before adding new data
    predictions.clear();

    // Iterate over the JSON array and convert each prediction object to a QVariantMap
    foreach (const QJsonValue &value, jsonArray) {
        QJsonObject obj = value.toObject();
        QVariantMap prediction;
        prediction["x"] = obj["x"].toDouble();
        prediction["y"] = obj["y"].toDouble();
        prediction["width"] = obj["width"].toDouble();
        prediction["height"] = obj["height"].toDouble();
        prediction["confidence"] = obj["confidence"].toDouble();
        prediction["class"] = obj["class"].toString();

        // Append the prediction map to the predictions list
        predictions.append(prediction);
    }

    // write to data controller predictions
    dataController.addPredictionVariantMap(currentFileName, predictions);
    //qDebug() << predictions;
    // Emit the signal with the predictions list as an argument
    //emit predictionsReady(predictions);// <-replace and not send predictions directly
    emit predictionsReady();// <-replace and not send predictions directly
    qDebug() << "response QJson doc" << jsonDoc;
}

void AiModelController::error(QNetworkReply::NetworkError err)
{
    qDebug() << "AiModelController::error" << err;
}

void AiModelController::changePredictionsToAnnotations(const QVariantList &annotations)
{
    qDebug() << "AiModelController changePredictionsToAnnotations DEPRECATED - DO NOT USE IR";
    return;
    qDebug() << annotations;
    qDebug() << "AiModelController::changePredictionsToAnnotations called";
    // as we sent new annotations from the Client, we clean all current predictions (from Server)
    // and replace them to annotations from Client. Amnnotations could be changed on Client to more precise, or
    // to correct class, or correct recangle szie etc.
    predictions.clear();
    for (auto annotationListItem : annotations) {
        QVariantMap annotation = annotationListItem.toMap();
        qDebug() << "AiModelController::changePredictionsToAnnotations annotation:" << annotation;
        QVariantMap prediction;
        prediction["x"] = annotation["x"].toDouble();
        prediction["y"] = annotation["y"].toDouble();
        prediction["width"] = annotation["width"].toDouble();
        prediction["height"] = annotation["height"].toDouble();
        prediction["confidence"] = annotation["confidence"].toDouble();
        prediction["class"] = annotation["class"].toString();

        // Append the prediction map to the predictions list
        predictions.append(prediction);
        qDebug() << "AiModelController::changePredictionsToAnnotations predictions new size:" << predictions.size();
    }
}

void AiModelController::saveCapturedPictureButtonClicked(const QString &pathToImage)
{
    qDebug() << "saveCapturedPictureButtonClicked called" <<  pathToImage;
    saveCapturedPictureReady(pathToImage);
}

void AiModelController::sendAllImagesToRecognize()
{
    qDebug() << "sendAllImagesToRecognize";
    QStringList openImages = dataController.getOpenedImagesNameHashes();
    for (auto pathHash : openImages)
    {
        sendImageToRecognizeByHash(pathHash);
    }
}

QByteArray AiModelController::getImageBase64EncodingByFileHash(const QString& fileHash)
{
    const QString filePath = dataController.getImagePathHash(fileHash);
    return dataController.getImageDataByPath(filePath).toBase64();
}

void AiModelController::sendImageToRecognizeByHash(const QString& hash)
{
    QByteArray base64Encoding = getImageBase64EncodingByFileHash(hash);

    sendImageToRecognize(base64Encoding, hash);
}

void AiModelController::sendCurrentImageToRecognize()
{
    if (true/*!settings.recognizeOnClick*/) // Do not use online recognition at the moment
    {
        emit predictionsNotAskedReady(); // For letting UI know that the operation is completed // TODO - maybe check setting on UI and do not emit at all
        return;
    }

    Q_ASSERT(settings.recognizeOnClick);// Delete if use online recognition
    QString path = currentFileName;
    //filePath = currentFileName;
    qDebug() << "Open button clicked: " << path;

    if (dataController.ifConstainsPredictionsByFileName(path)) {
        emit predictionsReady();
        return;
    }

    sendImageToRecognizeByHash(dataController.getImageHashByPath(path));
}

void AiModelController::sendImagesClicked(bool resized)
{
    qDebug() << "Send full button clicked";
    //if send only active
    sendImages(resized ? SendingType::RESIZED_IMAGE : SendingType::FULL_IMAGE);
}

void AiModelController::sendImageToRecognize(const QByteArray& base64EncodedImage, const QString& hash)
{
    // roboflowUrl is a free-form address, so both kinds must be allowed
    if (!UploadDestination::isAllowedByBrand(QString::fromLatin1(UploadDestination::roboflowDatasetId))
        || !UploadDestination::isAllowedByBrand(QString::fromLatin1(UploadDestination::httpId)))
        return;
    imageId = 0;

    //const QString fileName = dataController.generate!AndStoreFileName(hash);
    const QString fileName = dataController.getNormalizedFileName(hash, false /*isResized*/);
    QString path = settings.roboflowUrl + settings.roboflowApiKey;
    path.append("&name=").append(fileName);
    qDebug() << "path=" << settings.roboflowUrl << "...&name=" << fileName;
    QUrl testUrl(path);
    QNetworkRequest request(testUrl);

    request.setHeader(QNetworkRequest::ContentTypeHeader, QVariant("application/x-www-form-urlencoded"));//"Content-Type": "application/x-www-form-urlencoded"

    QNetworkReply *reply = manager->post(request, base64EncodedImage);
    connect(reply, SIGNAL(finished(QNetworkReply*)),this,SLOT(onSendImageToRecognizeFinish(QNetworkReply*)));

    qDebug() << "reply:" << reply->error();
    qDebug() << "sendImageToRecognize reply data :" <<  static_cast<QString>(reply->readAll()); // bytes;
}

void AiModelController::sendImageToSaveWithAnnotations(const QByteArray &base64EncodedImage, const QString& hash) // annoations will be saved in sync answer onSendImageToSaveFinish
{
    qDebug() << "AiModelController::sendImageToSaveWithAnnotations";
    if (!UploadDestination::isAllowedByBrand(QString::fromLatin1(UploadDestination::roboflowDatasetId)))
        return;

    QString pathUrl = CloudConfig::endpoint(QStringLiteral("roboflowDataset")).toString() + "/upload?api_key=" + settings.roboflowApiKey; // TODO add a QUrlQuery as it is done for annotations
//    QString pathUrl = settings.roboflowUrl + settings.roboflowApiKey;
    //const QString fileName = dataController.generate!AndStoreFileName(hash);
    const QString fileName = dataController.getNormalizedFileName(hash, false /*isResized*/); // TODO here is resized image sent, change code if needed when return to Roboflow send
    pathUrl.append("&name=").append(fileName);
    QUrl testUrl(pathUrl);
    QNetworkRequest request(testUrl);

    request.setHeader(QNetworkRequest::ContentTypeHeader, QVariant("application/x-www-form-urlencoded"));

    QNetworkReply *reply = manager->post(request, base64EncodedImage);

    connect(reply, &QNetworkReply::finished, this, [reply, this, hash]() {
        onSendImageToSaveFinish(reply, hash);
    });

    qDebug() << "reply:" << reply->error();
}

QString AiModelController::refusalOfDestination(const QString &hash, const PhotoSendPlan &plan)
{
    if (!UploadDestination::restrictsUploadToBundledPack(plan.destinationId))
        return QString();
    const auto destination = [this] {
        return m_uploadManager
                   ? m_uploadManager->translatedName(QString::fromLatin1(UploadDestination::gcpId),
                                                     QStringLiteral("GCP"))
                   : tr("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::displayName()));
    };
    if (dataController.annotatedWithOtherPack(hash))
        return tr("%1 does not accept photos from this model").arg(destination());
    // Sending the other boxes alone would make the photo look fully labelled
    const QStringList unknown = dataController.classesUnknownToServer(hash);
    if (!unknown.isEmpty())
        return tr("%1 does not know these classes: %2. The photo is not sent.")
            .arg(destination(), unknown.join(QStringLiteral(", ")));
    return QString();
}

void AiModelController::sendImageToGoogleCloud(const QByteArray &base64EncodedImage,
                                               const QString &hash, const PhotoSendPlan &plan)
{
    qDebug() << "AiModelController::sendImageToGoogleCloud, hash = " << hash;

    connect(manager, &QObject::destroyed, this, [](QObject *obj) {
        qDebug() << "QNetworkAccessManager is being deleted:" << obj;
    });

    if (isPackSendStopped(plan.uploadPackId)) {
        emitStoppedUploadAnswers(hash, plan.uploadPackId);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        return;
    }

    // A refused photo gets a failed row instead of being dropped silently
    if (const QString reason = refusalOfDestination(hash, plan); !reason.isEmpty()) {
        qDebug() << "AiModelController::sendImageToGoogleCloud:" << reason
                 << dataController.getImagePathHash(hash);
        if (sqlManager) {
            SendHistoryRecord record;
            record.fileHash = hash;
            record.sendFileDate = QDateTime::currentDateTime();
            record.sendFileName = QFileInfo(dataController.getImagePathHash(hash)).fileName();
            if (record.sendFileName.isEmpty())
                record.sendFileName = hash;
            record.sendFileStatus = sendStatus::failed;
            record.sendFileComment = reason;
            if (!sqlManager->updateFileSendByHash(hash, record))
                qDebug() << "Failed to record GCP refusal for" << hash;
        }
        emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", reason}}, hash,
                                        false);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", reason}}, hash, false);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        return;
    }

    if (m_uploadManager) {
        QString reason;
        const auto cannot = m_uploadManager->cannotSendReasonForSettings(
            plan.settings, settings.userName, &reason, plan.destination.get());
        if (cannot != UploadDestination::CannotSendReason::Ok) {
            qDebug() << "AiModelController::sendImageToGoogleCloud:" << reason;
            const QString bannerName =
                cannot == UploadDestination::CannotSendReason::NotSetUp
                    ? packDisplayName(plan.uploadPackId)
                    : plan.destinationLabel;
            noteUploadFailure(QNetworkReply::NoError, 0, reason, stopReasonFromCannotSend(cannot),
                              plan.host, plan.uploadPackId, reason, bannerName);
            // Resolve the row and delete any resized temp (same signals as other early failures).
            emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", reason}}, hash,
                                            false);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", reason}}, hash, false);
            imageProcessedSignal(OnSendImageGoogleError, hash);
            return;
        }
    }

    // The photo could not be read or re-encoded without metadata: never send an empty body
    if (base64EncodedImage.isEmpty()) {
        const QString photo = dataController.getImagePathHash(hash);
        QString onDisk = QQmlFile::urlToLocalFileOrQrc(photo);
        if (onDisk.isEmpty())
            onDisk = photo;
        const QString reason = !photo.isEmpty() && !QFileInfo::exists(onDisk)
                                   ? tr("The photo file is gone")
                                   : tr("Could not prepare the photo for sending");
        qDebug() << "AiModelController::sendImageToGoogleCloud:" << reason << hash;
        if (sqlManager) {
            SendHistoryRecord record;
            record.fileHash = hash;
            record.sendFileDate = QDateTime::currentDateTime();
            record.sendFileName = QFileInfo(dataController.getImagePathHash(hash)).fileName();
            if (record.sendFileName.isEmpty())
                record.sendFileName = hash;
            record.sendFileStatus = sendStatus::failed;
            record.sendFileComment = reason;
            if (!sqlManager->updateFileSendByHash(hash, record))
                qDebug() << "Failed to record photo encoding failure for" << hash;
        }
        emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", reason}}, hash,
                                        false);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", reason}}, hash, false);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        return;
    }

    if (plan.destinationId == QLatin1String(UploadDestination::huggingFaceDatasetId)) {
        sendPhotoToHuggingFace(QByteArray::fromBase64(base64EncodedImage), hash, plan);
        return;
    }

    const QString fileName =
        fileNameForUpload(dataController, plan.destinationId, settings, hash, plan.resized);
    UploadDestination::FileSend send;
    send.imageBody = base64EncodedImage;
    send.fileName = fileName;
    send.userName = settings.userName;
    send.resized = plan.resized;
    send.imageWidth = plan.encoding.imageWidth;
    send.imageHeight = plan.encoding.imageHeight;

    QString error;
    if (!plan.destination) {
        error = QStringLiteral("Upload destination is missing");
        qDebug() << "AiModelController::sendImageToGoogleCloud:" << error;
        emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", error}}, hash, false);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", error}}, hash, false);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        return;
    }
    const auto requestData = plan.destination->fileRequest(send, &error);
    if (!requestData) {
        qDebug() << "AiModelController::sendImageToGoogleCloud:" << error;
        emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", error}}, hash, false);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", error}}, hash, false);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        return;
    }

    postUploadRequest(*requestData, [this, hash, plan](QNetworkReply *reply) {
        qDebug() << "AiModelController::sendImageToGoogleCloud QNetworkReply::finished, hash = " << hash;
        if (reply->error() != QNetworkReply::NoError) {
            qDebug() << "Network error occurred:" << UploadDestination::withoutQueries(reply->errorString());
            qDebug() << "Error code:" << reply->error();
        }
        onSendImageToSaveGoogleCloudFinish(reply, hash, plan);
    });

    emit sendImageToSave(dataController.getImageOriginalPathHash(hash), hash);
}

// Outdated. To change/move to settings/URL, userid->username, check with google analogue for other diff
void AiModelController::sendAnnotationToSave(const QString &hash, bool isForce)
{
    qDebug() << "AiModelController::sendAnnotationToSave";
    if (!UploadDestination::isAllowedByBrand(QString::fromLatin1(UploadDestination::roboflowDatasetId)))
        return;

    const QString key = settings.roboflowApiKey;

    // send annotation
    // Create a QDomDocument to hold the XML data
    // TODOTODO!!!!!! change to main image as it is in GCP method
    QDomDocument xmlDoc;

    //const QString fileName = dataController.generateAndStoreFileName(hash);
    const QString fileName = dataController.getNormalizedFileName(hash, false /*isResized*/); // TODO this code is not tested as it was used with Roboflow, while in ti,e of this code - GCP is used, check, probavly add resized param when return to Roboflow

    // Create the root element of the XML document

    // Convert the QByteArray base64Encoding to a QImage object using the fromData() method
    // Create an empty QImage object
    //QImage image;
    const QString filePath = dataController.getImagePathHash(hash);

    // Send full images to Roboflow
    // This method was deprecated due to transition to GCP, but if Robofow support will be returned, it is needed to test this method
    dataController.populateXmlDoc(xmlDoc, hash, fileName, false/*resized*/);


    QFileInfo fi(fileName);
    const QString annotationFilename = dataController.getAnnotationName(fi.fileName());
    qDebug() << "AiModelController::annotationFilename: " << annotationFilename;

    // Read Annotation as String
    const QByteArray annotation = xmlDoc.toByteArray();
    qDebug() << "AiModelController::annotation: " << annotation;

    // Convert the QDomDocument to a QString
    QString xmlString = xmlDoc.toString();
    qDebug() << "AiModelController::annotation sring: " << xmlString;

    // Print or save the XML string as needed
    //qDebug() << xmlString;

    QString pathUrl = CloudConfig::endpoint(QStringLiteral("roboflowDataset")).toString() + "/annotate/" + imageId;
    pathUrl.append("?api_key=").append(key);
    pathUrl.append("&name=").append(annotationFilename);
    if (isForce) {
        pathUrl.append("&overwrite=true");
    }
    QUrl testUrl(pathUrl);
    QNetworkRequest request(testUrl);

    request.setHeader(QNetworkRequest::ContentTypeHeader, QVariant("text/plain"));


    QNetworkReply *reply = manager->post(request, annotation);

    connect(reply, &QNetworkReply::finished, this, [reply, this, hash]() {
        onSendAnnotationToSave(reply, hash);
    });

    qDebug() << "reply:" << reply->error();
}

void AiModelController::sendPhotoToHuggingFace(const QByteArray &jpeg, const QString &hash,
                                               const PhotoSendPlan &plan)
{
    // Batch send of photos not opened this session: boxes live in the DB, not in memory.
    dataController.ensurePredictionsLoaded(hash);
    dataController.setUploadEncodingForHash(hash, plan.encoding);

    const QString stored = HuggingFace::photoKey(hash, dataController.currentProject());
    QDomDocument xml;
    dataController.populateXmlDoc(xml, hash, HuggingFace::photoFileName(stored), plan.resized);
    QMap<int, QString> labelmap;
    const QVariantMap names = dataController.classNamesOfPack(plan.annotationPackId);
    for (auto it = names.begin(); it != names.end(); ++it) {
        bool ok = false;
        const int id = it.key().toInt(&ok);
        if (ok)
            labelmap.insert(id, it.value().toString());
    }
    QString error;
    const auto metadata = HuggingFace::metadataLineFromVoc(
        xml.toByteArray(), labelmap, HuggingFace::photoFileName(stored), &error);
    if (!metadata) {
        onHuggingFacePhotoFinished({false, 0, QNetworkReply::NoError, error}, hash, plan);
        return;
    }

    const QString key = UploadDestination::destinationIdentity(
        plan.destinationId, plan.settings.huggingFace.repo, {}, {}, plan.settings.huggingFaceToken);
    HuggingFace::Uploader *&uploader = m_huggingFaceUploaders[key];
    if (!uploader) {
        uploader = new HuggingFace::Uploader(manager, m_huggingFaceEndpoint,
                                             plan.settings.huggingFace.repo,
                                             plan.settings.huggingFaceToken, this);
    }
    emit sendImageToSave(dataController.getImageOriginalPathHash(hash), hash);
    uploader->add({stored, jpeg, *metadata}, [this, hash, plan](const HuggingFace::Result &result) {
        onHuggingFacePhotoFinished(result, hash, plan);
    });
}

// The commit holds the photo and its boxes together, so one answer settles both.
void AiModelController::onHuggingFacePhotoFinished(const HuggingFace::Result &result,
                                                   const QString &hash, const PhotoSendPlan &plan)
{
    if (!result.ok && result.stopRun) {
        noteUploadFailure(result.networkError, result.httpStatus, result.message,
                          UploadStopReason::Configuration, plan.host, plan.uploadPackId,
                          result.message, plan.destinationLabel);
    } else if (!result.ok
               && (result.httpStatus > 0 || result.networkError != QNetworkReply::NoError)) {
        noteUploadFailure(result.networkError, result.httpStatus, result.message,
                          stopReasonFromReply(result.networkError, result.httpStatus), plan.host,
                          plan.uploadPackId, {}, plan.destinationLabel);
    }
    const QString comment = result.ok ? QStringLiteral("Image sent successfully") : result.message;
    if (sqlManager) {
        SendHistoryRecord record;
        record.fileHash = hash;
        record.sendFileDate = QDateTime::currentDateTime();
        record.sendFileName = HuggingFace::photoFileName(
            HuggingFace::photoKey(hash, dataController.currentProject()));
        record.sendFileStatus = result.ok ? sendStatus::succeeded : sendStatus::rescheduled;
        record.sendFileComment = comment;
        if (!sqlManager->updateFileSendByHash(hash, record))
            qDebug() << "Failed to update send status for hash" << hash;
    }
    recordAnnotationSendStatus(hash, result.ok ? sendStatus::succeeded : sendStatus::failed,
                               result.ok ? QStringLiteral("Annotation sent successfully") : comment);

    const QVariantMap answer = result.ok
        ? QVariantMap{{"success", true}}
        : QVariantMap{{"status", "Error"}, {"message", result.message}};
    emit sendImageToSaveAnswerReady(answer, hash, result.ok);
    emit sendAnnotationToSaveAnswerReady(answer, hash, result.ok);
    imageProcessedSignal(result.ok ? OnSendAnnoGoogleFinishSuccess : OnSendImageGoogleError, hash);
}

void AiModelController::sendAnnotationToSaveGoogle(const QString &hash, const PhotoSendPlan &plan,
                                                   bool isForce)
{
    qDebug() << "AiModelController::sendAnnotationToSaveGCP, hash = " << hash << "resized|force = " << plan.resized << "|" << isForce;

    // Batch send of photos not opened this session: boxes live in the DB, not in memory.
    dataController.ensurePredictionsLoaded(hash);

    QList<QVariantMap> predictionsByHash = dataController.getImagesPredictionsByFileNameHash(hash);

    // File names and VOC sizes read the pinned encoding; endSendRun may have cleared it already.
    dataController.setUploadEncodingForHash(hash, plan.encoding);
    const QString destId = plan.destinationId;
    const bool useResized = plan.resized;

    // GCP only collects the built-in pack; HTTP and Roboflow take any pack's boxes
    if (UploadDestination::restrictsUploadToBundledPack(destId)
        && dataController.annotatedWithOtherPack(hash)) {
        qDebug() << "Annotation not sent, it was made with another model pack:" << dataController.getImagePathHash(hash);
        predictionsByHash.clear();
    }

    if (!predictionsByHash.empty()) {
        if (const QString reason = refusalOfDestination(hash, plan); !reason.isEmpty()) {
            qDebug() << "AiModelController::sendAnnotationToSaveGoogle:" << reason;
            recordAnnotationSendStatus(hash, sendStatus::failed, reason);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", reason}}, hash, false);
            imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
            return;
        }
    }

    if (predictionsByHash.empty()) {
        qDebug() << "No Annotations [no annotations] sent by file:" << dataController.getImagePathHash(hash);
        // Mark annotation send complete so status-based selection does not treat NULL as incomplete
        // and resend this photo on every run (no-boxes / other-pack-cleared paths).
        recordAnnotationSendStatus(hash, sendStatus::succeeded, QStringLiteral("No annotations to send"));
        // let QML know that we finished, we have not sent annotation, but call corresponding signal like we have sent.
        // In this case the file in the list will become green and all checks ends.
        emit sendAnnotationToSaveAnswerReady(QVariantMap(), hash, true);

        // For batch send, ignored when send opened from GUI files
        imageProcessedSignal(OnSendAnnoGooglePredictionEmpty, hash);
        return;
    }

    // send annotation
    // Create a QDomDocument to hold the XML data
    QDomDocument xmlDoc;

    const QString fileName =
        fileNameForUpload(dataController, destId, settings, hash, useResized);
    if (useResized) {
        auto newResizedFileNameOpt = dataController.getFileForSend(hash);
        if (!newResizedFileNameOpt)
        {
            qDebug() << "No Annotations [no resized file] sent by file:" << dataController.getImagePathHash(hash);
            // For batch send, ignored when send opened from GUI files, is not used for resized, but let it be here sins there is an early return
            imageProcessedSignal(OnSendAnnoGoogleResizedNoName, hash);
            return;
        }
    }
    dataController.populateXmlDoc(xmlDoc, hash, fileName, useResized);
    //dataController.saveAnnotationToDatabase(xmlDoc, fileName, hash); // DO NOT save annotation to the DB yet - there is original file's annotation

    QFileInfo fi(fileName);
    const QString annotationFilename = dataController.getAnnotationName(fi.fileName());
    qDebug() << "AiModelController::annotationFilename: " << annotationFilename;

    // Read Annotation as String
    const QByteArray annotation = xmlDoc.toByteArray();
    qDebug() << "AiModelController::annotation: " << annotation;

    // Convert the QDomDocument to a QString
    QString xmlString = xmlDoc.toString();
    qDebug() << "AiModelController::annotation string: " << xmlString;

    if (m_uploadManager) {
        QString reason;
        const auto cannot = m_uploadManager->cannotSendReasonForSettings(
            plan.settings, settings.userName, &reason, plan.destination.get());
        if (cannot != UploadDestination::CannotSendReason::Ok) {
            qDebug() << "AiModelController::sendAnnotationToSaveGoogle:" << reason;
            const QString bannerName =
                cannot == UploadDestination::CannotSendReason::NotSetUp
                    ? packDisplayName(plan.uploadPackId)
                    : plan.destinationLabel;
            noteUploadFailure(QNetworkReply::NoError, 0, reason, stopReasonFromCannotSend(cannot),
                              plan.host, plan.uploadPackId, reason, bannerName);
            recordAnnotationSendStatus(hash, sendStatus::failed, reason);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", reason}}, hash, false);
            imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
            return;
        }
    }

    UploadDestination::AnnotationSend send;
    send.annotationBody = annotation;
    send.annotationFileName = annotationFilename;
    send.userName = settings.userName;
    send.resized = useResized;
    // Boxes already in a Roboflow project may have been corrected there: never replace them
    send.overwrite = isForce && destId != QLatin1String(UploadDestination::roboflowDatasetId);
    send.imageWidth = plan.encoding.imageWidth;
    send.imageHeight = plan.encoding.imageHeight;
    send.remoteImageId = imageId;

    // Labels always come from the photo's own pack, even when the destination is overridden.
    if (destId == QLatin1String(UploadDestination::roboflowDatasetId)) {
        QMap<int, QString> labelmap;
        const QVariantMap names = dataController.classNamesOfPack(plan.annotationPackId);
        for (auto it = names.begin(); it != names.end(); ++it) {
            bool ok = false;
            const int id = it.key().toInt(&ok);
            if (ok)
                labelmap.insert(id, it.value().toString());
        }
        QString yoloError;
        const auto yolo = UploadDestination::roboflowAnnotationBodyFromVoc(annotation, labelmap, &yoloError);
        if (!yolo) {
            qDebug() << "AiModelController::sendAnnotationToSaveGoogle:" << yoloError;
            recordAnnotationSendStatus(hash, sendStatus::failed, yoloError);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", yoloError}}, hash, false);
            imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
            return;
        }
        send.annotationBody = *yolo;
        QFileInfo stem(fileName);
        send.annotationFileName = stem.completeBaseName() + QStringLiteral(".txt");
    } else if (UploadDestination::restrictsUploadToBundledPack(destId)) {
        send.annotationBody =
            UploadDestination::withServerClassNumbers(annotation, dataController.cloudClassNumbers(hash));
        // The boxes may have changed since the photo went
        if (send.annotationBody.isEmpty()) {
            const QString reason = tr("A box has a class the cloud does not know");
            recordAnnotationSendStatus(hash, sendStatus::failed, reason);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", reason}}, hash, false);
            imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
            return;
        }
    } else if (destId == QLatin1String(UploadDestination::httpId)) {
        // Own server: class labels + photo pack id, no device path.
        QMap<int, QString> labelmap;
        const QString annoPackId = plan.annotationPackId;
        const QVariantMap names = dataController.classNamesOfPack(annoPackId);
        for (auto it = names.begin(); it != names.end(); ++it) {
            bool ok = false;
            const int id = it.key().toInt(&ok);
            if (ok)
                labelmap.insert(id, it.value().toString());
        }
        QString httpError;
        const auto httpBody =
            UploadDestination::httpAnnotationBodyFromVoc(annotation, labelmap, annoPackId, &httpError);
        if (!httpBody) {
            qDebug() << "AiModelController::sendAnnotationToSaveGoogle:" << httpError;
            recordAnnotationSendStatus(hash, sendStatus::failed, httpError);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", httpError}}, hash, false);
            imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
            return;
        }
        send.annotationBody = *httpBody;
    }

    QString error;
    if (!plan.destination) {
        error = QStringLiteral("Upload destination is missing");
        recordAnnotationSendStatus(hash, sendStatus::failed, error);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", error}}, hash, false);
        imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
        return;
    }
    const auto requestData = plan.destination->annotationRequest(send, &error);
    if (!requestData) {
        // HTTP destination may omit an annotation URL: the photo alone is enough
        if (error.contains(QStringLiteral("no annotation address"))) {
            qDebug() << "AiModelController::sendAnnotationToSaveGoogle: skipping annotations:" << error;
            recordAnnotationSendStatus(hash, sendStatus::succeeded,
                                       QStringLiteral("No annotation address (skipped)"));
            emit sendAnnotationToSaveAnswerReady(QVariantMap(), hash, true);
            imageProcessedSignal(OnSendAnnoGooglePredictionEmpty, hash);
            return;
        }
        qDebug() << "AiModelController::sendAnnotationToSaveGoogle:" << error;
        recordAnnotationSendStatus(hash, sendStatus::failed, error);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", error}}, hash, false);
        imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
        return;
    }

    postUploadRequest(*requestData, [this, hash, plan](QNetworkReply *reply) {
        qDebug() << "AiModelController::sendAnnotationToSaveGoogle lambda hash = " << hash;
        onSendAnnotationToGoogleSave(reply, hash, plan);
    });

    emit progressInImagesSendingProcessing(hash, hash);
}

// TODO add hash of forced file
void AiModelController::forceSendAnnotationToSave()
{
    qDebug() << "qmlForceSendAnnotationToSave -> forceSendAnnotationToSave";
    //const QString fileName = dataController.generate!AndStoreFileName(hash);
    //sendAnnotationToSave(true/*isForce*/);
}

void AiModelController::sendImageToEmail(const QByteArray &base64EncodedImage)
{
    qDebug() << "AiModelController::sendImageToEmail: DUMMY";
}

void AiModelController::onSendImageToSaveFinish(QNetworkReply *rep, const QString& hash)
{
    qDebug() << "AiModelController::onSendImageToSaveFinish";

    if (!rep) {
        qDebug() << "AiModelController::onSendImageToSaveFinish rep ptr is null";
        return;
    }
    QString data = static_cast<QString>(rep->readAll()); // bytes
    rep->deleteLater();
    // Parse the data as a JSON document
    QJsonDocument jsonDoc = QJsonDocument::fromJson(data.toUtf8());
    qDebug() << jsonDoc;

    imageId = jsonDoc.object().value("id").toString(); // TODO - save ID to internal DB QJsonDocument({"id":"03PEFm8sGvtFD5WhilYw","success":true})

    qDebug() << "AiModelController::onSendImageToSaveFinish imageId = " << imageId;

    if (jsonDoc.object().value("duplicate").toBool()) {
        qDebug() << "AiModelController::onSendImageToRecognizeFinish: image already saved, continue to send annotations:" << jsonDoc;
    }
    emit sendImageToSaveAnswerReady(jsonDoc.toVariant().toMap(), hash, true/*success*/); // TODO this might not working since GCP part ois mostly tested
    sendAnnotationToSave(hash);
}

void AiModelController::onSendImageToSaveGoogleCloudFinish(QNetworkReply *rep, const QString &hash,
                                                           const PhotoSendPlan &plan)
{
    qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish, hash = " << hash;

    if (!rep) {
        qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish rep ptr is null";
        imageProcessedSignal(OnSendImageGoogleRepNull, hash);
        return;
    }

    // File names read the pinned encoding; endSendRun may have cleared it already.
    dataController.setUploadEncodingForHash(hash, plan.encoding);
    const QString uploadPackId = plan.uploadPackId;
    const QString destId = plan.destinationId;
    const QString host = plan.host;
    const bool useResized = plan.resized;

    // HTTP and Roboflow are not the GCP JSON schema: HTTP success is enough; Roboflow also
    // returns an image id that the annotation step needs.
    const bool genericHttp = destId == QLatin1String(UploadDestination::httpId);
    const bool roboflow = destId == QLatin1String(UploadDestination::roboflowDatasetId);
    if (genericHttp || roboflow) {
        const int status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto networkErrorCode = rep->error();
        const bool networkOk = networkErrorCode == QNetworkReply::NoError && status >= httpSuccessMin
                               && status < httpSuccessMaxExclusive;
        const QString networkError = UploadDestination::withoutQueries(rep->errorString());
        const bool transferTimedOut = UploadDestination::isUploadTransferTimeout(rep);
        const QByteArray raw = rep->readAll();
        rep->deleteLater();

        QString remoteId;
        QString parseError;
        if (roboflow && networkOk) {
            const QJsonDocument jsonDoc = QJsonDocument::fromJson(raw);
            remoteId = jsonDoc.object().value(QStringLiteral("id")).toString();
            if (remoteId.isEmpty())
                parseError = QStringLiteral("Roboflow upload answer had no image id");
            else
                imageId = remoteId; // annotationRequest reads this via AnnotationSend.remoteImageId
        }

        const bool ok = networkOk && parseError.isEmpty();
        const bool fatal = !ok
                           && noteUploadFailure(networkErrorCode, status, networkError,
                                                stopReasonFromReply(networkErrorCode, status), host,
                                                uploadPackId, {}, plan.destinationLabel);
        SendHistoryRecord record;
        record.sendFileDate = QDateTime::currentDateTime();
        record.sendFileName =
            fileNameForUpload(dataController, destId, settings, hash, useResized);
        record.fileHash = hash;
        if (ok) {
            record.sendFileStatus = sendStatus::succeeded;
            record.sendFileComment = QStringLiteral("Image sent successfully");
            emit sendImageToSaveAnswerReady(QVariantMap{{"success", true}, {"id", remoteId}}, hash, true);
            sendAnnotationToSaveGoogle(hash, plan);
        } else {
            const QString packStop = m_sendRunStopMessages.value(uploadPackId);
            const QString message = fatal && !packStop.isEmpty()
                                       ? packStop
                                       : (parseError.isEmpty()
                                              ? UploadDestination::uploadFailureComment(
                                                    networkErrorCode, networkError, transferTimedOut,
                                                    status)
                                              : parseError);
            record.sendFileStatus = sendStatus::rescheduled;
            record.sendFileComment = message;
            emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", message}}, hash, false);
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", message}}, hash, false);
            imageProcessedSignal(OnSendImageGoogleError, hash);
        }
        if (!sqlManager->updateFileSendByHash(hash, record))
            qDebug() << "updateFileSendByHash error for upload" << hash;
        return;
    }

    // GCP: no-reply / network-level errors and 401/403 classify first (fatal ones stop the pack).
    // Any reply with a body is parsed first — 409 duplicate_duplicate is success, other 4xx keep
    // the server's message (classify-before-parse would turn real 409 duplicates into failures).
    const int gcpStatus = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto gcpNetworkError = rep->error();
    const QString gcpNetworkErrorString = UploadDestination::withoutQueries(rep->errorString());
    const bool gcpTransferTimedOut = UploadDestination::isUploadTransferTimeout(rep);
    const QByteArray gcpRaw = rep->readAll();
    rep->deleteLater();
    const QString gcpFileName = fileNameForUpload(dataController,
                                                  destId.isEmpty()
                                                      ? QString::fromLatin1(UploadDestination::gcpId)
                                                      : destId,
                                                  settings, hash, useResized);
    const bool authStatus = gcpStatus == UploadDestination::httpUnauthorized
                            || gcpStatus == UploadDestination::httpForbidden
                            || gcpNetworkError == QNetworkReply::AuthenticationRequiredError
                            || gcpNetworkError == QNetworkReply::ContentAccessDenied;
    const bool networkLevelFailure =
        gcpNetworkError != QNetworkReply::NoError && gcpStatus == 0 && gcpRaw.isEmpty();
    if (authStatus || networkLevelFailure) {
        const bool fatal =
            noteUploadFailure(gcpNetworkError, gcpStatus, gcpNetworkErrorString,
                              stopReasonFromReply(gcpNetworkError, gcpStatus), host, uploadPackId,
                              {}, plan.destinationLabel);
        SendHistoryRecord record;
        record.sendFileDate = QDateTime::currentDateTime();
        record.sendFileName = gcpFileName;
        record.fileHash = hash;
        const QString packStop = m_sendRunStopMessages.value(uploadPackId);
        const QString message =
            fatal && !packStop.isEmpty()
                ? packStop
                : UploadDestination::uploadFailureComment(gcpNetworkError, gcpNetworkErrorString,
                                                          gcpTransferTimedOut, gcpStatus);
        record.sendFileStatus = sendStatus::rescheduled;
        record.sendFileComment = message;
        emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", message}}, hash,
                                        false);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", message}}, hash, false);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        if (sqlManager && !sqlManager->updateFileSendByHash(hash, record))
            qDebug() << "updateFileSendByHash error for upload" << hash;
        return;
    }

    QJsonDocument jsonDoc = QJsonDocument::fromJson(gcpRaw);
    qDebug() << jsonDoc;

    QString fileHash = jsonDoc.object().value("file_hash").toString();
    qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish, fileHash = " << fileHash;
    QString hashPrefix = hash.left(fileNameHashChars);

    const QString fileName = gcpFileName;

    SendHistoryRecord record;
    record.sendFileDate = QDateTime::currentDateTime();
    record.sendFileName = fileName;
    record.fileHash = hash;

    if (jsonDoc.object().value("duplicate_duplicate").toString() == "1") { // TODO - replace to "True"/"False"
        // Duplicate photo (often HTTP 409 from gcp/file.py): already on the server.
        qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish: image already saved, continue to send annotations:" << jsonDoc;
        qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish hashh = " << hash;
        sendAnnotationToSaveGoogle(hash, plan);
        emit sendImageToSaveAnswerReady(jsonDoc.toVariant().toMap(), hash, true/*success*/);
        // Duplicate: photo already on the server; finish the row green without a second annotation POST
        emit sendAnnotationToSaveAnswerReady(QVariantMap(), hash, true);

        record.sendFileStatus = sendStatus::succeeded;
        record.sendFileComment = "Duplicate image";
    }
    else if (jsonDoc.object().value("status").toString() == "Error")
    {
        const QString message = jsonDoc.object().value("message").toString();
        qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish: got error: " << message;
        emit sendImageToSaveAnswerReady(jsonDoc.toVariant().toMap(), hash, false/*success*/);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", message}}, hash, false);

        record.sendFileStatus = sendStatus::rescheduled;
        record.sendFileComment = message;
        noteUploadFailure(gcpNetworkError, gcpStatus, gcpNetworkErrorString,
                          UploadStopReason::Network, host, uploadPackId, {}, plan.destinationLabel);

        imageProcessedSignal(OnSendImageGoogleError, hash);
    }
    else if (gcpStatus >= httpSuccessMin && gcpStatus < httpSuccessMaxExclusive
             && fileHash == hashPrefix)
    {
        qDebug() << "Successful processing and sending of image and annotations" << fileHash;
        emit sendImageToSaveAnswerReady(jsonDoc.toVariant().toMap(), hash, true/*success*/ );
        sendAnnotationToSaveGoogle(hash, plan);

        record.sendFileStatus = sendStatus::succeeded;
        record.sendFileComment = "Image sent successfully";
    }
    else if (gcpStatus >= httpSuccessMin && gcpStatus < httpSuccessMaxExclusive
             && fileHash != hashPrefix)
    {
        qDebug() << "file_hash (gcp) != hashPrefix, file_hash = " << fileHash << ", hashPrefix = " << hashPrefix << ", hash = " << hash;
        emit sendImageToSaveAnswerReady(jsonDoc.toVariant().toMap(), hash, false/*success*/);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", QStringLiteral("Hash mismatch")}}, hash, false);

        record.sendFileStatus = sendStatus::rescheduled;
        record.sendFileComment = "Hash mismatch";

        imageProcessedSignal(OnSendImageGoogleHashMismatch, hash);
    }
    else
    {
        // Other non-success HTTP with a body: prefer the server's message when present.
        QString message = jsonDoc.object().value(QStringLiteral("message")).toString();
        if (message.isEmpty())
            message = UploadDestination::uploadFailureComment(gcpNetworkError, gcpNetworkErrorString,
                                                             gcpTransferTimedOut, gcpStatus);
        emit sendImageToSaveAnswerReady(QVariantMap{{"status", "Error"}, {"message", message}}, hash,
                                        false);
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", message}}, hash, false);
        noteUploadFailure(gcpNetworkError, gcpStatus, gcpNetworkErrorString,
                          UploadStopReason::Network, host, uploadPackId, {}, plan.destinationLabel);
        record.sendFileStatus = sendStatus::rescheduled;
        record.sendFileComment = message;
        imageProcessedSignal(OnSendImageGoogleError, hash);
    }

    if (!sqlManager->updateFileSendByHash(hash, record)) {
        qDebug() << "AiModelController::onSendImageToSaveGoogleCloudFinish updateFileSendByHash error for record: " << record.toString();
    }
}
void AiModelController::onSendAnnotationToSave(QNetworkReply *rep, const QString& hash)
{
    qDebug() << "AiModelController::onSendAnnotationToSave hash = " << hash;
    qDebug() << "AiModelController::onSendAnnotationToSave filename = " << dataController.getImagePathHash(hash);
    if (!rep) {
        qDebug() << "AiModelController::onSendAnnotationToSave rep ptr is null";
        return;
    }
    QString data = static_cast<QString>(rep->readAll()); // bytes
    rep->deleteLater();
    // Parse the data as a JSON document
    QJsonDocument jsonDoc = QJsonDocument::fromJson(data.toUtf8());
    qDebug() << "AiModelController::onSendAnnotationToSave: " << jsonDoc;

    if (jsonDoc.object().contains("error")) { // Check if the object contains the "error" key
        QJsonObject errorObject = jsonDoc.object().value("error").toObject(); // Get the value of the "error" key as a QJsonObject
        QVariantMap errorMap = errorObject.toVariantMap(); // Convert the QJsonObject to a QVariantMap
        // Do something with the errorMap
        emit sendAnnotationToSaveAnswerReady(errorObject.toVariantMap(), hash, false);
    } else {
        emit sendAnnotationToSaveAnswerReady(jsonDoc.object().toVariantMap(), hash, true);
    }
}

void AiModelController::onSendAnnotationToGoogleSave(QNetworkReply *rep, const QString &hash,
                                                     const PhotoSendPlan &plan)
{
    qDebug() << "AiModelController::onSendAnnotationToGoogleSave hash = " << hash;
    qDebug() << "AiModelController::onSendAnnotationToGoogleSave filename = " << dataController.getImagePathHash(hash);
    if (!rep) {
        qDebug() << "AiModelController::onSendAnnotationToGoogleSave rep ptr is null";
        imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
        return;
    }

    const QString uploadPackId = plan.uploadPackId;
    const QString destId = plan.destinationId;
    const QString host = plan.host;
    const bool useResized = plan.resized;
    const bool genericReply = destId == QLatin1String(UploadDestination::httpId)
                              || destId == QLatin1String(UploadDestination::roboflowDatasetId);
    if (genericReply) {
        const int status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto networkErrorCode = rep->error();
        const bool alreadyThere = destId == QLatin1String(UploadDestination::roboflowDatasetId)
                                  && UploadDestination::isRoboflowAlreadyAnnotated(status, rep->readAll());
        const bool ok = alreadyThere
                        || (networkErrorCode == QNetworkReply::NoError && status >= httpSuccessMin
                            && status < httpSuccessMaxExclusive);
        const QString networkError = UploadDestination::withoutQueries(rep->errorString());
        const bool transferTimedOut = UploadDestination::isUploadTransferTimeout(rep);
        rep->deleteLater();
        if (!ok)
            noteUploadFailure(networkErrorCode, status, networkError,
                              stopReasonFromReply(networkErrorCode, status), host, uploadPackId, {},
                              plan.destinationLabel);
        SendHistoryRecord record;
        record.fileHash = hash;
        record.sendAnnotationDate = QDateTime::currentDateTime();
        record.sendFileName =
            fileNameForUpload(dataController, destId, settings, hash, useResized);
        record.sendAnnotationStatus = ok ? sendStatus::succeeded : sendStatus::failed;
        record.sendAnnotationComment =
            alreadyThere ? tr("Already there: Roboflow kept its boxes")
            : ok ? QStringLiteral("Annotation sent successfully")
               : (isPackSendStopped(uploadPackId)
                      ? m_sendRunStopMessages.value(uploadPackId, networkError)
                      : UploadDestination::uploadFailureComment(networkErrorCode, networkError,
                                                                transferTimedOut, status));
        if (!sqlManager->updateAnnotationSendByHash(hash, record))
            qDebug() << "Failed to update annotation send status for upload" << hash;
        const QString message = record.sendAnnotationComment;
        emit sendAnnotationToSaveAnswerReady(
            ok ? QVariantMap{{"success", true}, {"alreadyThere", alreadyThere}}
               : QVariantMap{{"message", message}},
            hash, ok);
        imageProcessedSignal(ok ? OnSendAnnoGoogleFinishSuccess : OnSendAnnoGoogleRepNull, hash);
        return;
    }

    // GCP annotation: network-level / 401/403 classify first; otherwise parse the body.
    // HTTP 409 "Annotation with the same hash already exists" (gcp/annotation.py) is success.
    const int status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto networkErrorCode = rep->error();
    const QString networkError = UploadDestination::withoutQueries(rep->errorString());
    const bool transferTimedOut = UploadDestination::isUploadTransferTimeout(rep);
    const QByteArray raw = rep->readAll();
    rep->deleteLater();
    const bool authStatus = status == UploadDestination::httpUnauthorized
                            || status == UploadDestination::httpForbidden
                            || networkErrorCode == QNetworkReply::AuthenticationRequiredError
                            || networkErrorCode == QNetworkReply::ContentAccessDenied;
    const bool networkLevelFailure =
        networkErrorCode != QNetworkReply::NoError && status == 0 && raw.isEmpty();

    const QString fileName = fileNameForUpload(dataController,
                                               destId.isEmpty()
                                                   ? QString::fromLatin1(UploadDestination::gcpId)
                                                   : destId,
                                               settings, hash, useResized);

    SendHistoryRecord record;
    record.fileHash = hash;
    record.sendAnnotationDate = QDateTime::currentDateTime();
    record.sendFileName = fileName;

    if (authStatus || networkLevelFailure) {
        noteUploadFailure(networkErrorCode, status, networkError,
                          stopReasonFromReply(networkErrorCode, status), host, uploadPackId, {},
                          plan.destinationLabel);
        const QString comment = isPackSendStopped(uploadPackId)
                                    ? m_sendRunStopMessages.value(uploadPackId, networkError)
                                    : UploadDestination::uploadFailureComment(networkErrorCode,
                                                                              networkError,
                                                                              transferTimedOut,
                                                                              status);
        record.sendAnnotationStatus = sendStatus::failed;
        record.sendAnnotationComment = comment;
        emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", comment}}, hash, false);
        if (!sqlManager->updateAnnotationSendByHash(hash, record))
            qDebug() << "Failed to update annotation send status for hash" << hash;
        imageProcessedSignal(OnSendAnnoGoogleRepNull, hash);
        return;
    }

    QJsonDocument jsonDoc = QJsonDocument::fromJson(raw);
    qDebug() << "AiModelController::onSendAnnotationToGoogleSave: " << jsonDoc;
    const bool bodyHasError = jsonDoc.object().contains(QStringLiteral("error"));
    const QString bodyMessage = jsonDoc.object().value(QStringLiteral("message")).toString();
    const bool existingAnnotation =
        status == UploadDestination::httpConflict
        && bodyMessage.contains(QStringLiteral("already exists"), Qt::CaseInsensitive);
    const bool networkOk = networkErrorCode == QNetworkReply::NoError && status >= httpSuccessMin
                           && status < httpSuccessMaxExclusive;
    const bool ok = existingAnnotation || (networkOk && !bodyHasError);

    if (ok) {
        record.sendAnnotationStatus = sendStatus::succeeded;
        record.sendAnnotationComment = QStringLiteral("Annotation sent successfully");
        emit sendAnnotationToSaveAnswerReady(jsonDoc.object().toVariantMap(), hash, true);
    } else {
        QString comment;
        if (bodyHasError) {
            const QJsonValue errVal = jsonDoc.object().value(QStringLiteral("error"));
            comment = errVal.isObject() ? QString::fromUtf8(QJsonDocument(errVal.toObject()).toJson(QJsonDocument::Compact))
                                        : errVal.toString();
            if (comment.isEmpty())
                comment = QStringLiteral("Annotation error");
        } else if (!bodyMessage.isEmpty()) {
            comment = bodyMessage;
        } else if (isPackSendStopped(uploadPackId)) {
            comment = m_sendRunStopMessages.value(uploadPackId, networkError);
        } else {
            comment = UploadDestination::uploadFailureComment(networkErrorCode, networkError,
                                                              transferTimedOut, status);
        }
        record.sendAnnotationStatus = sendStatus::failed;
        record.sendAnnotationComment = comment;
        noteUploadFailure(networkErrorCode, status, networkError, UploadStopReason::Network, host,
                          uploadPackId, {}, plan.destinationLabel);
        if (bodyHasError && jsonDoc.object().value(QStringLiteral("error")).isObject())
            emit sendAnnotationToSaveAnswerReady(
                jsonDoc.object().value(QStringLiteral("error")).toObject().toVariantMap(), hash, false);
        else
            emit sendAnnotationToSaveAnswerReady(QVariantMap{{"message", comment}}, hash, false);
    }

    if (!sqlManager->updateAnnotationSendByHash(hash, record)) {
        qDebug() << "Failed to update annotation send status for hash" << hash;
    }

    imageProcessedSignal(ok ? OnSendAnnoGoogleFinishSuccess : OnSendAnnoGoogleRepNull, hash);
}




Q_INVOKABLE void AiModelController::saveCanvasContent(const QString &base64Content) {
    QByteArray byteData = QByteArray::fromBase64(base64Content.toLocal8Bit());
    QImage image;
    bool success = image.loadFromData(byteData, "JPG");

    if (!success) {
        qDebug() << "Failed to load image from base64 data";
        return;
    }

    QString savePath = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/output3.jpg";
    if (image.save(savePath)) {
        qDebug() << "Canvas content saved successfully to " << savePath;
    } else {
        qDebug() << "Failed to save canvas content";
    }
}


QVariantMap AiModelController::extractImageMetadata(const QString& filePathHash)
{
    const QString filePath = dataController.getImagePathHash(filePathHash);
    QString imagePath = QUrl(filePath).toLocalFile(); // convert the file URL to a local path

    const QSize upright = UploadDestination::imageSizeUpright(imagePath);
    if (!upright.isValid() || upright.isEmpty()) {
        qDebug() << "Error: Cannot read image.";
        return QVariantMap();
    }

    QImageReader imageReader(imagePath);

    // Read all available metadata from the image
    QVariantMap metadata;
    foreach (const QString &key, imageReader.textKeys()) {
        metadata[key] = imageReader.text(key);
    }
    metadata[QStringLiteral("width")] = upright.width();
    metadata[QStringLiteral("height")] = upright.height();

    return metadata;
}

void AiModelController::scheduleDeletion(const QString &hash, const QString &filePath) {
    QMutexLocker locker(&mutexDeleteTempCopy); // Locks the mutex and unlocks when out of scope
    deleteAfterProcessing.insert(hash, filePath);
}

QString AiModelController::packIdForHash(const QString &hash) const
{
    QString packId = dataController.photoPackIdByHash(hash);
    if (packId.isEmpty())
        packId = dataController.bundledPackId();
    return packId;
}

QString AiModelController::uploadPackIdForHash(const QString &hash) const
{
    const QString annotationPackId = packIdForHash(hash);
    if (!m_uploadManager)
        return annotationPackId;
    // No sheet override map (legacy send): use the annotation pack's own destination.
    if (m_destinationOwnerByPackId.isEmpty())
        return annotationPackId;
    // Sheet chose an owner (possibly empty = skip). Do not fall back to the annotation pack.
    // Value is a legacy owner string or a map with ownerPackId (+ frozen size/quality).
    return m_uploadManager->resolveUploadPackId(
        annotationPackId,
        UploadDestination::ownerPackIdFromDestinationChoice(
            m_destinationOwnerByPackId.value(annotationPackId)));
}

QString AiModelController::packDisplayName(const QString &packId) const
{
    if (m_packManager) {
        const QString name = m_packManager->packInfo(packId).value(QStringLiteral("name")).toString();
        if (!name.isEmpty())
            return name;
    }
    return packId;
}

bool AiModelController::isPackSendStopped(const QString &packId) const
{
    return m_stoppedPackIds.contains(packId);
}

bool AiModelController::isUploadStoppedForHash(const QString &hash) const
{
    if (const PhotoSendPlan *plan = sendPlanForHash(hash))
        return isPackSendStopped(plan->uploadPackId);
    return isPackSendStopped(uploadPackIdForHash(hash));
}

void AiModelController::emitStoppedUploadAnswers(const QString &hash, const QString &uploadPackId)
{
    const QString message =
        m_sendRunStopMessages.value(uploadPackId,
                                    m_sendRunStopMessage.isEmpty()
                                        ? tr("Upload stopped")
                                        : m_sendRunStopMessage);
    emit sendImageToSaveAnswerReady(
        QVariantMap{{QStringLiteral("status"), QStringLiteral("Error")},
                    {QStringLiteral("message"), message}},
        hash, false);
    emit sendAnnotationToSaveAnswerReady(QVariantMap{{QStringLiteral("message"), message}}, hash,
                                         false);
}

bool AiModelController::uploadRestrictsToBundledPackForHash(const QString &hash) const
{
    if (const PhotoSendPlan *plan = sendPlanForHash(hash))
        return UploadDestination::restrictsUploadToBundledPack(plan->destinationId);
    if (!m_uploadManager)
        return true;
    const QString destId = m_uploadManager->destinationIdForPack(uploadPackIdForHash(hash));
    return UploadDestination::restrictsUploadToBundledPack(destId);
}

const AiModelController::PhotoSendPlan *AiModelController::sendPlanForHash(const QString &hash) const
{
    const auto it = m_sendPlans.constFind(hash);
    if (it == m_sendPlans.cend())
        return nullptr;
    return &it.value();
}

AiModelController::PhotoSendPlan AiModelController::buildSendPlan(const QString &hash, bool resized)
{
    PhotoSendPlan plan;
    plan.annotationPackId = packIdForHash(hash);
    plan.uploadPackId = uploadPackIdForHash(hash);
    plan.encoding.imageWidth = settings.imageWidth;
    plan.encoding.imageHeight = settings.imageHeight;
    plan.encoding.imageQuality = settings.imageQuality;
    if (m_uploadManager) {
        plan.settings = m_uploadManager->packSettingsSnapshot(plan.uploadPackId);
        // Sheet choice may freeze photoSize / imageQuality from the combo at Send time.
        const QVariant choice = m_destinationOwnerByPackId.value(plan.annotationPackId);
        if (choice.typeId() == QMetaType::QVariantMap) {
            const QVariantMap map = choice.toMap();
            const QString frozenSize = map.value(QStringLiteral("photoSize")).toString();
            if (UploadDestination::isKnownPhotoSize(frozenSize))
                plan.settings.photoSize = frozenSize;
            if (map.contains(QStringLiteral("imageQuality"))) {
                plan.settings.imageQuality =
                    std::clamp(map.value(QStringLiteral("imageQuality")).toInt(),
                               PhotoDefaults::minJpegQuality, PhotoDefaults::maxJpegQuality);
            }
        }
        plan.destinationId = plan.settings.destinationId;
        plan.destination = m_uploadManager->sharedDestinationFromSettings(plan.settings);
        plan.host = plan.destination ? plan.destination->host() : QString();
        plan.destinationLabel = m_uploadManager->destinationLabelForSettings(plan.settings);
        plan.encoding.imageQuality = static_cast<float>(plan.settings.imageQuality);
        if (UploadDestination::photoSizeSide(plan.settings.photoSize) > 0) {
            UploadDestination::applyPhotoSizeToSettings(&plan.encoding.imageWidth,
                                                        &plan.encoding.imageHeight,
                                                        plan.settings.photoSize);
        } else {
            // Original size: do not keep legacy Settings imageWidth/Height on the encoding.
            plan.encoding.imageWidth = 0;
            plan.encoding.imageHeight = 0;
        }
    } else {
        plan.destinationId = QString::fromLatin1(UploadDestination::gcpId);
        plan.destination =
            std::shared_ptr<UploadDestination::Interface>(UploadDestination::create(plan.destinationId));
    }
    // Banner pack naming for NotSetUp is decided at noteUploadFailure from CannotSendReason,
    // not from destinationId here.
    if (plan.destinationLabel.isEmpty())
        plan.destinationLabel = packDisplayName(plan.uploadPackId);
    plan.resized = resized
                   || UploadDestination::photoSizeSide(plan.settings.photoSize) > 0;
    m_sendPlans.insert(hash, plan);
    // Pin encoding on DataController from the plan (populateXmlDoc / getNormalizedFileName).
    dataController.setUploadEncodingForHash(hash, plan.encoding);
    return plan;
}

bool AiModelController::beginSendRun(const QVariantMap &destinationOwnerByPackId)
{
    if (m_sendRunActive) {
        qWarning() << "Send run already active; refusing a second start";
        return false;
    }
    m_sendRunActive = true;
    m_sendPlans.clear();
    m_stoppedPackIds.clear();
    m_failuresInARow.clear();
    m_sentInRun.clear();
    m_stopRequested = false;
    m_serverStopped = false;
    m_retryAfterSeconds = 0;
    m_sendRunStopMessages.clear();
    m_sendRunStopMessage.clear();
    m_destinationOwnerByPackId = destinationOwnerByPackId;
    emit sendRunActiveChanged();
    return true;
}

void AiModelController::endSendRun()
{
    if (!m_sendRunActive)
        return;
    m_sendRunActive = false;
    m_sendPlans.clear();
    dataController.clearAllUploadEncodings();
    m_destinationOwnerByPackId.clear();
    m_sheetBreakdownCache.reset();
    emit sendRunActiveChanged();
}

AiModelController::UploadStopReason
AiModelController::stopReasonFromReply(QNetworkReply::NetworkError error, int httpStatus)
{
    if (httpStatus == UploadDestination::httpUnauthorized
        || httpStatus == UploadDestination::httpForbidden
        || error == QNetworkReply::AuthenticationRequiredError
        || error == QNetworkReply::ContentAccessDenied) {
        return UploadStopReason::Auth;
    }
    return UploadStopReason::Network;
}

AiModelController::UploadStopReason
AiModelController::stopReasonFromCannotSend(UploadDestination::CannotSendReason reason)
{
    if (reason == UploadDestination::CannotSendReason::NoConsent)
        return UploadStopReason::MissingConsent;
    if (reason == UploadDestination::CannotSendReason::NeedsRegistration)
        return UploadStopReason::NeedsRegistration;
    return UploadStopReason::Configuration;
}

void AiModelController::noteUploadSuccess(const QString &hash)
{
    const PhotoSendPlan *plan = sendPlanForHash(hash);
    m_failuresInARow.remove(plan ? plan->uploadPackId : uploadPackIdForHash(hash));
    m_sentInRun.insert(hash);
}

void AiModelController::stopSendRun()
{
    if (m_sendRunActive)
        m_stopRequested = true;
}

void AiModelController::pauseForTheServer()
{
    constexpr int stepMs = 200;
    QElapsedTimer waited;
    waited.start();
    while (!m_stopRequested && waited.elapsed() < m_retryAfterSeconds * 1000) {
        QEventLoop loop;
        QTimer::singleShot(stepMs, &loop, &QEventLoop::quit);
        loop.exec();
    }
    m_retryAfterSeconds = 0;
}

void AiModelController::reportEarlyEnd(const QList<QPair<QString, QString>> &images)
{
    int sent = 0;
    for (const auto &image : images)
        sent += m_sentInRun.contains(image.second);
    QString why = m_stopRequested ? tr("Sending stopped") : m_sendRunStopMessage;
    if (why.endsWith(QLatin1Char('.')))
        why.chop(1);
    m_sendRunStopMessage =
        tr("%1. Sent: %2, waiting: %3").arg(why).arg(sent).arg(images.size() - sent);
    emit sendRunFatalStopped(m_sendRunStopMessage);
}

void AiModelController::failBeforeSending(const QString &filePath, const QString &hash,
                                          const QString &reason)
{
    qDebug() << "No message sent for:" << filePath << reason;
    if (sqlManager) {
        SendHistoryRecord record;
        record.fileHash = hash;
        record.sendFileDate = QDateTime::currentDateTime();
        record.sendFileName = QFileInfo(filePath).fileName();
        record.sendFileStatus = sendStatus::failed;
        record.sendFileComment = reason;
        if (!sqlManager->updateFileSendByHash(hash, record))
            qDebug() << "Failed to record why a photo was not sent" << hash;
    }
    emit sendImageToSaveAnswerReady(
        QVariantMap{{QStringLiteral("status"), QStringLiteral("Error")},
                    {QStringLiteral("message"), reason}},
        hash, false);
    imageProcessedSignal(OnSendImageGoogleError, hash);
}

bool AiModelController::noteUploadFailure(QNetworkReply::NetworkError error, int httpStatus,
                                          const QString &errorString, UploadStopReason kind,
                                          const QString &host, const QString &uploadPackId,
                                          const QString &configurationReason,
                                          const QString &destinationLabel)
{
    const bool alwaysFatal = kind == UploadStopReason::MissingConsent
                             || kind == UploadStopReason::NeedsRegistration
                             || kind == UploadStopReason::Configuration;
    QString reason = configurationReason;
    if (!alwaysFatal
        && !UploadDestination::isFatalUploadFailure(error, httpStatus, errorString, false)) {
        if (m_stoppedPackIds.contains(uploadPackId))
            return true;
        const bool aboutServer = httpStatus == httpTooManyRequests || httpStatus >= httpServerErrors
                                 || (httpStatus == 0 && error != QNetworkReply::NoError);
        if (!aboutServer) {
            m_failuresInARow.remove(uploadPackId);
            return false;
        }
        if (++m_failuresInARow[uploadPackId] < failuresBeforeStop)
            return false;
        kind = UploadStopReason::Configuration;
        reason = tr("The server does not answer");
        m_serverStopped = true;
    }
    if (m_stoppedPackIds.contains(uploadPackId))
        return true;
    m_stoppedPackIds.insert(uploadPackId);

    // Banner name comes from the caller (pack display name when CannotSendReason is NotSetUp).
    QString name = destinationLabel;
    if (name.isEmpty())
        name = packDisplayName(uploadPackId);

    UploadDestination::FatalStopKind fatalKind = UploadDestination::FatalStopKind::Network;
    switch (kind) {
    case UploadStopReason::MissingConsent:
        fatalKind = UploadDestination::FatalStopKind::MissingConsent;
        break;
    case UploadStopReason::NeedsRegistration:
        fatalKind = UploadDestination::FatalStopKind::NeedsRegistration;
        break;
    case UploadStopReason::Configuration:
        fatalKind = UploadDestination::FatalStopKind::Configuration;
        break;
    case UploadStopReason::Auth:
        fatalKind = UploadDestination::FatalStopKind::Auth;
        break;
    case UploadStopReason::Network:
        fatalKind = UploadDestination::FatalStopKind::Network;
        break;
    }
    QString registrationReason = reason;
    if (kind == UploadStopReason::NeedsRegistration && registrationReason.isEmpty()) {
        registrationReason = tr("Register with email and invite before sending.");
    }
    const QString line =
        UploadDestination::fatalUploadMessage(fatalKind, host, name, registrationReason, errorString);
    m_sendRunStopMessages.insert(uploadPackId, line);
    m_sendRunStopMessage = QStringList(m_sendRunStopMessages.values()).join(QLatin1Char('\n'));
    // Do not zero callbackCounter: in-flight replies still emit imageProcessedSignal and
    // decrement it; waitForAllCallbacks exits only at 0. Stopped destinations skip further photos.
    qDebug() << "Upload run stopped (fatal):" << m_sendRunStopMessage;
    emit sendRunFatalStopped(m_sendRunStopMessage);
    return true;
}

QStringList AiModelController::withoutOtherPackPhotos(const QStringList &hashes, int *skipped) const
{
    QStringList kept;
    int skippedCount = 0;
    for (const QString &hash : hashes) {
        if (uploadRestrictsToBundledPackForHash(hash) && dataController.annotatedWithOtherPack(hash)) {
            qDebug() << "Not sent, annotated with another model pack:"
                     << dataController.getImagePathHash(hash);
            ++skippedCount;
        } else {
            kept.append(hash);
        }
    }
    if (skipped)
        *skipped = skippedCount;
    return kept;
}

void AiModelController::sendOnlyAnnotations(const bool resized)
{
    qDebug() << "Send only annotations button clicked";
    if (!m_sendingAllowed) {
        qWarning("send refused: this build cannot send");
        return;
    }
    if (!beginSendRun({}))
        return;

    // Per-photo sendAnnotationToSaveGoogle gates on that photo's plan (same as full send).
    const QStringList openedFilesHashes = withoutOtherPackPhotos(dataController.getOpenedImagesNameHashes());
    QString messageToUser = tr("Start sending annotations...");
    //emit startOfImagesSendingProcessing(messageToUser, "");
    int i = 0;
    dataController.clearresizedFilesForSend();
    callbackCounter = 0;
    for (auto& hash : openedFilesHashes) {
        // TODO maybe make some async upload manager, thich will track progres and fire signals to QML.
        // ot just send data further to async calls, better create a struct for that which will cosist spome payload about current file {hash}
        //messageToUser = QString("Processing %1 of %2: %3").arg(++i).arg(openedFilesHashes.size()).arg(dataController.getImagePathHash(hash));

        const QString filePath = dataController.getImagePathHash(hash);
        auto newName = filePath; // NO need to save a copy here dataController.save!CopyOfImage(filePath, resized);
        /*if(!newName){
            qDebug() << "No message sent: " << filePath;
            return;
        }*/
        dataController.clearresizedFilesForSend();
        dataController.setFileForSend(hash, newName/*.value()*/);

        //sendImageToSaveWithAnnotations(base64Encoding, hash); // TODO - make google or roboflow configurable
        ++callbackCounter;
        sendAnnotationToSaveGoogle(hash, buildSendPlan(hash, resized));
    }
    if (callbackCounter > 0)
        waitForAllCallbacks();
    endSendRun();
    //messageToUser = QString("processed %1 images").arg(i);
}

void AiModelController::sendImages(SendingType type)
{
    qDebug() << "Sending full images";
    if (!m_sendingAllowed) {
        qWarning("send refused: this build cannot send");
        return;
    }
    if (!beginSendRun({}))
        return;
    int otherPacks = 0;
    const QStringList openedFilesHashes = withoutOtherPackPhotos(dataController.getOpenedImagesNameHashes(), &otherPacks);
    QString messageToUser = tr("Start sending messages...");
    ///emit startOfImagesSendingProcessing(messageToUser, "");
    int i = 0;
    callbackCounter = 0;
    for (auto& hash : openedFilesHashes) { // TODO add to this container also the name of a file and use it in processAndSendImage
        // TODO maybe make some async upload manager, thich will track progres and fire signals to QML.
        // ot just send data further to async calls, better create a struct for that which will cosist spome payload about current file {hash}
        messageToUser = QString(tr("Processing %1 of %2: %3")).arg(++i).arg(openedFilesHashes.size()).arg(dataController.getImagePathHash(hash));
        //emit progressInImagesSendingProcessing(messageToUser);

        const QString filePath = dataController.getImagePathHash(hash);
        qDebug() << "AiModelController::sendImages, hash = " << hash << ", filePath = " << filePath  << ", type = " << static_cast<int>(type);
        ++callbackCounter;
        processAndSendImage(filePath, hash, type);
    }
    if (callbackCounter > 0)
        waitForAllCallbacks();
    endSendRun();
    messageToUser = QString(tr("processed %1 images")).arg(i); // TODO check if this message is needed
    if (otherPacks > 0)
        messageToUser += tr("; %1 photos annotated with other models are not sent").arg(otherPacks);
    emit endOfImagesSendingProcessing(messageToUser, "");
}

void AiModelController::processAndSendImage(const QString& filePath, const QString& hash, SendingType type) {

    qDebug() << "AiModelController::processAndSendImage, filePath = " << filePath;
    qDebug() << "AiModelController::processAndSendImage, hash = " << hash;
    // Prefer the chosen destination's photo-size setting; SendingType::RESIZED_IMAGE still forces resize.
    const bool forceResize = (type == SendingType::RESIZED_IMAGE);
    const PhotoSendPlan plan = buildSendPlan(hash, forceResize);
    if (isPackSendStopped(plan.uploadPackId)) {
        emitStoppedUploadAnswers(hash, plan.uploadPackId);
        imageProcessedSignal(OnSendImageGoogleError, hash);
        return;
    }
    const bool resized = plan.resized;
    QString newName;
    // save copy only resized files, delete after sending
    if (resized) {
        auto optNewName = dataController.saveCopyOfImage(filePath, resized, hash);
        if (!optNewName) {
            failBeforeSending(filePath, hash, tr("Could not prepare the resized photo"));
            return;
        }
        newName = optNewName.value();
        // A photo already in the resized folder comes back as its own path: it is the user's
        // photo, not a temporary copy, so it is never deleted after sending
        if (newName != filePath)
            scheduleDeletion(hash, newName);
    } else {
        newName = filePath;
    }

    dataController.setFileForSend(hash, newName/*.value()*/);

    // Raw file bytes (EXIF/GPS) are never sent: only a fresh resized copy from saveCopyOfImage is
    // read as is; every other photo goes through jpegBytesWithoutMetadata.
    QByteArray imageBytes;
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(newName);
    if (resized && newName != filePath) {
        imageBytes = dataController.getImageDataByPath(newName);
    } else {
        const QSize box = resized ? QSize(plan.encoding.imageWidth, plan.encoding.imageHeight)
                                  : QSize();
        imageBytes = UploadDestination::jpegBytesWithoutMetadata(
            localPath, int(plan.encoding.imageQuality), box);
    }
    const QByteArray base64Encoding = imageBytes.toBase64();

    // Replace these with the actual methods for sending the images
    sendImageToGoogleCloud(base64Encoding, hash, plan);
    // Optionally, send image metadata or perform additional processing
    // sendImageToEmail(base64Encoding); // Assuming this method exists and is relevant
}

void AiModelController::onSendAnnotationToSaveAnswerReady(const QVariantMap& response, const QString& hash, bool success) {
    Q_UNUSED(response);
    Q_UNUSED(success);

    QString pathToDelete;
    {
        QMutexLocker locker(&mutexDeleteTempCopy);
        pathToDelete = deleteAfterProcessing.take(hash); // Safely remove the entry
    }

    if (!pathToDelete.isEmpty()) {
        // Perform deletion in a separate thread
        auto v = QtConcurrent::run([pathToDelete]() {
            QFile file(QQmlFile::urlToLocalFileOrQrc(pathToDelete));
            if (file.exists()) {
                bool deleted = QFile::remove(QQmlFile::urlToLocalFileOrQrc(pathToDelete));
                if (deleted) {
                    qDebug() << "Successfully deleted file after processing:" << pathToDelete;
                } else {
                    qDebug() << "Failed to delete file after processing:" << pathToDelete;
                }
            } else {
                qDebug() << "File does not exist, cannot delete:" << pathToDelete;
            }
        });
    }
}

// Created to let GUI(SendingPopup?) elements appear
Q_INVOKABLE void AiModelController::sendUpdatedFullImagesDeferWrapper(bool resized) {
    qDebug() << "AiModelController::sendUpdatedFullImagesDeferWrapper";
    constexpr int delayForThePopupMs = 500;
    QTimer::singleShot(delayForThePopupMs, [this, resized]() {
        this->sendUpdatedFullImages(resized);
    });
}

// The photos of the strip: all of the open project's, read yet or not
QList<QPair<QString, QString>> AiModelController::openPhotos() const
{
    QList<QPair<QString, QString>> images;
    if (sqlManager && dataController.currentProject() > 0) {
        for (const auto &image : sqlManager->projectImages()) {
            // A photo whose file is gone is not in the strip
            if (QFile::exists(QQmlFile::urlToLocalFileOrQrc(image.first)))
                images.append(image);
        }
        return images;
    }
    for (const QString &hash : dataController.getOpenedImagesNameHashes())
        images.append({dataController.getImagePathHash(hash), hash});
    return images;
}

void AiModelController::setSelectedPhotos(const QStringList &paths)
{
    m_selectedPhotos.clear();
    for (const QString &path : paths) {
        // A photo whose file is gone cannot be sent
        if (QFile::exists(QQmlFile::urlToLocalFileOrQrc(path)))
            m_selectedPhotos.append({path, dataController.hashOfPhoto(path)});
    }
}

QVariantList AiModelController::sendSheetPhotos(const QString &mode) const
{
    QVariantList photos;
    if (mode == QLatin1String("project")) {
        for (const auto &image : openPhotos()) {
            photos.append(QVariantMap{{QStringLiteral("fileName"), image.first},
                                      {QStringLiteral("fileHash"), image.second},
                                      {QStringLiteral("packId"), packIdForHash(image.second)}});
        }
        return photos;
    }
    const bool chosen = mode == QLatin1String("selected") || mode == QLatin1String("filtered");
    if (chosen || mode == QLatin1String("allAnnotated")) {
        const auto images = chosen ? m_selectedPhotos : readableAnnotatedImages();
        for (const auto &image : images) {
            photos.append(QVariantMap{{QStringLiteral("fileName"), image.first},
                                      {QStringLiteral("fileHash"), image.second},
                                      {QStringLiteral("packId"), packIdForHash(image.second)}});
        }
        return photos;
    }
    // Default: new and changed (status-based DB queue). Do not filter to the bundled pack —
    // the sheet routes per pack and shows "not set up" instead of dropping silently.
    // The whole queue: one press sends it all, in the batches of sendPhotoList, and tries a
    // photo that a server refuses once
    const auto unsent = sqlManager->selectUnsentFullImages(dataController.bundledPackId(),
                                                           wholeQueue, false,
                                                           mode == QLatin1String("newChangedBoxed"));
    for (const auto &image : unsent) {
        photos.append(QVariantMap{{QStringLiteral("fileName"), image.first},
                                  {QStringLiteral("fileHash"), image.second},
                                  {QStringLiteral("packId"), packIdForHash(image.second)}});
    }
    return photos;
}

int AiModelController::annotatedPhotoCount() const
{
    return readableAnnotatedImages().size();
}

// A photo whose file is gone cannot be sent again; trying would only mark it failed
QList<QPair<QString, QString>> AiModelController::readableAnnotatedImages() const
{
    QList<QPair<QString, QString>> images;
    if (!sqlManager)
        return images;
    for (const auto &image : sqlManager->selectAnnotatedImages()) {
        if (QFile::exists(QQmlFile::urlToLocalFileOrQrc(image.first)))
            images.append(image);
    }
    return images;
}

int AiModelController::sendSheetPhotoCount(const QString &mode) const
{
    if (mode == QLatin1String("allAnnotated"))
        return annotatedPhotoCount();
    if (mode == QLatin1String("project"))
        return openPhotos().size();
    // newChanged: same row set as sendSheetPhotos (selectUnsentFullImages), not a separate count.
    return sendSheetPhotos(mode).size();
}

UploadDestination::SendBreakdownCounts AiModelController::sheetBreakdownCounts() const
{
    if (m_sheetBreakdownCache)
        return *m_sheetBreakdownCache;
    UploadDestination::SendBreakdownCounts counts;
    if (sqlManager) {
        counts = sqlManager->selectUnsentSendBreakdown(dataController.bundledPackId(),
                                                       wholeQueue, false,
                                                       m_breakdownWithBoxesOnly);
    }
    m_sheetBreakdownCache = counts;
    return counts;
}

QVariantList AiModelController::sendSheetPackRows(const QString &mode) const
{
    // Fresh sheet refresh: clear the shared count/breakdown cache.
    m_sheetBreakdownCache.reset();
    m_breakdownWithBoxesOnly = mode == QLatin1String("newChangedBoxed");
    if (!m_uploadManager)
        return {};
    const QVariantList photos = sendSheetPhotos(mode);
    QVariantMap packNames;
    for (const QVariant &item : photos) {
        const QString id = item.toMap().value(QStringLiteral("packId")).toString();
        if (id.isEmpty() || packNames.contains(id))
            continue;
        packNames.insert(id, packDisplayName(id));
    }
    const QString activeId = m_packManager ? m_packManager->activeId() : QString();
    const QStringList installed = m_packManager ? m_packManager->packIds() : QStringList();
    for (const QString &id : installed) {
        if (id.isEmpty() || packNames.contains(id))
            continue;
        packNames.insert(id, packDisplayName(id));
    }
    return m_uploadManager->packSendRowsFromPhotos(photos, packNames, activeId, installed,
                                                   dataController.bundledPackId());
}

QVariantMap AiModelController::sendSheetBreakdown() const
{
    const auto counts = sheetBreakdownCounts();
    return QVariantMap{
        {QStringLiteral("neverSent"), counts.neverSent},
        {QStringLiteral("failedEarlier"), counts.failedEarlier},
        {QStringLiteral("boxesNotSent"), counts.boxesNotSent},
        {QStringLiteral("boxesChanged"), counts.boxesChanged},
        {QStringLiteral("text"), UploadDestination::formatSendBreakdown(counts)},
    };
}

int AiModelController::sendSheetUnboxedCount() const
{
    if (!sqlManager)
        return 0;
    const QString bundled = dataController.bundledPackId();
    return sqlManager->selectUnsentFullImages(bundled, wholeQueue, false).size()
           - sqlManager->selectUnsentFullImages(bundled, wholeQueue, false, true).size();
}

QVariantMap AiModelController::sendSheetHeldBack(const QString &mode) const
{
    int held = 0;
    QStringList classes;
    const QVariantList photos = sendSheetPhotos(mode);
    for (const QVariant &photo : photos) {
        const QStringList unknown =
            dataController.classesUnknownToServer(photo.toMap().value(QStringLiteral("fileHash")).toString());
        if (unknown.isEmpty())
            continue;
        ++held;
        for (const QString &name : unknown) {
            if (!classes.contains(name))
                classes.append(name);
        }
    }
    return {{QStringLiteral("photos"), held}, {QStringLiteral("classes"), classes}};
}

void AiModelController::recordAnnotationSendStatus(const QString &hash, int status,
                                                   const QString &comment)
{
    if (!sqlManager)
        return;
    SendHistoryRecord record;
    record.fileHash = hash;
    record.sendAnnotationDate = QDateTime::currentDateTime();
    record.sendAnnotationStatus = status;
    record.sendAnnotationComment = comment;
    if (!sqlManager->updateAnnotationSendByHash(hash, record))
        qDebug() << "Failed to record annotation send status for" << hash;
}

void AiModelController::startSendFromSheet(const QString &mode, const QStringList &checkedPackIds,
                                           const QVariantMap &destinationOwnerByPackId)
{
    qDebug() << "AiModelController::startSendFromSheet" << mode << checkedPackIds
             << destinationOwnerByPackId;
    if (!m_sendingAllowed) {
        qWarning("send refused: this build cannot send");
        return;
    }
    if (!beginSendRun(destinationOwnerByPackId))
        return;
    if (!m_uploadManager) {
        endSendRun();
        return;
    }

    const QVariantList selected = m_uploadManager->filterPhotosForCheckedPacks(
        sendSheetPhotos(mode), checkedPackIds, destinationOwnerByPackId);
    QList<QPair<QString, QString>> images;
    for (const QVariant &item : selected) {
        const QVariantMap map = item.toMap();
        // Bundled-only destinations (GCP) for a non-bundled pack are refused in
        // sendImageToGoogleCloud as failed rows — do not drop them here.
        images.append(qMakePair(map.value(QStringLiteral("fileName")).toString(),
                                map.value(QStringLiteral("fileHash")).toString()));
    }

    // Resize and JPEG quality come from the chosen destination's pack settings.
    sendPhotoList(images);
    endSendRun();
}

int AiModelController::batchSizeFor(const QString &hash) const
{
    const bool huggingFace = m_uploadManager
        && m_uploadManager->destinationIdForPack(uploadPackIdForHash(hash))
               == QLatin1String(UploadDestination::huggingFaceDatasetId);
    return huggingFace ? huggingFaceBatchSize : sendBatchSize;
}

void AiModelController::sendPhotoList(const QList<QPair<QString, QString>> &images)
{
    // User-opened photos must survive the run (consent failure or success); only clear batch loads.
    const QStringList keepOpened = dataController.getOpenedImagesNameHashes();

    auto batchProcess = [&](const QList<QPair<QString, QString>> &batchImages) {
        callbackCounter = 0;
        qDebug() << "Start batchProcess for the next batch";

        QSet<QString> startedHashes;
        for (const auto &image : batchImages) {
            if (isUploadStoppedForHash(image.second))
                continue;
            const QString imagePath = image.first;
            const QString fileHash = image.second;
            auto ok = dataController.processImageByPathHash(imagePath, fileHash);
            if (Q_UNLIKELY(!ok))
                qDebug() << " adding the file in a batch failed:" << imagePath << "|" << fileHash;
            emit sendImageToSave(imagePath, fileHash);
            startedHashes.insert(fileHash);
        }

        for (const auto &image : batchImages) {
            if (isUploadStoppedForHash(image.second)) {
                // Only resolve rows that got a 'start' emit above (not packs stopped before
                // this batch, which never entered the first loop).
                if (startedHashes.contains(image.second))
                    emitStoppedUploadAnswers(image.second, uploadPackIdForHash(image.second));
                continue;
            }
            ++callbackCounter;
            processAndSendImage(image.first, image.second, SendingType::FULL_IMAGE);
        }

        if (callbackCounter > 0)
            waitForAllCallbacks();
        dataController.clearOpenedExcept(keepOpened);
    };

    for (int i = 0; i < images.size();) {
        const int batchSize = batchSizeFor(images.at(i).second);
        const int nextBatchEnd = qMin(i + batchSize, images.size());
        batchProcess(images.mid(i, nextBatchEnd - i));
        i = nextBatchEnd;
        if (i >= images.size() || m_stopRequested)
            break;
        if (m_retryAfterSeconds > longestPauseSeconds) {
            m_serverStopped = true;
            m_sendRunStopMessage = tr("The server asks to wait, send again later");
            break;
        }
        if (m_retryAfterSeconds > 0)
            pauseForTheServer();
    }
    // Ended by the person, by a silent server or by a destination that takes nothing more
    if (m_stopRequested || !m_sendRunStopMessage.isEmpty())
        reportEarlyEnd(images);
}

Q_INVOKABLE void AiModelController::sendUpdatedFullImages(const bool resized) {
    qDebug() << "AiModelController::sendUpdatedFullImages";
    Q_UNUSED(resized);
    if (!m_sendingAllowed) {
        qWarning("send refused: this build cannot send");
        return;
    }
    // Legacy entry: empty override map (same as sendImages).
    if (!beginSendRun({}))
        return;

    // Legacy entry: status-based queue; GCP destinations still drop other-pack photos per hash.
    auto unsentImages = sqlManager->selectUnsentFullImages(dataController.bundledPackId(),
                                                           maxPhotosPerSync, false);
    unsentImages.removeIf([this](const QPair<QString, QString> &image) {
        return uploadRestrictsToBundledPackForHash(image.second)
               && dataController.annotatedWithOtherPack(image.second);
    });
    sendPhotoList(unsentImages);
    endSendRun();
}

void AiModelController::setNewManager()
{
    manager = new QNetworkAccessManager(this);
}

void AiModelController::waitForAllCallbacks() { // TODO change to QFuture waitForFinished()
    QEventLoop loop;
    QTimer timer;
    constexpr int pollMs = 500;
    timer.setInterval(pollMs);
    timer.start();

    QMetaObject::Connection imageProcessedConnection = connect(this, &AiModelController::imageProcessedSignal, this, [&loop, this]() {
        if (callbackCounter <= 0) {
            if (Q_UNLIKELY(callbackCounter < 0))
                qDebug() << "The callbackCounter < 0, check logic, usage of callbackCounter and setCallbackCounterToZero, make it atomic/locable";
            qDebug() << "All callbacks completed, proceeding to next batch.";
            loop.quit();
        } else {
            qDebug() << "Waiting for callbacks to complete... Remaining:" << callbackCounter;
        }
    });
    QMetaObject::Connection timerConnection = connect(&timer, &QTimer::timeout, this, [&loop, this]() {
        if (callbackCounter <= 0) {
            qDebug() << "Timer: All callbacks completed, proceeding to next batch.";
            loop.quit();
        } else {
            qDebug() << "Timer: Waiting for callbacks... Remaining:" << callbackCounter;
        }
    });
    loop.exec();

    // Disconnect to prevent accumulation of connections
    disconnect(imageProcessedConnection);
    disconnect(timerConnection);
}



/// multithreaded version, ther eis an iseu vith creating QNetworkReply with parent from anothe thread (QNetworkAccessManager)
/// If create QNetworkReply in main thread and pass to background - something work, but not tested fully
/// needed some refactoring, probably encapsulate sending methods, move them to goggleAPi class and pass all needed data for sending
/*Q_INVOKABLE void AiModelController::sendUpdatedFullImages(const bool resized) {
    qDebug() << "AiModelController::sendUpdatedFullImages";

    const int limit = maxPhotosPerSync;
    const int batchSize = sendBatchSize;

    // Fetch updated but unsent images from the database
    auto unsentImages = sqlManager->selectUnsentFullImages(dataController.bundledPackId(), limit);
    unsentImages.removeIf([this](const QPair<QString, QString> &image) {
        return dataController.annotatedWithOtherPack(image.second);
    });

    // Splitting unsentImages into batches and processing each batch in a separate thread
    auto batchProcess = [=](const QList<QPair<QString, QString>>& batchImages) {
        int callbackCounter = 0;

        QPointer<SqlDataManager> sqlManager = new SqlDataManager();
        if (!sqlManager->initialize()) {
            qDebug() << "Failed to initialize the database";
        }

        qDebug() << "Start batchProcess for the next batch";

        for (const auto &image : batchImages) {
            // Increment callbackCounter for each image
            callbackCounter++;

            // When the image will be processed (saved on cloud and sent annotations if they exist) there will be a signal imageProcessedSignal
            connect(this, &AiModelController::imageProcessedSignal, this, [&]() {
                callbackCounter--;
            });

            QString imagePath = image.first;
            QString fileHash = image.second;

            qDebug() << imagePath << "|" << fileHash;

            // Add your processing and sending logic here
            // This includes adding image to DataController, sending to GCP,
            // receiving a response, sending annotation, waiting for a response,
            // and then updating SendHistoryRecord accordingly.

            // Simulate processing
            bool sendSuccess = true; // Simulate send operation success
            SendHistoryRecord record;
            record.fileHash = fileHash;
            record.sendFileDate = QDateTime::currentDateTime();
            record.sendFileStatus = sendSuccess ? sendStatus::succeeded : sendStatus::rescheduled;
            record.sendFileComment = sendSuccess ? "Image sent successfully" : "Failed to send image";

            qDebug() << record.toString();

            // Add data from the batch to the data controller
            auto ok = dataController.processImageByPathHash(imagePath, fileHash);
            if (Q_UNLIKELY(!ok)) {
                qDebug() << " adding the file in a batch to the sendUpdatedFullImages failed:" << imagePath << "|" << fileHash;
            } else {
                qDebug() << " AiModelController::sendUpdatedFullImages OK:" << imagePath << "|" << fileHash;
            }


            // Signal emission for processed image
            emit sendImageToSave(imagePath, fileHash);

            processAndSendImage(imagePath, fileHash, SendingType::FULL_IMAGE);

            // Signal emission for processed annotation
            //emit sendAnnotationToSaveAnswerReady(QVariantMap(), fileHash, true);

            // Update database with record
            // Ensure sqlManager updates are thread-safe
            // sqlManager->updateFileSendByHash(fileHash, record);
        }


        waitForAllCallbacks(callbackCounter);

        dataController.clearOpenedFilesAndPredictions();

        //emit batchProcessedSignal();
    };

    // Run the batch processing in a separate thread
    auto v = QtConcurrent::run([=]() {
        setNewManager();
        for (int i = 0; i < unsentImages.size(); i += batchSize) {
            int nextBatchEnd = qMin(i + batchSize, unsentImages.size());
            QList<QPair<QString, QString>> batch = unsentImages.mid(i, nextBatchEnd - i);
            batchProcess(batch);
            // Optionally, clean up DataController here after each batch is processed
        }
        //emit allBatchesProcessedSignal();
    });


    // Use QtConcurrent::run to process each batch in a separate thread
    QFuture<void> future;
    for (int i = 0; i < unsentImages.size(); i += batchSize) {
        int nextBatchEnd = qMin(i + batchSize, unsentImages.size());
        QList<QPair<QString, QString>> batch = unsentImages.mid(i, nextBatchEnd - i);
        future = QtConcurrent::run(batchProcess, batch);

        // Optionally, wait for the batch to finish before starting the next
        // But remember, waiting here will block the main thread, so consider handling synchronization differently
    }
}*/
