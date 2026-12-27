#include "uploadmanager.h"

#include "brand.h"
#include "sharedstructs.h"

#include <QNetworkReply>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace {

const QString allowedGroup = QStringLiteral("upload/allowed/");
const QString packSettingsRoot = QStringLiteral("upload/pack/");
const QString migratedKey = QStringLiteral("upload/packSettingsMigrated");

// Legacy global keys — non-secret ones stay after migrate; upload/apiKey/* is removed once copied.
const QString legacyDestinationKey = QStringLiteral("upload/destination");
const QString legacyApiKeyGroup = QStringLiteral("upload/apiKey/");
const QString legacyApiKeyGroupName = QStringLiteral("upload/apiKey");
const QString legacyHttpFileUrlKey = QStringLiteral("upload/http/fileUrl");
const QString legacyHttpAnnotationUrlKey = QStringLiteral("upload/http/annotationUrl");
const QString legacyHttpBodyKey = QStringLiteral("upload/http/body");
const QString legacyHttpKeyHeaderKey = QStringLiteral("upload/http/keyHeader");
const QString legacyRoboflowDatasetKey = QStringLiteral("upload/roboflow/dataset");
const QString legacyRoboflowSplitKey = QStringLiteral("upload/roboflow/split");
const QString legacyPhotoSizeKey = QStringLiteral("upload/photoSize");
const QString legacyImageQualityKey = QStringLiteral("upload/imageQuality");
const QString legacyImageQualityIniKey = QStringLiteral("imageQuality");
const QString legacyPackDestinationGroup = QStringLiteral("upload/packDestination/");

// A project's settings name the pack whose keys they use, so that no key is stored twice
const QString keysFromKey = QStringLiteral("keysFrom");

QString packGroup(const QString &packId)
{
    return packSettingsRoot + packId + QLatin1Char('/');
}

int legacyImageQualityFromConfigIni()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                         + QStringLiteral("/config.ini");
    QSettings ini(path, QSettings::IniFormat);
    ini.beginGroup(QString::fromUtf8(Brand::settingsGroup()));
    const int quality = ini.value(legacyImageQualityIniKey, PhotoDefaults::maxJpegQuality).toInt();
    return std::clamp(quality, PhotoDefaults::minJpegQuality, PhotoDefaults::maxJpegQuality);
}

}

UploadManager::UploadManager(QObject *parent)
    : QObject(parent)
{
}

