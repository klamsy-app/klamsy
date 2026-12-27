#ifndef TEST_AIMODELCONTROLLER_H
#define TEST_AIMODELCONTROLLER_H

#include "aimodelcontroller.h"
#include "uploaddestination.h"

#include <QByteArray>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

#include <cstring>

// Upload reply the test finishes by hand. abort() finishes with OperationCanceledError, as
// QNetworkReplyHttpImpl does.
class FakeUploadReply final : public QNetworkReply
{
public:
    explicit FakeUploadReply(const QNetworkRequest &request = {}, QObject *parent = nullptr)
        : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::PostOperation);
        open(ReadOnly | Unbuffered);
    }

    void configure(NetworkError err, int httpStatus, const QByteArray &body,
                   const QString &errorString = {})
    {
        m_body = body;
        m_offset = 0;
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, httpStatus);
        if (err != NoError)
            setError(err, errorString.isEmpty() ? QStringLiteral("error") : errorString);
    }

    void finishWith(NetworkError err, int httpStatus, const QByteArray &body,
                    const QString &errorString = {})
    {
        if (isFinished())
            return;
        configure(err, httpStatus, body, errorString);
        setFinished(true);
        emit finished();
    }

    void abort() override
    {
        finishWith(OperationCanceledError, 0, {}, QStringLiteral("Operation canceled"));
    }
    qint64 bytesAvailable() const override
    {
        return m_body.size() - m_offset + QIODevice::bytesAvailable();
    }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        if (m_offset >= m_body.size())
            return -1;
        const qint64 n = qMin(maxSize, static_cast<qint64>(m_body.size()) - m_offset);
        memcpy(data, m_body.constData() + m_offset, static_cast<size_t>(n));
        m_offset += n;
        return n;
    }

private:
    QByteArray m_body;
    qint64 m_offset = 0;
};

// Friend test subclass: upload POSTs never reach the network; drive*/inspect helpers live here
// (not on production AiModelController). No API-key accessor — compare keys via equals helpers.
class TestAiModelController : public AiModelController
{
public:
    using AiModelController::AiModelController;

    // A server's answer that is no success and not fatal by itself; 0 is no answer
    bool answerForTest(const QString &packId, int status)
    {
        return noteUploadFailure(status == 0 ? QNetworkReply::OperationCanceledError
                                             : QNetworkReply::UnknownContentError,
                                 status, QStringLiteral("error"), UploadStopReason::Network,
                                 QStringLiteral("example.org"), packId);
    }
    QString packOfForTest(const QString &hash) const { return uploadPackIdForHash(hash); }
    void successForTest(const QString &hash)
    {
        emit sendAnnotationToSaveAnswerReady({}, hash, true);
    }

    QList<UploadDestination::OutgoingRequest> postedUploads;
    QList<QPointer<FakeUploadReply>> pendingUploads;

    QList<UploadDestination::OutgoingRequest> capturedUploadRequestsForTest() const
    {
        return postedUploads;
    }
    void clearCapturedUploadRequestsForTest() { postedUploads.clear(); }

    void setUploadTransferElapsedOverrideMsForTest(qint64 ms)
    {
        setUploadTransferElapsedOverrideMs(ms);
    }

    void resetSendSheetPhotosCallCountForTest() { m_sendSheetPhotosCalls = 0; }
    int sendSheetPhotosCallCountForTest() const { return m_sendSheetPhotosCalls; }

    QVariantList sendSheetPhotos(const QString &mode) const override
    {
        ++m_sendSheetPhotosCalls;
        return AiModelController::sendSheetPhotos(mode);
    }

    void driveFatalStopAndWaitForTest(int inFlight)
    {
        m_stoppedPackIds.clear();
        m_sendRunStopMessages.clear();
        m_sendRunStopMessage.clear();
        callbackCounter = qMax(0, inFlight);
        QTimer::singleShot(0, this, [this, inFlight]() {
            noteUploadFailure(QNetworkReply::AuthenticationRequiredError, 401,
                              QStringLiteral("Unauthorized"), UploadStopReason::Auth,
                              QStringLiteral("api.roboflow.com"), QStringLiteral("test-pack"));
            for (int i = 0; i < inFlight; ++i)
                emit imageProcessedSignal(OnSendImageGoogleError,
                                          QStringLiteral("testhash%1").arg(i));
        });
        if (callbackCounter > 0)
            waitForAllCallbacks();
    }

    void drivePerPackFatalStopForTest(const QString &fatalPackId, const QStringList &packIdsInOrder)
    {
        m_stoppedPackIds.clear();
        m_sendRunStopMessages.clear();
        m_sendRunStopMessage.clear();
        noteUploadFailure(QNetworkReply::AuthenticationRequiredError, 401,
                          QStringLiteral("Unauthorized"), UploadStopReason::Auth,
                          QStringLiteral("api.roboflow.com"), fatalPackId);
        QStringList continued;
        for (const QString &packId : packIdsInOrder) {
            if (!isPackSendStopped(packId))
                continued.append(packId);
        }
        m_sendRunStopMessage += QStringLiteral(" | continue:") + continued.join(QLatin1Char(','));
        emit sendRunFatalStopped(m_sendRunStopMessage);
    }

