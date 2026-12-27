#ifndef UPLOADMANAGER_H
#define UPLOADMANAGER_H

#include "uploaddestination.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

// Settings > Duplicate boxes: the NMS IoU override a user can set per pack.
namespace DuplicateBoxes {
constexpr double minIou = 0.2;
constexpr double maxIou = 0.9;
constexpr double iouStep = 0.05;
// Shown when the pack's manifest states no IoU of its own.
constexpr double fallbackIou = 0.5;
inline bool inRange(double iou)
{
    return iou >= minIou && iou <= maxIou;
}
} // namespace DuplicateBoxes

// Per-pack upload destinations for QML. Each pack has its own kind, URLs/dataset, HTTP and
// Roboflow API keys, photo size and JPEG quality. Consent stays per host. AiModelController
// posts what the pack's destination builds.
class UploadManager : public QObject
{
    Q_OBJECT
    // The pack whose destination the Where to send screen shows (usually the active pack).
    Q_PROPERTY(QString editingPackId READ editingPackId WRITE setEditingPackId NOTIFY editingPackChanged)
    Q_PROPERTY(QString destinationId READ destinationId WRITE setDestinationId NOTIFY destinationChanged)
    Q_PROPERTY(QVariantList destinations READ destinations NOTIFY destinationsChanged)
    Q_PROPERTY(QVariantMap active READ active NOTIFY destinationChanged)
    Q_PROPERTY(bool allowed READ allowed WRITE setAllowed NOTIFY destinationChanged)
    Q_PROPERTY(QString httpFileUrl READ httpFileUrl WRITE setHttpFileUrl NOTIFY destinationChanged)
    Q_PROPERTY(QString httpAnnotationUrl READ httpAnnotationUrl WRITE setHttpAnnotationUrl NOTIFY destinationChanged)
    Q_PROPERTY(QString httpBody READ httpBody WRITE setHttpBody NOTIFY destinationChanged)
    Q_PROPERTY(QString httpKeyHeader READ httpKeyHeader WRITE setHttpKeyHeader NOTIFY destinationChanged)
    Q_PROPERTY(QString httpApiKey READ httpApiKey WRITE setHttpApiKey NOTIFY destinationChanged)
    Q_PROPERTY(QString roboflowDataset READ roboflowDataset WRITE setRoboflowDataset NOTIFY destinationChanged)
    Q_PROPERTY(QString roboflowSplit READ roboflowSplit WRITE setRoboflowSplit NOTIFY destinationChanged)
    Q_PROPERTY(QString roboflowApiKey READ roboflowApiKey WRITE setRoboflowApiKey NOTIFY destinationChanged)
    Q_PROPERTY(QString huggingFaceRepo READ huggingFaceRepo WRITE setHuggingFaceRepo NOTIFY destinationChanged)
    Q_PROPERTY(QString huggingFaceToken READ huggingFaceToken WRITE setHuggingFaceToken NOTIFY destinationChanged)
    Q_PROPERTY(QString photoSize READ photoSize WRITE setPhotoSize NOTIFY destinationChanged)
    Q_PROPERTY(int imageQuality READ imageQuality WRITE setImageQuality NOTIFY destinationChanged)
    // Per-pack NMS IoU (DuplicateBoxes range). Negative means unset → use the pack's
    // postprocess.iou.
    Q_PROPERTY(double duplicateBoxesIou READ duplicateBoxesIou WRITE setDuplicateBoxesIou
               NOTIFY destinationChanged)
    Q_PROPERTY(double duplicateBoxesMinIou READ duplicateBoxesMinIou CONSTANT)
    Q_PROPERTY(double duplicateBoxesMaxIou READ duplicateBoxesMaxIou CONSTANT)
    Q_PROPERTY(double duplicateBoxesIouStep READ duplicateBoxesIouStep CONSTANT)
    Q_PROPERTY(double duplicateBoxesFallbackIou READ duplicateBoxesFallbackIou CONSTANT)

public:
    explicit UploadManager(QObject *parent = nullptr);