QString UploadManager::translatedName(const QString &id, const QString &fallback) const
{
    if (id == QLatin1String(UploadDestination::noneId))
        return tr("Nowhere (do not upload)");
    if (id == QLatin1String(UploadDestination::gcpId))
        return tr("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::displayName()));
    if (id == QLatin1String(UploadDestination::httpId))
        return tr("Own server (HTTP)");
    if (id == QLatin1String(UploadDestination::roboflowDatasetId))
        return tr("Roboflow dataset");
    if (id == QLatin1String(UploadDestination::huggingFaceDatasetId))
        return tr("Hugging Face dataset");
    return fallback;
}

int UploadManager::clampJpegQuality(int quality) const
{
    return std::clamp(quality, PhotoDefaults::minJpegQuality, PhotoDefaults::maxJpegQuality);
}

QString UploadManager::normalizeDestinationId(const QString &id) const
{
    const QStringList ids = UploadDestination::availableIds();
    return ids.contains(id) ? id : QString::fromLatin1(UploadDestination::noneId);
}

QString UploadManager::normalizePhotoSize(const QString &size) const
{
    return UploadDestination::isKnownPhotoSize(size)
               ? size
               : QString::fromLatin1(UploadDestination::photoSizeOriginal);
}

QString UploadManager::normalizeSplit(const QString &split) const
{
    return UploadDestination::normalizeRoboflowSplit(split);
}

bool UploadManager::packHasOwnSettings(const QString &packId) const
{
    if (packId.isEmpty())
        return false;
    return QSettings().contains(packGroup(packId) + QStringLiteral("destination"));
}

void UploadManager::setProjectKey(const QString &key)
{
    if (key == m_projectKey)
        return;
    m_projectKey = key;
    emit destinationChanged();
}

void UploadManager::ensureProjectSettings(const QString &key, const QString &fromPackId)
{
    if (key.isEmpty() || packHasOwnSettings(key))
        return;
    const PackSettings settings = loadPackSettings(fromPackId);
    if (!fromPackId.isEmpty())
        QSettings().setValue(packGroup(key) + keysFromKey, fromPackId);
    savePackSettings(key, settings);
}

void UploadManager::forgetProjectSettings(const QString &key)
{
    if (!key.isEmpty())
        QSettings().remove(packGroup(key).chopped(1));
}

UploadManager::PackSettings UploadManager::loadPackSettings(const QString &packId) const
{
    PackSettings out;
    if (packId.isEmpty())
        return out;
    QSettings settings;
    const QString root = packGroup(packId);
    if (!settings.contains(root + QStringLiteral("destination")))
        return out;
    out.destinationId = normalizeDestinationId(
        settings.value(root + QStringLiteral("destination")).toString());
    out.http.fileUrl = settings.value(root + QStringLiteral("http/fileUrl")).toString();
    out.http.annotationUrl = settings.value(root + QStringLiteral("http/annotationUrl")).toString();
    out.http.body = settings.value(root + QStringLiteral("http/body"),
                                   QString::fromLatin1(UploadDestination::Body::jpeg))
                        .toString();
    out.http.keyHeader = settings.value(root + QStringLiteral("http/keyHeader"),
                                        QStringLiteral("Authorization"))
                             .toString();
    out.roboflow.dataset = settings.value(root + QStringLiteral("roboflow/dataset")).toString();
    out.roboflow.split = normalizeSplit(
        settings.value(root + QStringLiteral("roboflow/split"), QStringLiteral("train")).toString());
    const QString keysFrom = settings.value(root + keysFromKey).toString();
    // A key of its own, else the one of the pack referred to. An HTTP key goes only to the host
    // it was given for
    const auto secret = [&](const QString &name) {
        if (settings.contains(root + name) || keysFrom.isEmpty())
            return settings.value(root + name).toString();
        const QString from = packGroup(keysFrom);
        if (name == QLatin1String("http/apiKey")
            && !UploadDestination::isSameServer(
                QUrl(out.http.fileUrl.trimmed()),
                QUrl(settings.value(from + QStringLiteral("http/fileUrl")).toString().trimmed())))
            return QString();
        return settings.value(from + name).toString();
    };
    out.httpApiKey = secret(QStringLiteral("http/apiKey"));
    out.roboflowApiKey = secret(QStringLiteral("roboflow/apiKey"));
    out.huggingFace.repo = settings.value(root + QStringLiteral("huggingface/repo")).toString();
    out.huggingFaceToken = secret(QStringLiteral("huggingface/token"));
    out.photoSize = normalizePhotoSize(
        settings.value(root + QStringLiteral("photoSize"),
                       QString::fromLatin1(UploadDestination::photoSizeOriginal))
            .toString());
    out.imageQuality = clampJpegQuality(
        settings.value(root + QStringLiteral("imageQuality"), PhotoDefaults::maxJpegQuality).toInt());
    if (settings.contains(root + QStringLiteral("duplicateBoxesIou"))) {
        const double iou = settings.value(root + QStringLiteral("duplicateBoxesIou")).toDouble();
        if (DuplicateBoxes::inRange(iou))
            out.duplicateBoxesIou = iou;
    }
    return out;
}

void UploadManager::savePackSettings(const QString &packId, const PackSettings &settings)
{
    if (packId.isEmpty())
        return;
    QSettings store;
    const QString root = packGroup(packId);
    store.setValue(root + QStringLiteral("destination"), settings.destinationId);
    store.setValue(root + QStringLiteral("http/fileUrl"), settings.http.fileUrl);
    store.setValue(root + QStringLiteral("http/annotationUrl"), settings.http.annotationUrl);
    store.setValue(root + QStringLiteral("http/body"), settings.http.body);
    store.setValue(root + QStringLiteral("http/keyHeader"), settings.http.keyHeader);
    const QString keysFrom = store.value(root + keysFromKey).toString();
    const auto saveSecret = [&](const QString &name, const QString &value) {
        // The referred pack's key passing through is not stored, so that it stays referred to. Nor is
        // the empty HTTP key read while the address is another server's
        const bool passing = !keysFrom.isEmpty() && !store.contains(root + name)
                             && (value == store.value(packGroup(keysFrom) + name).toString()
                                 || (value.isEmpty() && name == QLatin1String("http/apiKey")));
        if (passing)
            store.remove(root + name);
        else
            store.setValue(root + name, value);
    };
    saveSecret(QStringLiteral("http/apiKey"), settings.httpApiKey);
    store.setValue(root + QStringLiteral("roboflow/dataset"), settings.roboflow.dataset);
    store.setValue(root + QStringLiteral("roboflow/split"), settings.roboflow.split);
    saveSecret(QStringLiteral("roboflow/apiKey"), settings.roboflowApiKey);
    store.setValue(root + QStringLiteral("huggingface/repo"), settings.huggingFace.repo);
    saveSecret(QStringLiteral("huggingface/token"), settings.huggingFaceToken);
    store.setValue(root + QStringLiteral("photoSize"), settings.photoSize);
    store.setValue(root + QStringLiteral("imageQuality"), settings.imageQuality);
    if (DuplicateBoxes::inRange(settings.duplicateBoxesIou))
        store.setValue(root + QStringLiteral("duplicateBoxesIou"), settings.duplicateBoxesIou);
    else
        store.remove(root + QStringLiteral("duplicateBoxesIou"));
}

UploadManager::PackSettings UploadManager::readLegacyGlobalSettings() const
{
    PackSettings out;
    QSettings settings;
    out.destinationId = normalizeDestinationId(
        settings.value(legacyDestinationKey, QString::fromLatin1(UploadDestination::noneId)).toString());
    out.http.fileUrl = settings.value(legacyHttpFileUrlKey).toString();
    out.http.annotationUrl = settings.value(legacyHttpAnnotationUrlKey).toString();
    out.http.body = settings.value(legacyHttpBodyKey, QString::fromLatin1(UploadDestination::Body::jpeg))
                        .toString();
    out.http.keyHeader = settings.value(legacyHttpKeyHeaderKey, QStringLiteral("Authorization")).toString();
    out.roboflow.dataset = settings.value(legacyRoboflowDatasetKey).toString();
    out.roboflow.split = normalizeSplit(
        settings.value(legacyRoboflowSplitKey, QStringLiteral("train")).toString());
    out.photoSize = normalizePhotoSize(
        settings.value(legacyPhotoSizeKey, QString::fromLatin1(UploadDestination::photoSizeOriginal))
            .toString());
    if (settings.contains(legacyImageQualityKey))
        out.imageQuality = clampJpegQuality(settings.value(legacyImageQualityKey).toInt());
    else
        out.imageQuality = legacyImageQualityFromConfigIni();

    // Both keys, regardless of which destination is selected now.
    const QString host = QUrl(out.http.fileUrl.trimmed()).host();
    if (!host.isEmpty())
        out.httpApiKey = settings.value(legacyApiKeyGroup + host).toString();
    out.roboflowApiKey =
        settings.value(legacyApiKeyGroup + QLatin1String(UploadDestination::roboflowHost)).toString();
    return out;
}

void UploadManager::migrateInstalledPacks(const QStringList &packIds)
{
    QSettings settings;
    if (settings.value(migratedKey, false).toBool())
        return; // one-time; packs installed later start with nowhere
    // No pack to copy into yet: keep the legacy settings and keys for the next call
    if (packIds.isEmpty())
        return;

    const PackSettings global = readLegacyGlobalSettings();
    for (const QString &packId : packIds) {
        if (packId.isEmpty() || packHasOwnSettings(packId))
            continue;
        PackSettings copy = global;
        // Old per-pack override of the destination kind, when present.
        const QString overrideId = settings.value(legacyPackDestinationGroup + packId).toString();
        if (!overrideId.isEmpty())
            copy.destinationId = normalizeDestinationId(overrideId);
        savePackSettings(packId, copy);
    }

    // Secrets are now under each pack; drop the legacy host-keyed copies.
    settings.beginGroup(legacyApiKeyGroupName);
    settings.remove(QString());
    settings.endGroup();

    settings.setValue(migratedKey, true);
    emit destinationChanged();
}

std::unique_ptr<UploadDestination::Interface>
UploadManager::makeDestination(const PackSettings &settings) const
{
    if (settings.destinationId == QLatin1String(UploadDestination::httpId)) {
        // Key goes to the annotation host only when that host is consented (same host as the
        // photo URL always shares the photo-host consent).
        QString annotationKey = settings.httpApiKey;
        const QUrl file(settings.http.fileUrl.trimmed(), QUrl::StrictMode);
        const QUrl annotation(settings.http.annotationUrl.trimmed(), QUrl::StrictMode);
        const bool otherServer = !UploadDestination::isSameServer(file, annotation);
        // Another scheme or port of the photo's host is another server too
        if (!annotation.host().isEmpty() && otherServer
            && (annotation.host() == file.host() || !hostAllowed(annotation.host()))) {
            annotationKey = QStringLiteral(""); // explicit empty: no Authorization on annotation
        }
        return UploadDestination::createHttp(settings.http, settings.httpApiKey, annotationKey);
    }
    if (settings.destinationId == QLatin1String(UploadDestination::roboflowDatasetId))
        return UploadDestination::createRoboflow(settings.roboflow, settings.roboflowApiKey);
    if (settings.destinationId == QLatin1String(UploadDestination::huggingFaceDatasetId))
        return UploadDestination::createHuggingFace(settings.huggingFace, settings.huggingFaceToken);
    return UploadDestination::create(settings.destinationId);
}

void UploadManager::setEditingPackId(const QString &packId)
{
    if (packId == m_editingPackId)
        return;
    m_editingPackId = packId;
    emit editingPackChanged();
    emit destinationChanged();
}

UploadManager::PackSettings UploadManager::editingSettings() const
{
    return loadPackSettings(m_editingPackId);
}

void UploadManager::updateEditing(const std::function<void(PackSettings &)> &mutate)
{
    if (m_editingPackId.isEmpty())
        return;
    PackSettings settings = loadPackSettings(m_editingPackId);
    mutate(settings);
    savePackSettings(m_editingPackId, settings);
    emit destinationChanged();
}

QString UploadManager::destinationId() const
{
    return editingSettings().destinationId;
}

void UploadManager::setDestinationId(const QString &id)
{
    const QString next = normalizeDestinationId(id);
    updateEditing([&](PackSettings &s) { s.destinationId = next; });
}

QString UploadManager::photoSize() const
{
    return editingSettings().photoSize;
}

void UploadManager::setPhotoSize(const QString &size)
{
    const QString next = normalizePhotoSize(size);
    updateEditing([&](PackSettings &s) { s.photoSize = next; });
}

QString UploadManager::photoSizeForPack(const QString &packId) const
{
    return loadPackSettings(ownerOf(packId)).photoSize;
}

int UploadManager::imageQualityForPack(const QString &packId) const
{
    return loadPackSettings(ownerOf(packId)).imageQuality;
}

int UploadManager::imageQuality() const
{
    return editingSettings().imageQuality;
}

void UploadManager::setImageQuality(int quality)
{
    const int next = clampJpegQuality(quality);
    updateEditing([&](PackSettings &s) { s.imageQuality = next; });
}

double UploadManager::duplicateBoxesIou() const
{
    return editingSettings().duplicateBoxesIou;
}

void UploadManager::setDuplicateBoxesIou(double iou)
{
    double next = -1.0;
    if (std::isfinite(iou) && DuplicateBoxes::inRange(iou)) {
        // Snap to the steps of the Settings control.
        next = std::round(iou / DuplicateBoxes::iouStep) * DuplicateBoxes::iouStep;
        next = std::clamp(next, DuplicateBoxes::minIou, DuplicateBoxes::maxIou);
    }
    updateEditing([&](PackSettings &s) { s.duplicateBoxesIou = next; });
}

double UploadManager::duplicateBoxesIouForPack(const QString &packId) const
{
    return loadPackSettings(ownerOf(packId)).duplicateBoxesIou;
}

QVariantList UploadManager::destinations() const
{
    const PackSettings current = editingSettings();
    QVariantList list;
    for (const QString &id : UploadDestination::availableIds()) {
        PackSettings probe = current;
        probe.destinationId = id;
        auto dest = makeDestination(probe);
        list.append(QVariantMap{{QStringLiteral("id"), dest->id()},
                                {QStringLiteral("name"), translatedName(dest->id(), dest->displayName())},
                                {QStringLiteral("host"), dest->host()},
                                {QStringLiteral("hosts"), dest->hosts()},
                                {QStringLiteral("configured"), dest->isConfigured()}});
    }
    return list;
}

QVariantMap UploadManager::active() const
{
    auto dest = makeDestination(editingSettings());
    return QVariantMap{{QStringLiteral("id"), dest->id()},
                       {QStringLiteral("name"), translatedName(dest->id(), dest->displayName())},
                       {QStringLiteral("host"), dest->host()},
                       {QStringLiteral("hosts"), dest->hosts()},
                       {QStringLiteral("configured"), dest->isConfigured()}};
}

void UploadManager::listRoboflowProjects()
{
    const QString apiKey = editingSettings().roboflowApiKey;
    if (!UploadDestination::isAllowedByBrand(QString::fromLatin1(UploadDestination::roboflowDatasetId))
        || apiKey.isEmpty() || isPublishableRoboflowKey(apiKey)
        || !hostAllowed(QString::fromLatin1(UploadDestination::roboflowHost))) {
        emit roboflowProjectsListed(m_editingPackId, {},
                                    tr("Enter your private API key and allow the app to contact Roboflow first"));
        return;
    }
    askRoboflow(m_editingPackId, QString(), apiKey);
}

// Two requests: which workspace the key belongs to, then that workspace's projects
void UploadManager::askRoboflow(const QString &packId, const QString &workspace, const QString &apiKey)
{
    QNetworkRequest request = UploadDestination::roboflowListRequest(workspace, apiKey);
    QNetworkReply *reply = nullptr;
    if (workspace.isEmpty()) {
        // A POST names the key's workspace, a plain GET of the root only greets
        request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/x-www-form-urlencoded"));
        reply = m_network.post(request, QByteArray());
    } else {
        reply = m_network.get(request);
    }
    connect(reply, &QNetworkReply::finished, this, [this, reply, packId, workspace, apiKey]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == UploadDestination::httpUnauthorized || status == UploadDestination::httpForbidden) {
            emit roboflowProjectsListed(packId, {}, tr("Roboflow did not accept the API key"));
            return;
        }
        if (reply->error() != QNetworkReply::NoError || UploadDestination::isUploadRedirectStatus(status)) {
            emit roboflowProjectsListed(packId, {}, tr("Could not get the list from Roboflow: %1")
                                                        .arg(UploadDestination::withoutQueries(reply->errorString())));
            return;
        }
        const QByteArray body = reply->readAll();
        if (workspace.isEmpty()) {
            const QString found = UploadDestination::roboflowWorkspaceFrom(body);
            if (found.isEmpty())
                emit roboflowProjectsListed(packId, {}, tr("Roboflow named no workspace for this key"));
            else
                askRoboflow(packId, found, apiKey);
            return;
        }
        const QVariantList projects = UploadDestination::roboflowProjectsFrom(body);
        emit roboflowProjectsListed(packId, projects,
                                    projects.isEmpty() ? tr("No object detection project in this workspace")
                                                       : QString());
    });
}

