#ifndef AIMODELCONTROLLER_H
#define AIMODELCONTROLLER_H

#include <QObject>
#include <QDebug>
#include <QString>
#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QMap>
#include <QNetworkReply>
#include <QFile>
#include <QJsonDocument>
#include <QVariantMap>
#include <QPointer>
#include <QDomDocument>
#include <QSet>

#include <functional>
#include <memory>
#include <optional>

#include "dataobject.h"
#include "huggingfaceupload.h"
#include "sharedstructs.h"
#include "sqldatamanager.h"
#include "uploaddestination.h"
#include "uploadmanager.h"

class PackManager;
class TestAiModelController;

// This class holds current stat of QML, e.g. current file, current predictions
class AiModelController : public QObject
{
    Q_OBJECT
    friend class TestAiModelController;

    Q_PROPERTY(QString currentFileName READ getCurrentFileName WRITE setCurrentFileName NOTIFY currentFileNameChanged) // TODO - move to the Data  controller
    Q_PROPERTY(bool sendRunActive READ sendRunActive NOTIFY sendRunActiveChanged)
public:
    // Fixed per-photo send snapshot: destination, keys, size/quality — built once before any
    // network call and passed by value to every later step (POST callbacks, reply handlers,
    // annotation step) for that photo.
    struct PhotoSendPlan {
        QString annotationPackId;
        QString uploadPackId;
        QString destinationId;
        QString host;
        QString destinationLabel; // banner name frozen with the plan
        UploadManager::PackSettings settings;
        // Built once with the plan; file/annotation requests reuse this object.
        std::shared_ptr<UploadDestination::Interface> destination;
        DataController::PhotoUploadEncoding encoding;
        bool resized = false;
    };

    // Why a destination was stopped for the rest of this send run (banner text is per kind).
    enum class UploadStopReason {
        MissingConsent,
        NeedsRegistration,
        Configuration,
        Auth,
        Network,
    };
    explicit AiModelController(DataController& dataController, QPointer<SqlDataManager> sqlManager,
                               QObject *parent = nullptr);
    void setUploadManager(UploadManager *uploadManager) { m_uploadManager = uploadManager; }
    // Tests point Hugging Face uploads at a local server
    void setHuggingFaceEndpoint(const QUrl &endpoint) { m_huggingFaceEndpoint = endpoint; }
    // False when the build cannot send (no cloud config). Sheet and legacy send entries refuse.
    void setSendingAllowed(bool allowed) { m_sendingAllowed = allowed; }
    void setPackManager(PackManager *packManager) { m_packManager = packManager; }
    QList<QVariantMap>& getPredictions() {
        return predictions;
    }

    enum BatchProcessStages {
        OnSendAnnoGooglePredictionEmpty = 1,
        OnSendAnnoGoogleResizedNoName = 2,
        OnSendImageGoogleRepNull = 3,
        OnSendImageGoogleError = 4,
        OnSendImageGoogleHashMismatch = 5,
        OnSendAnnoGoogleFinishSuccess = 6,
        OnSendAnnoGoogleRepNull = 7,
    };
signals:

//Q_SIGNAL void predictionsReady(QVariantList predictions);
    //Q_SIGNAL void predictionsReady(QList<QVariantMap> predictions);
    Q_SIGNAL void predictionsReady();
    Q_SIGNAL void predictionsNotAskedReady();
    Q_SIGNAL void sendImageToSave(QString path, QString hash);
    Q_SIGNAL void sendImageToSaveAnswerReady(QVariantMap answer, QString hash, bool success);
    Q_SIGNAL void sendAnnotationToSaveAnswerReady(QVariantMap answer, QString hash, bool success);
    Q_SIGNAL void SendingComplete();
    Q_SIGNAL void saveCapturedPictureReady(QString path);
    Q_SIGNAL void currentFileNameChanged();
    Q_SIGNAL void imagesPredictionsChanged();
    // processing of the sending images to the server
    Q_SIGNAL void startOfImagesSendingProcessing(QString messageToUser, QString hash);
    Q_SIGNAL void progressInImagesSendingProcessing(QString messageToUser, QString hash);
    Q_SIGNAL void endOfImagesSendingProcessing(QString messageToUser, QString hash);
    // check the Internet connection
    Q_SIGNAL void internetStatus(bool isInternetUp);
    Q_SIGNAL void allBatchesProcessedSignal();
    Q_SIGNAL void batchProcessedSignal();
    // IMPORTANT - this signal serves to count processed files, after adding
    // new early return paths in Google processing, when the file can be processed earlier than OnSendAnnoGoogleFinishSuccess
    // add a new BatchProcessStages member. If introduce e.g. Roboflow batch, use this signal too.
    Q_SIGNAL void imageProcessedSignal(int sender, QString hash);
    // Whole-run stop (401/403 / no consent / no network). Remaining photos stay unsent.
    Q_SIGNAL void sendRunFatalStopped(QString message);
    Q_SIGNAL void sendRunActiveChanged();

public slots:
    void updateSettings(const Settings& updatedSettings);
    void sendCurrentImageToRecognize();
    void sendAllImagesToRecognize();
    void sendImagesClicked(bool resized);
    void onSendImageToRecognizeFinish(QNetworkReply *rep);
    void onSendImageToSaveFinish(QNetworkReply *rep, const QString& hash);
    void onSendAnnotationToSave(QNetworkReply *rep, const QString& hash);
    void forceSendAnnotationToSave();
    //void onSendImageToRecognizeFinish(QNetworkReply *rep);
    void error(QNetworkReply::NetworkError err);
    void changePredictionsToAnnotations(const QVariantList& annotations);
    void saveCapturedPictureButtonClicked(const QString &pathToImage);
    void sendOnlyAnnotations(const bool resized = true);