    QString editingPackId() const { return m_editingPackId; }
    // While a project of one's own is open, its settings are used to send, whatever model made
    // the boxes; empty otherwise
    void setProjectKey(const QString &key);
    // Gives a project its own settings the first time: a copy of a pack's, without its keys,
    // which are referred to; the defaults when there is no pack
    void ensureProjectSettings(const QString &key, const QString &fromPackId);
    void forgetProjectSettings(const QString &key);
    void setEditingPackId(const QString &packId);

    QString destinationId() const;
    void setDestinationId(const QString &id);

    QVariantList destinations() const;
    QVariantMap active() const;

    bool allowed() const;
    void setAllowed(bool allowed);
    // Per-host consent (HTTP photo + annotation hosts can differ).
    Q_INVOKABLE bool hostAllowed(const QString &host) const;
    Q_INVOKABLE void setHostAllowed(const QString &host, bool allowed);

    QString httpFileUrl() const;
    void setHttpFileUrl(const QString &url);
    QString httpAnnotationUrl() const;
    void setHttpAnnotationUrl(const QString &url);
    QString httpBody() const;
    void setHttpBody(const QString &body);
    QString httpKeyHeader() const;
    void setHttpKeyHeader(const QString &header);
    QString httpApiKey() const;
    void setHttpApiKey(const QString &key);

    QString roboflowDataset() const;
    void setRoboflowDataset(const QString &dataset);
    QString roboflowSplit() const;
    void setRoboflowSplit(const QString &split);
    QString roboflowApiKey() const;
    void setRoboflowApiKey(const QString &key);

    QString huggingFaceRepo() const;
    void setHuggingFaceRepo(const QString &repo);
    QString huggingFaceToken() const;
    void setHuggingFaceToken(const QString &token);

    QString photoSize() const;
    void setPhotoSize(const QString &size);
    Q_INVOKABLE QString photoSizeForPack(const QString &packId) const;
    Q_INVOKABLE int imageQualityForPack(const QString &packId) const;

    int imageQuality() const;
    void setImageQuality(int quality);

    double duplicateBoxesIou() const;
    void setDuplicateBoxesIou(double iou);
    double duplicateBoxesMinIou() const { return DuplicateBoxes::minIou; }
    double duplicateBoxesMaxIou() const { return DuplicateBoxes::maxIou; }
    double duplicateBoxesIouStep() const { return DuplicateBoxes::iouStep; }
    double duplicateBoxesFallbackIou() const { return DuplicateBoxes::fallbackIou; }
    // Stored override for a pack, or a negative value when unset.
    Q_INVOKABLE double duplicateBoxesIouForPack(const QString &packId) const;

    // Pack destination id as stored (none when unset).
    Q_INVOKABLE QString destinationIdForPack(const QString &packId) const;
    Q_INVOKABLE void setDestinationIdForPack(const QString &packId, const QString &id);
    Q_INVOKABLE bool packUploadSetUp(const QString &packId) const;
    Q_INVOKABLE QString packDestinationLabel(const QString &packId) const;
    // { "code": "Ok"|"NotSetUp"|"NoConsent"|"NeedsRegistration"|"Configuration", "text": "..." }
    Q_INVOKABLE QVariantMap cannotSendPackStatus(const QString &packId,
                                                 const QString &userName) const;
    Q_INVOKABLE bool gcpSendNeedsRegistrationForPack(const QString &packId, const QString &userName) const;
    // True when any resolved per-send destination owner is GCP without a registered user.
    Q_INVOKABLE bool gcpSendNeedsRegistrationForOwners(const QVariantList &annotationPackIds,
                                                       const QVariantMap &destinationOwnerByPackId,
                                                       const QString &userName) const;
    Q_INVOKABLE QString translatedName(const QString &id, const QString &fallback) const;

    // Copy legacy global upload settings into every pack that has none. Idempotent.
    Q_INVOKABLE void migrateInstalledPacks(const QStringList &packIds);

    Q_INVOKABLE QString nextSendRowStatus(const QString &current, bool photoAnswer, bool success) const;
    Q_INVOKABLE bool isPublishableRoboflowKey(const QString &apiKey) const;
    // Asks Roboflow which projects the edited pack's key can upload to; roboflowProjectsListed()
    // answers. Only once the user allowed the host.
    Q_INVOKABLE void listRoboflowProjects();