bool UploadManager::allowed() const
{
    auto dest = makeDestination(editingSettings());
    const QStringList hosts = dest->hosts();
    if (hosts.isEmpty())
        return dest->id() != QLatin1String(UploadDestination::noneId) && dest->isConfigured();
    for (const QString &host : hosts) {
        if (!hostAllowed(host))
            return false;
    }
    return true;
}

void UploadManager::setAllowed(bool allowed)
{
    auto dest = makeDestination(editingSettings());
    const QStringList hosts = dest->hosts();
    if (hosts.isEmpty())
        return;
    QSettings store;
    for (const QString &host : hosts)
        store.setValue(allowedGroup + host, allowed);
    emit destinationChanged();
}

bool UploadManager::hostAllowed(const QString &host) const
{
    if (host.trimmed().isEmpty())
        return false;
    return QSettings().value(allowedGroup + host.trimmed(), false).toBool();
}

void UploadManager::setHostAllowed(const QString &host, bool allowed)
{
    if (host.trimmed().isEmpty())
        return;
    QSettings().setValue(allowedGroup + host.trimmed(), allowed);
    emit destinationChanged();
}

QString UploadManager::httpFileUrl() const
{
    return editingSettings().http.fileUrl;
}

void UploadManager::setHttpFileUrl(const QString &url)
{
    updateEditing([&](PackSettings &s) { s.http.fileUrl = url.trimmed(); });
}