    Q_INVOKABLE void saveCanvasContent(const QString &base64Content);
    Q_INVOKABLE void setCallbackCounterToZero() {callbackCounter = 0;} // Is it possible that this called and callbackCounter is being incremented at the same time?

    void sendUpdatedFullImages(const bool resized);
    void sendUpdatedFullImagesDeferWrapper(bool resized);

    // Photos with at least one box; the sheet offers to send all of them ("allAnnotated")
    Q_INVOKABLE int annotatedPhotoCount() const;
    // Send sheet: mode "newChanged" (DB queue; "newChangedBoxed" leaves out photos without
    // boxes), "project" (every photo of the open project), "filtered", "selected" or "allAnnotated". Pack rows for the
    // sheet; startSendFromSheet sends checked packs that have a set-up destination (own or
    // per-send override) and stops on fatal errors for the chosen destination.
    // Virtual so tests can count calls without a production counter.
    Q_INVOKABLE virtual QVariantList sendSheetPhotos(const QString &mode) const;
    // Photo count for a mode without building destination-choice rows (radio labels).
    Q_INVOKABLE int sendSheetPhotoCount(const QString &mode) const;
    Q_INVOKABLE QVariantList sendSheetPackRows(const QString &mode) const;
    // Breakdown of the new/changed queue (never sent / failed / boxes not sent / boxes changed).
    Q_INVOKABLE QVariantMap sendSheetBreakdown() const;
    // Waiting photos without boxes, however many one send takes
    Q_INVOKABLE int sendSheetUnboxedCount() const;
    // For the cloud: {photos, classes} of the mode's photos that stay behind for their classes
    Q_INVOKABLE QVariantMap sendSheetHeldBack(const QString &mode) const;
    // destinationOwnerByPackId: annotation pack id → owner pack id string (legacy) or a map
    // {ownerPackId, photoSize?, imageQuality?} frozen from the Send sheet choice.
    // Nothing new starts; the photos already on their way finish and keep their answers
    Q_INVOKABLE void stopSendRun();
    // The photos of the send sheet's "selected" or "filtered" mode: those ticked by the person, or
    // listed by the filter of the strip
    Q_INVOKABLE void setSelectedPhotos(const QStringList &paths);
    Q_INVOKABLE void startSendFromSheet(const QString &mode, const QStringList &checkedPackIds,
                                        const QVariantMap &destinationOwnerByPackId = {});