    void driveNoteUploadFailureForTest(UploadStopReason kind, const QString &uploadPackId,
                                       const QString &host = {},
                                       const QString &configurationReason = {})
    {
        QNetworkReply::NetworkError error = QNetworkReply::NoError;
        int status = 0;
        if (kind == UploadStopReason::Auth) {
            error = QNetworkReply::AuthenticationRequiredError;
            status = UploadDestination::httpUnauthorized;
        } else if (kind == UploadStopReason::Network) {
            error = QNetworkReply::HostNotFoundError;
        }
        noteUploadFailure(error, status, configurationReason, kind, host, uploadPackId,
                          configurationReason);
    }

    void driveSendBatchPreserveOpenedForTest(const QList<QPair<QString, QString>> &batch)
    {
        const QStringList keepOpened = dataController.getOpenedImagesNameHashes();
        for (const auto &image : batch)
            dataController.processImageByPathHash(image.first, image.second);
        dataController.clearOpenedExcept(keepOpened);
    }

    void driveSendPhotoListForTest(const QList<QPair<QString, QString>> &images)
    {
        sendPhotoList(images);
    }

    void driveProcessAndSendImageForTest(const QString &filePath, const QString &hash, bool resized)
    {
        processAndSendImage(filePath, hash,
                            resized ? SendingType::RESIZED_IMAGE : SendingType::FULL_IMAGE);
    }

    // A build without a cloud config cannot select Google Cloud, so the plan names it here
    PhotoSendPlan gcpPlanForTest(const QString &hash)
    {
        PhotoSendPlan plan = buildSendPlan(hash, false);
        plan.destinationId = QString::fromLatin1(UploadDestination::gcpId);
        return plan;
    }

    void driveSendImageToGoogleCloudForTest(const QByteArray &body, const QString &hash)
    {
        sendImageToGoogleCloud(body, hash, gcpPlanForTest(hash));
    }

    void driveSendBoxesToGoogleCloudForTest(const QString &hash)
    {
        sendAnnotationToSaveGoogle(hash, gcpPlanForTest(hash));
    }

    void driveSendAnnotationToSaveGoogleForTest(const QString &hash, bool resized = false)
    {
        sendAnnotationToSaveGoogle(hash, buildSendPlan(hash, resized));
    }

    int settingsImageWidthForTest() const { return settings.imageWidth; }
    int settingsImageHeightForTest() const { return settings.imageHeight; }
    float settingsImageQualityForTest() const { return settings.imageQuality; }

    void driveImageUploadReplyForTest(const QString &hash, bool resized,
                                      QNetworkReply::NetworkError error, int httpStatus,
                                      const QByteArray &body, const QString &errorString = {})
    {
        auto *reply = new FakeUploadReply({}, this);
        reply->configure(error, httpStatus, body, errorString);
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        onSendImageToSaveGoogleCloudFinish(reply, hash, plan ? *plan : buildSendPlan(hash, resized));
    }

    void driveAnnotationUploadReplyForTest(const QString &hash, bool resized,
                                           QNetworkReply::NetworkError error, int httpStatus,
                                           const QByteArray &body, const QString &errorString = {})
    {
        auto *reply = new FakeUploadReply({}, this);
        reply->configure(error, httpStatus, body, errorString);
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        onSendAnnotationToGoogleSave(reply, hash, plan ? *plan : buildSendPlan(hash, resized));
    }

    QString sendPlanDestinationIdForTest(const QString &hash) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan ? plan->destinationId : QString();
    }
    bool sendPlanRoboflowApiKeyEqualsForTest(const QString &hash, const QString &expected) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan && plan->settings.roboflowApiKey == expected;
    }
    QString sendPlanRoboflowSplitForTest(const QString &hash) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan ? plan->settings.roboflow.split : QString();
    }
    bool sendPlanHasHashForTest(const QString &hash) const
    {
        return sendPlanForHash(hash) != nullptr;
    }
    bool sendPlanResizedForTest(const QString &hash) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan && plan->resized;
    }
    QString sendPlanPhotoSizeForTest(const QString &hash) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan ? plan->settings.photoSize : QString();
    }
    int sendPlanEncodingWidthForTest(const QString &hash) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan ? plan->encoding.imageWidth : -1;
    }
    int sendPlanEncodingHeightForTest(const QString &hash) const
    {
        const PhotoSendPlan *plan = sendPlanForHash(hash);
        return plan ? plan->encoding.imageHeight : -1;
    }
    QVariantMap destinationOwnerByPackIdForTest() const { return m_destinationOwnerByPackId; }
    QSet<QString> stoppedPackIdsForTest() const { return m_stoppedPackIds; }
    QString sendRunStopMessageForTest() const { return m_sendRunStopMessage; }
    QString stopMessageForPackForTest(const QString &packId) const
    {
        return m_sendRunStopMessages.value(packId);
    }

protected:
    QNetworkReply *postUploadReply(const QNetworkRequest &request, const QByteArray &body) override
    {
        UploadDestination::OutgoingRequest posted;
        posted.url = request.url();
        posted.body = body;
        posted.contentType = request.header(QNetworkRequest::ContentTypeHeader).toByteArray();
        for (const QByteArray &name : request.rawHeaderList())
            posted.headers.append(qMakePair(name, request.rawHeader(name)));
        postedUploads.append(posted);
        auto *reply = new FakeUploadReply(request, this);
        pendingUploads.append(reply);
        return reply;
    }

private:
    mutable int m_sendSheetPhotosCalls = 0;
};

#endif // TEST_AIMODELCONTROLLER_H