QString UploadManager::httpAnnotationUrl() const
{
    return editingSettings().http.annotationUrl;
}

void UploadManager::setHttpAnnotationUrl(const QString &url)
{
    updateEditing([&](PackSettings &s) { s.http.annotationUrl = url.trimmed(); });
}

QString UploadManager::httpBody() const
{
    return editingSettings().http.body;
}

void UploadManager::setHttpBody(const QString &body)
{
    const QString next = body.trimmed().isEmpty()
                             ? QString::fromLatin1(UploadDestination::Body::jpeg)
                             : body.trimmed();
    updateEditing([&](PackSettings &s) { s.http.body = next; });
}

QString UploadManager::httpKeyHeader() const
{
    return editingSettings().http.keyHeader;
}

void UploadManager::setHttpKeyHeader(const QString &header)
{
    const QString next = header.trimmed().isEmpty() ? QStringLiteral("Authorization")
                                                    : header.trimmed();
    updateEditing([&](PackSettings &s) { s.http.keyHeader = next; });
}

QString UploadManager::httpApiKey() const
{
    return editingSettings().httpApiKey;
}

void UploadManager::setHttpApiKey(const QString &key)
{
    updateEditing([&](PackSettings &s) { s.httpApiKey = key.trimmed(); });
    // What was typed differs from what the referred key gives: it is this one's own, an emptied
    // field and the same key for another server too
    if (!m_editingPackId.isEmpty() && httpApiKey() != key.trimmed()) {
        QSettings().setValue(packGroup(m_editingPackId) + QStringLiteral("http/apiKey"), key.trimmed());
        emit destinationChanged();
    }
}

