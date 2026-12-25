#ifndef UPLOADDESTINATION_H
#define UPLOADDESTINATION_H

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QList>
#include <QHash>
#include <QMap>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPair>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include <functional>
#include <memory>
#include <optional>

#include <QSharedPointer>

// Where annotated photos go. Recognition (cloud packs) is separate. Each model pack has its own
// destination in Settings; nothing is sent until the user agrees for that host. See
// src/upload/AGENTS.md.
namespace UploadDestination {

inline constexpr char noneId[] = "none";
inline constexpr char gcpId[] = "gcp";
inline constexpr char httpId[] = "http";
inline constexpr char roboflowDatasetId[] = "roboflow-dataset";
inline constexpr char roboflowHost[] = "api.roboflow.com";
inline constexpr char huggingFaceDatasetId[] = "huggingface-dataset";

// The GCP backend only collects the built-in pack's classes. HTTP and Roboflow take any pack.
// Empty destinationId is treated as GCP-like (legacy unset).
inline bool restrictsUploadToBundledPack(const QString &destinationId)
{
    return destinationId.isEmpty() || destinationId == QLatin1String(gcpId);
}

// Why a pack cannot be sent. QML and C++ use this enum + text — not pasted tr() checks.
enum class CannotSendReason {
    Ok = 0,
    NotSetUp,
    NoConsent,
    NeedsRegistration,
    Configuration,
};

// Client UX only: GCP (and empty/legacy-unset) need a registered userName before send.
// The server does not verify the user. Other destinations work without login.
inline bool gcpSendNeedsRegistration(const QString &destinationId, const QString &userName)
{
    return restrictsUploadToBundledPack(destinationId) && userName.trimmed().isEmpty();
}

// How the photo bytes are put in the HTTP body (same words as a cloud pack's request.body)
namespace Body {
enum class Kind { Jpeg, Base64, Multipart };
inline constexpr char jpeg[] = "jpeg";
inline constexpr char base64[] = "base64";
inline constexpr char multipart[] = "multipart";
}

struct OutgoingRequest {
    QUrl url;
    QByteArray body;
    QByteArray contentType;
    // Extra headers (e.g. Authorization); Content-Type is contentType, not repeated here
    QList<QPair<QByteArray, QByteArray>> headers;
};

// User settings for the generic http destination (QSettings via UploadManager)
struct HttpSettings {
    QString fileUrl;       // required https (http only to localhost)
    QString annotationUrl; // optional; empty: annotations are not sent
    QString body = QString::fromLatin1(Body::jpeg); // jpeg | base64 | multipart
    QString keyHeader = QStringLiteral("Authorization");
    QString keyPrefix = QStringLiteral("Bearer ");
    QString fileField = QStringLiteral("file"); // multipart field name for the photo
};

// Roboflow dataset upload (https://docs.roboflow.com/datasets/manage/manage-images)
struct RoboflowSettings {
    QString dataset; // project URL slug
    QString split = QStringLiteral("train"); // train | valid | test
};

// Hugging Face dataset upload (src/upload/huggingfaceupload.h)
struct HuggingFaceSettings {
    QString repo; // namespace/name
};

struct FileSend {
    QByteArray imageBody; // the same base64 body the app posts today
    QString fileName;
    QString userName;
    bool resized = false;
    int imageWidth = 0;
    int imageHeight = 0;
};

struct AnnotationSend {
    QByteArray annotationBody;
    QString annotationFileName;
    QString userName;
    bool resized = false;
    bool overwrite = true;
    int imageWidth = 0;
    int imageHeight = 0;
    // Image id returned by Roboflow's upload; empty for destinations that do not need it
    QString remoteImageId;
};

class Interface {
public:
    virtual ~Interface() = default;
    virtual QString id() const = 0;
    virtual QString displayName() const = 0;
    // ASCII host shown in the consent text; empty for "none". Primary (photo) host for HTTP.
    virtual QString host() const = 0;
    // Every host that needs upload consent (photo URL, and annotation URL when it differs).
    virtual QStringList hosts() const
    {
        const QString h = host();
        return h.isEmpty() ? QStringList{} : QStringList{h};
    }
    virtual bool isConfigured() const = 0;
    // True only for GCP: send requires a registered account (client UX check).
    virtual bool needsAccount() const { return false; }
    virtual std::optional<OutgoingRequest> fileRequest(const FileSend &send, QString *error) const = 0;
    virtual std::optional<OutgoingRequest> annotationRequest(const AnnotationSend &send,
                                                             QString *error) const = 0;
};

// none always; gcp when cloud-config names file/annotation; http and roboflow-dataset always
// (configured when their fields are set)
// Without the ones the brand forbids.
QStringList availableIds();
// False for a target left out of the brand's BRAND_UPLOAD_TARGETS. The create functions return the
// "none" destination for it, which builds no request.
bool isAllowedByBrand(const QString &id);
// Whether the brand leaves a target that runs on the person's own key, without our cloud
bool hasOwnKeyTarget();
std::unique_ptr<Interface> create(const QString &id);
// annotationApiKey is sent only on the annotation request (empty: no key header there).
std::unique_ptr<Interface> createHttp(const HttpSettings &settings, const QString &apiKey,
                                      const QString &annotationApiKey = QString());
std::unique_ptr<Interface> createRoboflow(const RoboflowSettings &settings, const QString &apiKey);
// Configuration only: photos go through HuggingFace::Uploader, not fileRequest.
std::unique_ptr<Interface> createHuggingFace(const HuggingFaceSettings &settings, const QString &token);

// Pure builders used by the gcp destination — unit-tested so a refactor cannot change the wire
// format by accident (differential check vs the previous hard-coded AiModelController requests).
std::optional<OutgoingRequest> gcpFileRequest(const FileSend &send, QString *error);
std::optional<OutgoingRequest> gcpAnnotationRequest(const AnnotationSend &send, QString *error);

// Same builders with an explicit base URL (for the differential unit test; production passes the
// CloudConfig endpoint).
OutgoingRequest gcpFileRequestAt(QUrl base, const FileSend &send);
OutgoingRequest gcpAnnotationRequestAt(QUrl base, const AnnotationSend &send);

// Generic http builders (unit-tested). imageBody in FileSend is base64, as AiModelController has it.
std::optional<OutgoingRequest> httpFileRequest(const HttpSettings &settings, const FileSend &send,
                                               const QString &apiKey, QString *error);
std::optional<OutgoingRequest> httpAnnotationRequest(const HttpSettings &settings,
                                                     const AnnotationSend &send, const QString &apiKey,
                                                     QString *error);
bool isAllowedUploadUrl(const QUrl &url);

// Roboflow dataset builders (unit-tested against the public Upload API shape).
std::optional<OutgoingRequest> roboflowFileRequest(const RoboflowSettings &settings, const FileSend &send,
                                                   const QString &apiKey, QString *error);
std::optional<OutgoingRequest> roboflowAnnotationRequest(const RoboflowSettings &settings,
                                                         const AnnotationSend &send, const QString &apiKey,
                                                         QString *error);
// VOC XML (the app's current annotation) → Roboflow JSON body with YOLO lines + labelmap.
std::optional<QByteArray> roboflowAnnotationBodyFromVoc(const QByteArray &vocXml,
                                                        const QMap<int, QString> &labelmap, QString *error);
// The name of a class nothing has named, as the export writes it: a bare number would read as
// another server's class number
QString unnamedClass(int classId);
// GCP body: the class number in <name> as the server has it; empty when a box has a class with no
// entry, as a body short of a box would look fully labelled
QByteArray withServerClassNumbers(const QByteArray &vocXml, const QHash<int, int> &numbers);
// HTTP destination: class INDEX in <name> → pack label, add <source><pack>…</pack>, drop <path>.
// Not for GCP, which has withServerClassNumbers().
std::optional<QByteArray> httpAnnotationBodyFromVoc(const QByteArray &vocXml,
                                                    const QMap<int, QString> &labelmap,
                                                    const QString &packId, QString *error);
bool isRoboflowDatasetSlug(const QString &dataset);

// Choosing the dataset from a list: with no workspace the address asks which one the key belongs
// to (POST), with one it asks for that workspace's projects (GET). The key goes in a header, never
// in the URL.
QNetworkRequest roboflowListRequest(const QString &workspace, const QString &apiKey);
// The key's workspace from the answer to the first request; empty when there is none
QString roboflowWorkspaceFrom(const QByteArray &reply);
// The workspace's object-detection projects, the only kind that takes these boxes:
// {"dataset": its name in upload addresses, "name", "images"}
QVariantList roboflowProjectsFrom(const QByteArray &reply);

// Roboflow publishable keys (rf_…) only run inference; dataset upload needs the private key.
bool isPublishableRoboflowKey(const QString &apiKey);

// Sending-popup row statuses. A fail row must never be upgraded.
inline constexpr char rowStart[] = "start";
inline constexpr char rowPhotoOk[] = "success";
inline constexpr char rowDone[] = "successAnnotation";
inline constexpr char rowFail[] = "fail";
// photoAnswer: true for the photo signal, false for the annotation signal.
QString nextSendRowStatus(const QString &current, bool photoAnswer, bool success);

// Drop the account name segment baked into generateFileNameWithAnnotations (…_user_…).
// GCP may keep the name with the user; http and Roboflow must not receive the email.
QString fileNameWithoutUser(const QString &fileName, const QString &userName);

// Swap the dimension "_<smaller side>" segment generateFileNameWithAnnotations wrote (the last
// "_<side>" followed by "_" or ".") for the smaller side after scaling into box. Unchanged when
// either size is empty or the name has no such segment.
QString fileNameWithResizedSide(const QString &fileName, const QSize &original, const QSize &box);

// Parallel uploads to api.roboflow.com have hit HTTP/2 ProtocolFailure / RemoteHostClosedError
// ("Connection closed"). Upload posts turn HTTP/2 off, set a 60 s transfer timeout, and retry
// once on those errors and on a marked transfer timeout. Http2AllowedAttribute=false applies to
// every upload destination on this path (Roboflow and GCP) — intentional: same
// QNetworkAccessManager / parallel-POST failure class.
//
// Qt 6.7.3's setTransferTimeout aborts with OperationCanceledError (not TimeoutError). The upload
// path marks that cancel when elapsed >= the transfer timeout so it is retried once and reported
// as "Timed out — try again"; a plain user cancel (shorter elapsed) is not. NoError is never
// retried, even if a stale timeout marker were present.
inline constexpr int uploadTransferTimeoutMs = 60'000;
inline constexpr char uploadTransferTimedOutProperty[] = "uploadTransferTimedOut";

void configureUploadNetworkRequest(QNetworkRequest *request);
// transferTimedOut: OperationCanceledError cancel with elapsed >= transfer timeout.
bool isRetryableUploadNetworkError(QNetworkReply::NetworkError error, const QString &errorString,
                                   bool transferTimedOut = false);
bool isUploadTransferTimeout(const QNetworkReply *reply);
// Roboflow refused boxes because the photo has some. The answer is not in their REST
// documentation; this is what their own Python SDK looks for.
bool isRoboflowAlreadyAnnotated(int httpStatus, const QByteArray &body);
// True for 3xx: ManualRedirectPolicy leaves the redirect reply unfollowed.
bool isUploadRedirectStatus(int httpStatus);
// Scheme, host and port: what a key given for one server may go to
bool isSameServer(const QUrl &first, const QUrl &second);
// Network errors quote the whole address, and a query can hold a key
QString withoutQueries(const QString &text);
// Per-photo send-history comment for a failed upload reply (timeout / redirect → fixed string).
QString uploadFailureComment(QNetworkReply::NetworkError error, const QString &errorString,
                             bool transferTimedOut = false, int httpStatus = 0);

// Self-scheduling upload retry callback. The std::function stored in the SharedPointer captures
// that same SharedPointer; call clearUploadRetryRun after the final attempt so the cycle (and any
// payload the body keeps alive, e.g. the base64 photo) can free.
QSharedPointer<std::function<void()>> makeUploadRetryRun(
    std::function<void(const QSharedPointer<std::function<void()>> &run)> body);
void clearUploadRetryRun(const QSharedPointer<std::function<void()>> &run);

// Class names are embedded in upload file names; replace path separators and other
// characters that break a single path segment (e.g. "МОН/ПВП-50" → "МОН-ПВП-50").
// Spaces are kept (GCP name parsers may rely on them).
QString sanitizeClassNameForFile(const QString &className);

// Decode a photo with EXIF Orientation applied so width/height and pixels are upright.
QImage readImageUpright(const QString &imagePath);
// Upright pixel size (Orientation applied). QImageReader::size() alone is the stored size.
QSize imageSizeUpright(const QString &imagePath);
// Raw stored size without applying Orientation (for comparing legacy sideways annotations).
QSize imageSizeStored(const QString &imagePath);

// JPEG for an upload body: decode upright and re-encode at quality so EXIF/GPS/APP1 are not sent.
// A non-empty box scales the photo to fit it, keeping the aspect ratio. Empty when the path cannot
// be loaded or encoded.
QByteArray jpegBytesWithoutMetadata(const QString &imagePath, int quality, const QSize &box = {});

// Ensure an upload file name is a single path segment and keeps a real extension.
// content:// photos often yield an empty suffix; fallbackExtension (default "jpg") is used then.
QString sanitizeUploadFileName(const QString &fileName,
                               const QString &fallbackExtension = QStringLiteral("jpg"));

// SendHistory status ids (same numbers as sharedstructs.h sendStatus). -1 = SQL NULL / never set.
inline constexpr int statusUnset = -1;
inline constexpr int statusSucceeded = 0;
inline constexpr int statusRescheduled = 1;
inline constexpr int statusFailed = 2;

// One photo's send-history + box dates. filesUpdateDate is accepted only so callers can prove
// that Files.UpdateDate (capture/insert time) must NOT make photoNeedsSend true by itself.
struct SendSelectionState {
    int sendFileStatus = statusUnset;
    int sendAnnotationStatus = statusUnset;
    QDateTime sendFileDate;
    QDateTime sendAnnotationDate;
    QDateTime boxesUpdateDate; // max(Annotations.UpdateDate); invalid when no boxes
    QDateTime filesUpdateDate; // intentionally unused by photoNeedsSend
};

// Never sent, last attempt failed/rescheduled, incomplete after a photo-only success, or boxes
// changed after the last good annotation send. Opening a photo alone never qualifies.
bool photoNeedsSend(const SendSelectionState &state);

// Why a selected photo is in the send queue (mutually exclusive; same order as photoNeedsSend).
enum class SendReason {
    None = 0,
    NeverSent,
    FailedEarlier,
    BoxesNotSent,
    BoxesChanged,
};
SendReason classifySendReason(const SendSelectionState &state);

struct SendBreakdownCounts {
    int neverSent = 0;
    int failedEarlier = 0;
    int boxesNotSent = 0;
    int boxesChanged = 0;
    int total() const
    {
        return neverSent + failedEarlier + boxesNotSent + boxesChanged;
    }
};
void addSendReason(SendBreakdownCounts &counts, SendReason reason);
// "1 new · 27 failed earlier · 8 boxes not sent" — only non-zero parts; empty when all zero.
// Strings are QCoreApplication::translate("UploadDestination", …) for the send sheet.
QString formatSendBreakdown(const SendBreakdownCounts &counts);

// train | valid | test (val/validation → valid; anything else → train).
QString normalizeRoboflowSplit(const QString &split);

// Destination photo size (resize is a destination setting, not a menu item).
inline constexpr char photoSizeOriginal[] = "original";
inline constexpr char photoSize2048[] = "2048";
inline constexpr char photoSize1024[] = "1024";
inline constexpr int photoSide2048 = 2048;
inline constexpr int photoSide1024 = 1024;
bool isKnownPhotoSize(const QString &size);
int photoSizeSide(const QString &size); // 0 = original
// Settings-page labels for a size id: "original", "2048 px", "1024 px".
QString photoSizeLabel(const QString &photoSize);

// Fatal for the whole run: the same answer will repeat for every photo. Per-photo errors
// (one connection closed, one bad file) are not fatal.
bool isFatalUploadFailure(QNetworkReply::NetworkError error, int httpStatus,
                          const QString &errorString, bool missingConsent = false);

// Why the send run stopped a destination (banner wording).
enum class FatalStopKind {
    MissingConsent,
    NeedsRegistration,
    Configuration,
    Auth,
    Network,
};

// Short message for the sheet when a fatal answer stops the run (never includes secrets).
// destinationName is prefixed for non-Auth kinds ("name: base"); Auth embeds the name in base.
QString fatalUploadMessage(FatalStopKind kind, const QString &host = {},
                           const QString &destinationName = {},
                           const QString &configurationReason = {},
                           const QString &errorString = {});
// Derive Auth/Network (and MissingConsent via the flag) from the reply; same sheet wording.
QString fatalUploadMessage(QNetworkReply::NetworkError error, int httpStatus,
                           const QString &errorString, bool missingConsent = false,
                           const QString &host = {}, const QString &destinationName = {});

inline constexpr int httpUnauthorized = 401;
inline constexpr int httpForbidden = 403;
inline constexpr int httpConflict = 409;

// Per-pack send sheet: one row per pack that has candidate photos.
struct PackSendRow {
    QString packId;
    QString packName;
    int photoCount = 0;
    QString destinationId;
    QString destinationLabel; // e.g. "Roboflow: garden-birds" or "not set up"
    bool setUp = false;
    bool checked = false; // default: every set-up pack (UploadManager may clear non-sendable)
};

struct PackSendPhoto {
    QString fileName;
    QString fileHash;
    QString packId;
};

// One dropdown entry for a send-sheet pack row. ownerPackId is whose destination settings
// (key, host) apply for this send; empty means None / skip. Photo size and quality are chosen
// on the row (defaults from the source pack), not as separate dropdown variants.
struct DestinationChoice {
    QString ownerPackId;
    QString ownerPackName;
    QString destinationId;
    QString label;    // "Roboflow: garden-birds", "Own server: localhost", "None"
    QString identity; // kind + target (see destinationIdentity); dropdown dedup key
    QString photoSize = QString::fromLatin1(photoSizeOriginal); // unused by UI; kept for callers
    int imageQuality = 100;
    QString roboflowSplit; // train|valid|test when destination is Roboflow; empty otherwise
    QString text;      // same as shortText (legacy field)
    QString shortText; // destination label only (None / GCP refused / configured dest)
    QString detailText; // unused; size/quality are separate row controls
};

// First 8 hex chars of SHA-256 of the API key (empty key → empty string). Never log the key.
QString apiKeyFingerprint(const QString &apiKey);

// Stable identity for dropdown dedup. Raw API keys are never included — only fingerprints.
// gcp / none: kind alone. Roboflow: roboflow-dataset|<dataset>|<split>|<keyfp>.
// HTTP: http|<fileUrl>|<annotationUrl>|<body>|<keyfp>.
QString destinationIdentity(const QString &destinationId, const QString &target,
                            const QString &splitOrAnnotationUrl = QString(),
                            const QString &bodyFormat = QString(),
                            const QString &apiKey = QString());

// True when this annotation pack's photos are dropped on a destination that
// restrictsUploadToBundledPack (same rule as DataController::annotatedWithOtherPack).
inline bool packPhotosDroppedByBundledOnlyDestination(const QString &annotationPackId,
                                                      const QString &bundledPackId)
{
    return !annotationPackId.isEmpty() && annotationPackId != bundledPackId;
}

// First entry = pack's own destination (or None / GCP-refused); then every other set-up
// destination from installed packs, deduplicated by identity only (same host/key with different
// photo sizes collapses to one entry). Destinations that restrictsUploadToBundledPack are
// omitted when packPhotosDroppedByBundledOnlyDestination. When the pack's own destination is
// refused that way, the first entry says so (owner empty). shortText is the destination label.
QList<DestinationChoice> buildSendDestinationChoices(
    const QString &packId, int photoCount, bool packSetUp, const QString &ownDestinationId,
    const QString &ownLabel, const QString &ownIdentity,
    const QList<DestinationChoice> &otherSetUpChoices,
    const QString &bundledPackId = QString(),
    const QString &ownPhotoSize = QString::fromLatin1(photoSizeOriginal),
    int ownImageQuality = 100,
    const QString &ownPackName = QString(),
    const QString &ownRoboflowSplit = QString());

// Resolve which pack's destination settings to use for this send. Empty override → empty (skip).
// Non-empty override → that pack when it is set up; otherwise empty.
QString resolveUploadPackId(const QString &annotationPackId, const QString &overrideOwnerPackId,
                            const std::function<bool(const QString &packId)> &isSetUp);

// Send-sheet destinationOwnerByPackId value: legacy owner pack id string, or a map with
// ownerPackId (and optional photoSize / imageQuality frozen from the chosen row).
QString ownerPackIdFromDestinationChoice(const QVariant &choice);

// Build sheet rows from photos grouped by pack. destinationForPack / labelForPack / isSetUp
// are looked up by pack id. Packs that are not set up stay in the list (never dropped silently)
// with setUp=false and checked=false. Every set-up pack is ticked by default; UploadManager
// clears ticks for rows that are not sendable (no consent / GCP refused). When present in the
// photo set, activePackId is listed first so the sheet shows it without scrolling.
QList<PackSendRow> buildPackSendRows(
    const QList<PackSendPhoto> &photos,
    const std::function<QString(const QString &packId)> &destinationForPack,
    const std::function<QString(const QString &packId)> &labelForPack,
    const std::function<bool(const QString &packId)> &isSetUp,
    const std::function<QString(const QString &packId)> &packName,
    const QString &activePackId = QString());

// When photoSize is a resize side (2048 / 1024), write that side into imageWidth/imageHeight.
// "original" leaves the settings unchanged (resize path is not used).
void applyPhotoSizeToSettings(int *imageWidth, int *imageHeight, const QString &photoSize);

// Same geometry as QImage::scaled(..., Qt::KeepAspectRatio) / DataController::resizeImage:
// fit original into targetBox. Used for VOC <size> and box scaling on resized uploads.
QSize annotationSizeAfterResize(QSize original, QSize targetBox);

// Keep only photos whose pack is checked and sendable (set up, or an override owner that is).
QList<PackSendPhoto> filterPhotosForSend(const QList<PackSendPhoto> &photos,
                                         const QSet<QString> &checkedPackIds,
                                         const std::function<bool(const QString &packId)> &isSendable);

}

#endif // UPLOADDESTINATION_H