    // One send-run lifecycle: clears plans / stopped packs / stop messages and sets the override.
    // Refuses (return false + qWarning) while a run is already active.
    bool beginSendRun(const QVariantMap &destinationOwnerByPackId = {});
    void endSendRun();
    bool sendRunActive() const { return m_sendRunActive; }

protected:
    // Starts one upload POST (QNetworkAccessManager::post).
    virtual QNetworkReply *postUploadReply(const QNetworkRequest &request, const QByteArray &body);

private:
    QList<QPair<QString, QString>> openPhotos() const;
    // File name and hash of each ticked photo
    QList<QPair<QString, QString>> m_selectedPhotos;
    // For GCP only: drop photos annotated with a pack other than the built-in one. HTTP and
    // Roboflow keep every hash. *skipped is how many were left out (0 when not filtering).
    QStringList withoutOtherPackPhotos(const QStringList &hashes, int *skipped = nullptr) const;
    bool uploadRestrictsToBundledPackForHash(const QString &hash) const;
    // Why the destination takes neither the photo nor its boxes; empty when it takes them
    QString refusalOfDestination(const QString &hash, const PhotoSendPlan &plan);
    QString packIdForHash(const QString &hash) const;
    // Pack whose destination settings (key, size, quality) apply for this hash in the current run.
    QString uploadPackIdForHash(const QString &hash) const;
    QString packDisplayName(const QString &packId) const;
    bool isPackSendStopped(const QString &packId) const;
    bool isUploadStoppedForHash(const QString &hash) const;
    // Failed/stopped answers for a photo whose destination already stopped in this run.
    void emitStoppedUploadAnswers(const QString &hash, const QString &uploadPackId);
    // Stop further photos of this destination (upload pack id); other destinations continue.
    // Banner names the destination label and lists every stopped pack (one line each).
    bool noteUploadFailure(QNetworkReply::NetworkError error, int httpStatus,
                           const QString &errorString, UploadStopReason kind, const QString &host,
                           const QString &uploadPackId,
                           const QString &configurationReason = {},
                           const QString &destinationLabel = {});
    static UploadStopReason stopReasonFromReply(QNetworkReply::NetworkError error, int httpStatus);
    static UploadStopReason stopReasonFromCannotSend(UploadDestination::CannotSendReason reason);
    // Build this photo's plan from the current settings, keep it for the run and pin its encoding
    // on DataController. Called once per photo before any network call.
    PhotoSendPlan buildSendPlan(const QString &hash, bool resized);
    const PhotoSendPlan *sendPlanForHash(const QString &hash) const;
    void sendPhotoList(const QList<QPair<QString, QString>> &images);
    void recordAnnotationSendStatus(const QString &hash, int status, const QString &comment);
    // Cached selectUnsentSendBreakdown for sheet breakdown text (reset on pack-rows refresh and endSendRun).
    UploadDestination::SendBreakdownCounts sheetBreakdownCounts() const;

    QNetworkAccessManager *manager;

    void setNewManager();

    QList<QVariantMap> predictions; // rename to current predictions
    void sendImageToRecognize(const QByteArray& base64EncodedImage, const QString &hash);
    void sendImageToSaveWithAnnotations(const QByteArray& base64EncodedImage, const QString &hash);
    void sendAnnotationToSave(const QString &hash, bool isForce = false);
    void sendImageToEmail(const QByteArray& base64EncodedImage);
    void sendImageToRecognizeByHash(const QString& hash);
    void sendImageToGoogleCloud(const QByteArray &base64EncodedImage, const QString &hash,
                                const PhotoSendPlan &plan);
    //void sendImageToGoogleCloud(const QByteArray &base64EncodedImage, const QString& hash, const QByteArray &metadata);
    QList<QPair<QString, QString>> readableAnnotatedImages() const;
    // Photos sent side by side; for Hugging Face also the photos of one commit
    int batchSizeFor(const QString &hash) const;
    void sendPhotoToHuggingFace(const QByteArray &jpeg, const QString &hash, const PhotoSendPlan &plan);
    void onHuggingFacePhotoFinished(const HuggingFace::Result &result, const QString &hash,
                                    const PhotoSendPlan &plan);
    QUrl m_huggingFaceEndpoint{QString::fromLatin1(HuggingFace::defaultEndpoint)};
    // One per repository and token, parented to this
    QHash<QString, HuggingFace::Uploader *> m_huggingFaceUploaders;
    void sendAnnotationToSaveGoogle(const QString &hash, const PhotoSendPlan &plan,
                                    bool isForce = true); // TODO replace annotations for now
    void onSendImageToSaveGoogleCloudFinish(QNetworkReply *rep, const QString &hash,
                                            const PhotoSendPlan &plan);
    void onSendAnnotationToGoogleSave(QNetworkReply *rep, const QString &hash,
                                      const PhotoSendPlan &plan);