QString UploadManager::huggingFaceRepo() const
{
    return editingSettings().huggingFace.repo;
}

void UploadManager::setHuggingFaceRepo(const QString &repo)
{
    updateEditing([&](PackSettings &s) { s.huggingFace.repo = repo.trimmed(); });
}

QString UploadManager::huggingFaceToken() const
{
    return editingSettings().huggingFaceToken;
}

void UploadManager::setHuggingFaceToken(const QString &token)
{
    updateEditing([&](PackSettings &s) { s.huggingFaceToken = token.trimmed(); });
}

QString UploadManager::roboflowDataset() const
{
    return editingSettings().roboflow.dataset;
}

void UploadManager::setRoboflowDataset(const QString &dataset)
{
    updateEditing([&](PackSettings &s) { s.roboflow.dataset = dataset.trimmed(); });
}

QString UploadManager::roboflowSplit() const
{
    return editingSettings().roboflow.split;
}

void UploadManager::setRoboflowSplit(const QString &split)
{
    const QString next = normalizeSplit(split);
    updateEditing([&](PackSettings &s) { s.roboflow.split = next; });
}

QString UploadManager::roboflowApiKey() const
{
    return editingSettings().roboflowApiKey;
}

void UploadManager::setRoboflowApiKey(const QString &key)
{
    updateEditing([&](PackSettings &s) { s.roboflowApiKey = key.trimmed(); });
}

bool UploadManager::gcpSendNeedsRegistrationForPack(const QString &packId, const QString &userName) const
{
    return cannotSendReasonForSettings(loadPackSettings(ownerOf(packId)), userName)
           == UploadDestination::CannotSendReason::NeedsRegistration;
}

bool UploadManager::gcpSendNeedsRegistrationForOwners(const QVariantList &annotationPackIds,
                                                      const QVariantMap &destinationOwnerByPackId,
                                                      const QString &userName) const
{
    for (const QVariant &id : annotationPackIds) {
        const QString annotationPackId = id.toString();
        const QString owner = resolveUploadPackId(
            annotationPackId,
            UploadDestination::ownerPackIdFromDestinationChoice(
                destinationOwnerByPackId.value(annotationPackId)));
        if (!owner.isEmpty() && gcpSendNeedsRegistrationForPack(owner, userName))
            return true;
    }
    return false;
}

QString UploadManager::destinationIdForPack(const QString &packId) const
{
    const QString owner = ownerOf(packId);
    if (owner.isEmpty())
        return QString::fromLatin1(UploadDestination::noneId);
    return loadPackSettings(owner).destinationId;
}