    // Dropdown entries for one send-sheet pack row (own first, then other set-up destinations).
    // packNames: pack id → display name for "as in …"; bundledPackId gates GCP via
    // restrictsUploadToBundledPack / packPhotosDroppedByBundledOnlyDestination.
    Q_INVOKABLE QVariantList destinationChoicesForPack(
        const QString &packId, int photoCount, const QStringList &installedPackIds,
        const QVariantMap &packNames = {}, const QString &bundledPackId = QString()) const;
    // Annotation pack → upload-settings pack for this send. Empty when the choice is not set up.
    Q_INVOKABLE QString resolveUploadPackId(const QString &annotationPackId,
                                            const QString &overrideOwnerPackId) const;

    QVariantList packSendRowsFromPhotos(const QVariantList &photos, const QVariantMap &packNames,
                                        const QString &activePackId = QString(),
                                        const QStringList &installedPackIds = {},
                                        const QString &bundledPackId = QString()) const;
    // destinationOwnerByPackId: annotation pack id → owner string (legacy) or choice map with
    // ownerPackId (empty owner = skip). Empty map keeps set-up-only filtering.
    QVariantList filterPhotosForCheckedPacks(
        const QVariantList &photos, const QStringList &checkedPackIds,
        const QVariantMap &destinationOwnerByPackId = {}) const;

    // Full per-pack upload settings (kind, URLs, keys, size, quality) for a send-plan snapshot.
    struct PackSettings {
        QString destinationId = QString::fromLatin1(UploadDestination::noneId);
        UploadDestination::HttpSettings http;
        UploadDestination::RoboflowSettings roboflow;
        QString httpApiKey;
        QString roboflowApiKey;
        UploadDestination::HuggingFaceSettings huggingFace;
        QString huggingFaceToken;
        QString photoSize = QString::fromLatin1(UploadDestination::photoSizeOriginal);
        int imageQuality = 100;
        // < 0: unset — detector uses the pack's postprocess.iou (else 0.5).
        double duplicateBoxesIou = -1.0;
    };

    PackSettings packSettingsSnapshot(const QString &packId) const;
    // One destination object for a settings snapshot (shared into PhotoSendPlan).
    std::shared_ptr<UploadDestination::Interface>
    sharedDestinationFromSettings(const PackSettings &settings) const;
    // Fills *text when non-null. userName is required: empty + needsAccount() → NeedsRegistration.
    // When destination is non-null (the plan's object), it is used instead of rebuilding from settings.
    UploadDestination::CannotSendReason
    cannotSendReasonForSettings(const PackSettings &settings, const QString &userName,
                                QString *text = nullptr,
                                UploadDestination::Interface *destination = nullptr) const;
    QString destinationLabelForSettings(const PackSettings &settings) const;

signals:
    void editingPackChanged();
    void destinationChanged();
    void destinationsChanged();
    // For the pack that asked; error says why the list is empty
    void roboflowProjectsListed(const QString &packId, const QVariantList &projects, const QString &error);

private:
    PackSettings loadPackSettings(const QString &packId) const;
    void savePackSettings(const QString &packId, const PackSettings &settings);
    bool packHasOwnSettings(const QString &packId) const;
    PackSettings readLegacyGlobalSettings() const;
    std::unique_ptr<UploadDestination::Interface> makeDestination(const PackSettings &settings) const;
    QString labelForPackSettings(const PackSettings &settings) const;
    QString identityForPackSettings(const PackSettings &settings) const;
    PackSettings editingSettings() const;
    void updateEditing(const std::function<void(PackSettings &)> &mutate);
    QString normalizeDestinationId(const QString &id) const;
    QString normalizePhotoSize(const QString &size) const;
    QString normalizeSplit(const QString &split) const;
    int clampJpegQuality(int quality) const;

    void askRoboflow(const QString &packId, const QString &workspace, const QString &apiKey);

    QString m_editingPackId;
    QString m_projectKey;
    QString ownerOf(const QString &packId) const { return m_projectKey.isEmpty() ? packId : m_projectKey; }
    QNetworkAccessManager m_network;
};

#endif // UPLOADMANAGER_H