    // POST an upload request with HTTP/2 off; on a transient ProtocolFailure / Connection closed,
    // retry the same body once, then call onFinished with the last reply (caller deleteLaters it).
    void postUploadRequest(const UploadDestination::OutgoingRequest &requestData,
                           const std::function<void(QNetworkReply *)> &onFinished);
    void setUploadTransferElapsedOverrideMs(qint64 ms)
    {
        m_uploadTransferElapsedOverrideMs = ms;
    }
    qint64 uploadTransferElapsedMs(const QElapsedTimer &clock) const;

    QByteArray getImageBase64EncodingByFileHash(const QString &fileHash);

    QString imageId;

    QString currentFileName;
    int currentFileIndex;

    DataController& dataController;
    Settings settings;
    QPointer<SqlDataManager> sqlManager;
    UploadManager *m_uploadManager = nullptr;
    PackManager *m_packManager = nullptr;
    // Upload-settings pack ids whose destination hit a fatal error in this send run.
    QSet<QString> m_stoppedPackIds;
    // Answers in a row, per destination, that tell of the server and not of the photo: none in
    // time, 429 or 5xx. This many stop the destination, or a dead one is asked for every photo
    static constexpr int failuresBeforeStop = 5;
    // A server that asks for a longer pause than this stops the send
    static constexpr int longestPauseSeconds = 60;
    QHash<QString, int> m_failuresInARow;
    bool m_stopRequested = false;
    bool m_serverStopped = false;
    int m_retryAfterSeconds = 0;
    QSet<QString> m_sentInRun;
    void pauseForTheServer();
    void reportEarlyEnd(const QList<QPair<QString, QString>> &images);
    void failBeforeSending(const QString &filePath, const QString &hash, const QString &reason);
    void noteUploadSuccess(const QString &hash);
    QMap<QString, QString> m_sendRunStopMessages; // pack id → one banner line
    QString m_sendRunStopMessage; // all stopped packs, one line each (joined)
    // Per-send destination override: annotation pack id → upload-settings pack id.
    QVariantMap m_destinationOwnerByPackId;
    QHash<QString, PhotoSendPlan> m_sendPlans;
    bool m_sendRunActive = false;
    bool m_sendingAllowed = true;
    // < 0: use the real QElapsedTimer; >= 0: tests inject elapsed for transfer timeout.
    qint64 m_uploadTransferElapsedOverrideMs = -1;
    // One selectUnsentSendBreakdown per sheet refresh (count + breakdown share it).
    mutable std::optional<UploadDestination::SendBreakdownCounts> m_sheetBreakdownCache;
    // The breakdown counts the same photos as the last rows asked for
    mutable bool m_breakdownWithBoxesOnly = false;

    QVariantMap extractImageMetadata(const QString &filePathHash);

    QMutex mutexDeleteTempCopy;
    int callbackCounter = {0}; // protect with mutex if use in multihread.

    QHash<QString, QString> deleteAfterProcessing; // Maps image hash to file path for deletion
    void scheduleDeletion(const QString &hash, const QString &filePath);

    enum class SendingType{
        RESIZED_IMAGE = 0,
        FULL_IMAGE = 1,
    };

    void sendImages(SendingType type = SendingType::RESIZED_IMAGE);
    void processAndSendImage(const QString &filePath, const QString &hash, SendingType type);
    void waitForAllCallbacks();
public:

    QString getCurrentFileName() const
    {
        qDebug() << "getCurrentFileName called";
        return currentFileName;
    }

    void setCurrentFileName(const QString& name)
    {
        qDebug() << "setCurrentFileName called";
        if (name != currentFileName) {
            currentFileName = name;
            emit currentFileNameChanged();
        }
    }
private slots:
    void onSendAnnotationToSaveAnswerReady(const QVariantMap &response, const QString &hash, bool success);
};

#endif // AIMODELCONTROLLER_H