void UploadManager::setDestinationIdForPack(const QString &packId, const QString &id)
{
    const QString owner = ownerOf(packId);
    if (owner.isEmpty())
        return;
    const QString next = normalizeDestinationId(id);
    PackSettings settings = loadPackSettings(owner);
    if (settings.destinationId == next && packHasOwnSettings(owner))
        return;
    settings.destinationId = next;
    savePackSettings(owner, settings);
    emit destinationChanged();
}

QString UploadManager::labelForPackSettings(const PackSettings &settings) const
{
    if (settings.destinationId.isEmpty()
        || settings.destinationId == QLatin1String(UploadDestination::noneId)) {
        return tr("not set up");
    }
    if (settings.destinationId == QLatin1String(UploadDestination::roboflowDatasetId)) {
        if (settings.roboflow.dataset.isEmpty())
            return tr("not set up");
        return QStringLiteral("Roboflow: %1").arg(settings.roboflow.dataset);
    }
    if (settings.destinationId == QLatin1String(UploadDestination::huggingFaceDatasetId)) {
        if (settings.huggingFace.repo.isEmpty())
            return tr("not set up");
        return QStringLiteral("Hugging Face: %1").arg(settings.huggingFace.repo);
    }
    if (settings.destinationId == QLatin1String(UploadDestination::httpId)) {
        const QString host = QUrl(settings.http.fileUrl).host();
        return host.isEmpty() ? tr("not set up")
                              : tr("Own server: %1").arg(host);
    }
    if (settings.destinationId == QLatin1String(UploadDestination::gcpId))
        return translatedName(settings.destinationId, QStringLiteral("GCP"));
    return translatedName(settings.destinationId, settings.destinationId);
}

QString UploadManager::identityForPackSettings(const PackSettings &settings) const
{
    if (settings.destinationId == QLatin1String(UploadDestination::roboflowDatasetId)) {
        return UploadDestination::destinationIdentity(
            settings.destinationId, settings.roboflow.dataset, settings.roboflow.split, QString(),
            settings.roboflowApiKey);
    }
    if (settings.destinationId == QLatin1String(UploadDestination::huggingFaceDatasetId)) {
        return UploadDestination::destinationIdentity(settings.destinationId, settings.huggingFace.repo,
                                                      QString(), QString(), settings.huggingFaceToken);
    }
    if (settings.destinationId == QLatin1String(UploadDestination::httpId)) {
        return UploadDestination::destinationIdentity(
            settings.destinationId, settings.http.fileUrl, settings.http.annotationUrl,
            settings.http.body, settings.httpApiKey);
    }
    return UploadDestination::destinationIdentity(settings.destinationId, QString());
}

QString UploadManager::resolveUploadPackId(const QString &annotationPackId,
                                           const QString &overrideOwnerPackId) const
{
    return UploadDestination::resolveUploadPackId(
        annotationPackId, overrideOwnerPackId,
        [this](const QString &id) { return packUploadSetUp(id); });
}

QVariantList UploadManager::destinationChoicesForPack(const QString &packId, int photoCount,
                                                      const QStringList &installedPackIds,
                                                      const QVariantMap &packNames,
                                                      const QString &bundledPackId) const
{
    const PackSettings ownSettings = loadPackSettings(ownerOf(packId));
    const bool setUp = packUploadSetUp(packId);
    QList<UploadDestination::DestinationChoice> others;
    for (const QString &otherId : installedPackIds) {
        // In a project of one's own, its settings are the only place to send to
        if (!m_projectKey.isEmpty() || otherId.isEmpty() || otherId == packId || !packUploadSetUp(otherId))
            continue;
        const PackSettings settings = loadPackSettings(otherId);
        UploadDestination::DestinationChoice choice;
        choice.ownerPackId = otherId;
        choice.ownerPackName = packNames.value(otherId, otherId).toString();
        choice.destinationId = settings.destinationId;
        choice.label = labelForPackSettings(settings);
        choice.identity = identityForPackSettings(settings);
        choice.photoSize = settings.photoSize;
        choice.imageQuality = settings.imageQuality;
        if (settings.destinationId == QLatin1String(UploadDestination::roboflowDatasetId))
            choice.roboflowSplit = settings.roboflow.split;
        others.append(choice);
    }
    const QString ownSplit =
        ownSettings.destinationId == QLatin1String(UploadDestination::roboflowDatasetId)
            ? ownSettings.roboflow.split
            : QString();
    const auto choices = UploadDestination::buildSendDestinationChoices(
        packId, photoCount, setUp, ownSettings.destinationId,
        setUp ? labelForPackSettings(ownSettings) : tr("not set up"),
        setUp ? identityForPackSettings(ownSettings) : QString(), others, bundledPackId,
        ownSettings.photoSize, ownSettings.imageQuality,
        packNames.value(packId, packId).toString(), ownSplit);
    QVariantList out;
    for (const UploadDestination::DestinationChoice &choice : choices) {
        out.append(QVariantMap{{QStringLiteral("ownerPackId"), choice.ownerPackId},
                               {QStringLiteral("destinationId"), choice.destinationId},
                               {QStringLiteral("label"), choice.label},
                               {QStringLiteral("identity"), choice.identity},
                               {QStringLiteral("text"), choice.text},
                               {QStringLiteral("shortText"), choice.shortText},
                               {QStringLiteral("detailText"), choice.detailText},
                               {QStringLiteral("photoSize"), choice.photoSize},
                               {QStringLiteral("imageQuality"), choice.imageQuality}});
    }
    return out;
}

bool UploadManager::packUploadSetUp(const QString &packId) const
{
    const PackSettings settings = loadPackSettings(ownerOf(packId));
    if (settings.destinationId.isEmpty()
        || settings.destinationId == QLatin1String(UploadDestination::noneId)) {
        return false;
    }
    const auto dest = makeDestination(settings);
    return dest && dest->isConfigured();
}

QString UploadManager::packDestinationLabel(const QString &packId) const
{
    if (!packUploadSetUp(packId))
        return tr("not set up");
    return labelForPackSettings(loadPackSettings(ownerOf(packId)));
}

QVariantMap UploadManager::cannotSendPackStatus(const QString &packId, const QString &userName) const
{
    QString text;
    const auto code = cannotSendReasonForSettings(loadPackSettings(ownerOf(packId)), userName, &text);
    QString codeName = QStringLiteral("Ok");
    switch (code) {
    case UploadDestination::CannotSendReason::NotSetUp:
        codeName = QStringLiteral("NotSetUp");
        break;
    case UploadDestination::CannotSendReason::NoConsent:
        codeName = QStringLiteral("NoConsent");
        break;
    case UploadDestination::CannotSendReason::NeedsRegistration:
        codeName = QStringLiteral("NeedsRegistration");
        break;
    case UploadDestination::CannotSendReason::Configuration:
        codeName = QStringLiteral("Configuration");
        break;
    case UploadDestination::CannotSendReason::Ok:
        break;
    }
    return QVariantMap{{QStringLiteral("code"), codeName}, {QStringLiteral("text"), text}};
}

UploadManager::PackSettings UploadManager::packSettingsSnapshot(const QString &packId) const
{
    return loadPackSettings(ownerOf(packId));
}

std::shared_ptr<UploadDestination::Interface>
UploadManager::sharedDestinationFromSettings(const PackSettings &settings) const
{
    auto dest = makeDestination(settings);
    if (!dest)
        return {};
    return std::shared_ptr<UploadDestination::Interface>(std::move(dest));
}

UploadDestination::CannotSendReason
UploadManager::cannotSendReasonForSettings(const PackSettings &settings, const QString &userName,
                                           QString *text,
                                           UploadDestination::Interface *destination) const
{
    const auto set = [text](UploadDestination::CannotSendReason code, const QString &msg) {
        if (text)
            *text = msg;
        return code;
    };
    if (settings.destinationId.isEmpty()
        || settings.destinationId == QLatin1String(UploadDestination::noneId)
        || !UploadDestination::isAllowedByBrand(settings.destinationId)) {
        return set(UploadDestination::CannotSendReason::NotSetUp,
                   tr("Upload not set up for this model. Choose a destination in Settings."));
    }
    std::unique_ptr<UploadDestination::Interface> owned;
    UploadDestination::Interface *dest = destination;
    if (!dest) {
        owned = makeDestination(settings);
        dest = owned.get();
    }
    // needsAccount() is GCP-only; empty userName means NeedsRegistration (no second gcpId check).
    if (dest && dest->needsAccount() && userName.trimmed().isEmpty()) {
        // Plain text: fatalUploadMessage prefixes the destination/pack name once.
        return set(UploadDestination::CannotSendReason::NeedsRegistration,
                   tr("Register with email and invite before sending."));
    }
    if (!dest || !dest->isConfigured()) {
        // HTTP without a photo URL and Roboflow without a dataset are NotSetUp (banner names
        // the pack). A known destination that this build cannot configure stays Configuration.
        if (settings.destinationId == QLatin1String(UploadDestination::httpId)) {
            return set(UploadDestination::CannotSendReason::NotSetUp,
                       tr("Enter an https photo address for the HTTP destination in Settings."));
        }
        if (settings.destinationId == QLatin1String(UploadDestination::roboflowDatasetId)) {
            return set(UploadDestination::CannotSendReason::NotSetUp,
                       tr("Enter the Roboflow dataset name and API key in Settings."));
        }
        if (settings.destinationId == QLatin1String(UploadDestination::huggingFaceDatasetId)) {
            return set(UploadDestination::CannotSendReason::NotSetUp,
                       tr("Enter the Hugging Face dataset (as name/dataset) and token in Settings."));
        }
        return set(UploadDestination::CannotSendReason::Configuration,
                   tr("The upload destination \"%1\" is not configured on this build.")
                       .arg(translatedName(settings.destinationId, settings.destinationId)));
    }
    for (const QString &host : dest->hosts()) {
        if (!hostAllowed(host)) {
            return set(UploadDestination::CannotSendReason::NoConsent,
                       tr("Agree in Settings to send photos to %1.").arg(host));
        }
    }
    return set(UploadDestination::CannotSendReason::Ok, {});
}

QString UploadManager::destinationLabelForSettings(const PackSettings &settings) const
{
    return labelForPackSettings(settings);
}

QVariantList UploadManager::packSendRowsFromPhotos(const QVariantList &photos,
                                                    const QVariantMap &packNames,
                                                    const QString &activePackId,
                                                    const QStringList &installedPackIds,
                                                    const QString &bundledPackId) const
{
    QList<UploadDestination::PackSendPhoto> list;
    list.reserve(photos.size());
    for (const QVariant &item : photos) {
        const QVariantMap map = item.toMap();
        UploadDestination::PackSendPhoto photo;
        photo.fileName = map.value(QStringLiteral("fileName")).toString();
        photo.fileHash = map.value(QStringLiteral("fileHash")).toString();
        photo.packId = map.value(QStringLiteral("packId")).toString();
        list.append(photo);
    }
    const auto rows = UploadDestination::buildPackSendRows(
        list,
        [this](const QString &packId) { return destinationIdForPack(packId); },
        [this](const QString &packId) { return packDestinationLabel(packId); },
        [this](const QString &packId) { return packUploadSetUp(packId); },
        [&packNames](const QString &packId) {
            return packNames.value(packId, packId).toString();
        },
        activePackId);
    // Installed packs for the override dropdown; fall back to packs that appear in the queue.
    QStringList installed = installedPackIds;
    if (installed.isEmpty()) {
        for (const UploadDestination::PackSendRow &row : rows) {
            if (!installed.contains(row.packId))
                installed.append(row.packId);
        }
    }
    QVariantMap names = packNames;
    for (const QString &id : installed) {
        if (!names.contains(id))
            names.insert(id, id);
    }
    QVariantList out;
    for (const UploadDestination::PackSendRow &row : rows) {
        const QVariantList choices =
            destinationChoicesForPack(row.packId, row.photoCount, installed, names, bundledPackId);
        const PackSettings sourceSettings = loadPackSettings(ownerOf(row.packId));
        const bool ownOffered =
            row.setUp
            && !(UploadDestination::packPhotosDroppedByBundledOnlyDestination(row.packId,
                                                                              bundledPackId)
                 && UploadDestination::restrictsUploadToBundledPack(row.destinationId));
        // Tick when the pack's own destination is offered and consented (or only needs
        // registration). NoConsent / NotSetUp / Configuration stay unticked.
        bool tick = false;
        if (row.checked && ownOffered) {
            const auto code = cannotSendReasonForSettings(sourceSettings, QString());
            tick = code == UploadDestination::CannotSendReason::Ok
                   || code == UploadDestination::CannotSendReason::NeedsRegistration;
        }
        out.append(QVariantMap{{QStringLiteral("packId"), row.packId},
                               {QStringLiteral("packName"), row.packName},
                               {QStringLiteral("photoCount"), row.photoCount},
                               {QStringLiteral("destinationId"), row.destinationId},
                               {QStringLiteral("destinationLabel"), row.destinationLabel},
                               {QStringLiteral("setUp"), row.setUp},
                               {QStringLiteral("checked"), tick},
                               {QStringLiteral("destinationChoices"), choices},
                               {QStringLiteral("defaultOwnerPackId"),
                                ownOffered ? row.packId : QString()},
                               {QStringLiteral("defaultPhotoSize"), sourceSettings.photoSize},
                               {QStringLiteral("defaultImageQuality"),
                                sourceSettings.imageQuality}});
    }
    return out;
}

QVariantList UploadManager::filterPhotosForCheckedPacks(
    const QVariantList &photos, const QStringList &checkedPackIds,
    const QVariantMap &destinationOwnerByPackId) const
{
    QList<UploadDestination::PackSendPhoto> list;
    for (const QVariant &item : photos) {
        const QVariantMap map = item.toMap();
        UploadDestination::PackSendPhoto photo;
        photo.fileName = map.value(QStringLiteral("fileName")).toString();
        photo.fileHash = map.value(QStringLiteral("fileHash")).toString();
        photo.packId = map.value(QStringLiteral("packId")).toString();
        list.append(photo);
    }
    const QSet<QString> checked(checkedPackIds.begin(), checkedPackIds.end());
    // Empty map: set-up-only (legacy / no sheet). Non-empty map: empty owner values mean skip.
    const bool hasOwnerMap = !destinationOwnerByPackId.isEmpty();
    const auto kept = UploadDestination::filterPhotosForSend(
        list, checked, [this, &destinationOwnerByPackId, hasOwnerMap](const QString &packId) {
            if (!hasOwnerMap)
                return packUploadSetUp(packId);
            return !resolveUploadPackId(
                        packId,
                        UploadDestination::ownerPackIdFromDestinationChoice(
                            destinationOwnerByPackId.value(packId)))
                        .isEmpty();
        });
    QVariantList out;
    for (const UploadDestination::PackSendPhoto &photo : kept) {
        out.append(QVariantMap{{QStringLiteral("fileName"), photo.fileName},
                               {QStringLiteral("fileHash"), photo.fileHash},
                               {QStringLiteral("packId"), photo.packId}});
    }
    return out;
}

QString UploadManager::nextSendRowStatus(const QString &current, bool photoAnswer, bool success) const
{
    return UploadDestination::nextSendRowStatus(current, photoAnswer, success);
}

bool UploadManager::isPublishableRoboflowKey(const QString &apiKey) const
{
    return UploadDestination::isPublishableRoboflowKey(apiKey);
}
