#include "packmanager.h"

#include "brand.h"
#include "cloudwizard.h"
#include "detectorconfig.h"
#include "onnxdetector.h"
#include "packlibrary.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QSettings>

#include "cloudrecognizer.h"
#include "uploaddestination.h"
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <QtConcurrent>
#include <QtDebug>

#include <algorithm>

namespace {

const QString activeKey = QStringLiteral("modelPack/active");
// Per-pack keys live in their own group, apart from the legacy host-named keys, so a pack id that
// looks like a host name can never pick up another service's key
const QString apiKeyGroup = QStringLiteral("cloud/packApiKey/");
const QString legacyApiKeyGroupName = QStringLiteral("cloud/apiKey");
const QString cloudAllowedGroup = QStringLiteral("cloud/allowed/");
const QString learnedNamesGroup = QStringLiteral("cloud/classNames/");

constexpr qint64 copyChunkBytes = qint64(1) << 20;

// Zip import needs a seekable local file, which a content:// URI is not, so the zip is
// copied into the cache first.
bool copyToCache(const QString &source, const QString &target, QString *error)
{
    QFile in(source);
    QFile out(target);
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (!in.open(QIODevice::ReadOnly)) {
        *error = in.errorString();
        return false;
    }
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = out.errorString();
        return false;
    }
    while (!in.atEnd()) {
        const QByteArray chunk = in.read(copyChunkBytes);
        if (chunk.isEmpty() || out.write(chunk) != chunk.size()) {
            *error = chunk.isEmpty() ? in.errorString() : out.errorString();
            return false;
        }
    }
    return true;
}

}

PackManager::PackManager(QObject *parent)
    : QObject(parent)
{
    PackLibrary::recoverInterruptedImports(installDir());
    reload();
    migrateHostScopedApiKeys();
    const QString saved = QSettings().value(activeKey).toString();
    apply(pack(saved) ? saved : (m_packs.isEmpty() ? QString() : PackLibrary::keyOf(m_packs.first())));
}

QString PackManager::installDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/packs");
}

void PackManager::reload()
{
    QStringList errors;
    m_packs = PackLibrary::list(ModelPack::defaultDir(), installDir(), &errors);
    for (const QString &error : errors)
        qWarning() << "Model pack:" << error;
    // list() puts the bundled pack first, if it loads
    m_bundledId = (!m_packs.isEmpty() && m_packs.first().dir == ModelPack::defaultDir())
                      ? PackLibrary::keyOf(m_packs.first())
                      : QString();
    emit packsChanged();
}

std::optional<ModelPack> PackManager::pack(const QString &id) const
{
    for (const ModelPack &p : m_packs) {
        if (!id.isEmpty() && PackLibrary::keyOf(p) == id)
            return p;
    }
    return std::nullopt;
}

QVariantList PackManager::packs() const
{
    QVariantList list;
    for (const ModelPack &p : m_packs) {
        const QString id = PackLibrary::keyOf(p);
        list.append(QVariantMap{{"id", id}, {"name", p.name.isEmpty() ? id : p.name},
                                {"version", p.version}, {"bundled", id == m_bundledId}});
    }
    return list;
}

QStringList PackManager::packIds() const
{
    QStringList ids;
    ids.reserve(m_packs.size());
    for (const ModelPack &p : m_packs)
        ids.append(PackLibrary::keyOf(p));
    return ids;
}

QVariantMap PackManager::active() const
{
    return packInfo(m_activeId);
}

QVariantMap PackManager::packInfo(const QString &id) const
{
    const auto p = pack(id);
    if (!p)
        return {};
    QVariantMap map = p->toVariantMap();
    map.insert(QStringLiteral("id"), id);
    return map;
}

void PackManager::apply(const QString &id)
{
    const auto p = pack(id);
    m_activeId = p ? id : QString();
    // Also when the id is unchanged: a re-installed pack must be loaded again. Loaded in the
    // background, so the first photo does not wait for it.
    OnnxDetector::setPackDir(p ? p->dir : QString());
    if (p && p->cloud) // no model on the device: free the previous pack's
        QThreadPool::globalInstance()->start([] { OnnxDetector::release(); });
    else
        QThreadPool::globalInstance()->start([] { OnnxDetector::preload(); });
    emit activeChanged();
}

bool PackManager::activate(const QString &id)
{
    if (!pack(id))
        return false;
    QSettings().setValue(activeKey, id);
    if (id != m_activeId)
        apply(id);
    return true;
}

void PackManager::importZip(const QString &url)
{
    if (m_importing)
        return;
    m_importing = true;
    emit importingChanged();

    const QUrl parsed(url);
    const QString source = parsed.isLocalFile() ? parsed.toLocalFile() : url;
    const QString cached = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                           + QStringLiteral("/pack-import.zip");
    const QString dir = installDir();
    const QStringList reserved = m_bundledId.isEmpty() ? QStringList() : QStringList{m_bundledId};

    auto *watcher = new QFutureWatcher<QPair<QString, QString>>(this);
    connect(watcher, &QFutureWatcher<QPair<QString, QString>>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        const auto [id, error] = watcher->result();
        m_importing = false;
        emit importingChanged();
        if (id.isEmpty()) {
            qWarning() << "Model pack import:" << error;
            emit importFinished(false, tr("Cannot add the model: %1").arg(error));
            return;
        }
        forgetCloudSettings(id); // a replaced pack may name another server or other classes
        reload();
        emit cloudSettingsChanged();
        emit classNamesChanged(id);
        QSettings().setValue(activeKey, id);
        apply(id);
        emit packAdded(id);
        const auto p = pack(id);
        emit importFinished(true, tr("Model \"%1\" added").arg(p && !p->name.isEmpty() ? p->name : id));
    });
    watcher->setFuture(QtConcurrent::run([source, cached, dir, reserved]() -> QPair<QString, QString> {
        QString error;
        if (!copyToCache(source, cached, &error)) {
            QFile::remove(cached);
            return {QString(), QStringLiteral("cannot read the file: %1").arg(error)};
        }
        const auto id = PackLibrary::installZip(cached, dir, reserved, &error);
        QFile::remove(cached);
        return {id.value_or(QString()), error};
    }));
}

namespace {

CloudWizard::Answers wizardAnswers(const QVariantMap &answers)
{
    CloudWizard::Answers out;
    out.service = answers.value(QStringLiteral("service")).toString();
    out.name = answers.value(QStringLiteral("name")).toString();
    out.model = answers.value(QStringLiteral("model")).toString();
    out.url = answers.value(QStringLiteral("url")).toString();
    out.body = answers.value(QStringLiteral("body")).toString();
    out.keyHeader = answers.value(QStringLiteral("keyHeader")).toString();
    out.responseList = answers.value(QStringLiteral("responseList")).toString();
    out.classNames = answers.value(QStringLiteral("classNames")).toString();
    return out;
}

}

QVariantMap PackManager::checkCloudAnswers(const QVariantMap &answers) const
{
    QString error;
    const auto manifest = CloudWizard::buildManifest(wizardAnswers(answers), {}, &error);
    QString host;
    if (manifest) {
        const auto cloud = CloudModel::fromManifest(manifest->value(QStringLiteral("cloud")).toObject(), &error);
        if (cloud)
            host = cloud->host();
    }
    return {{QStringLiteral("error"), error}, {QStringLiteral("host"), host}};
}

QString PackManager::createCloudPack(const QVariantMap &answers)
{
    if (m_importing)
        return tr("Wait until the model being added is ready");
    // Ids of the listed packs, and the folders on disk (a pack that failed to load still holds its folder)
    QStringList taken = QDir(installDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const ModelPack &p : m_packs)
        taken.append(PackLibrary::keyOf(p));
    QString error;
    const auto manifest = CloudWizard::buildManifest(wizardAnswers(answers), taken, &error);
    if (!manifest)
        return error;
    const QStringList reserved = m_bundledId.isEmpty() ? QStringList() : QStringList{m_bundledId};
    const auto id = PackLibrary::installManifest(*manifest, installDir(), reserved, &error);
    if (!id) {
        qWarning() << "Cloud pack:" << error;
        return tr("Cannot add the model: %1").arg(error);
    }
    forgetCloudSettings(*id);
    reload();
    // Key and consent are per pack; forgetCloudSettings cleared any previous values for this id
    if (!answers.value(QStringLiteral("apiKey")).toString().trimmed().isEmpty())
        setApiKey(*id, answers.value(QStringLiteral("apiKey")).toString());
    allowCloud(*id, answers.value(QStringLiteral("allowed")).toBool());
    emit cloudSettingsChanged();
    emit classNamesChanged(*id);
    QSettings().setValue(activeKey, *id);
    apply(*id);
    emit packAdded(*id);
    return QString();
}

void PackManager::testCloudPack(const QVariantMap &answers, const QString &photoUrl)
{
    if (m_testing) {
        emit cloudTestFinished(false, tr("A photo is already being tried"));
        return;
    }
    if (!Brand::cloudPacks()) {
        emit cloudTestFinished(false, tr("This app recognises only on the device"));
        return;
    }
    QString error;
    const auto manifest = CloudWizard::buildManifest(wizardAnswers(answers), {}, &error);
    if (!manifest) {
        emit cloudTestFinished(false, error);
        return;
    }
    if (!answers.value(QStringLiteral("allowed")).toBool()) {
        emit cloudTestFinished(false, tr("Agree to send photos to the server first"));
        return;
    }
    auto cloud = CloudModel::fromManifest(manifest->value(QStringLiteral("cloud")).toObject(), &error);
    if (!cloud) {
        emit cloudTestFinished(false, error);
        return;
    }
    ModelPack testPack;
    testPack.id = manifest->value(QStringLiteral("id")).toString();
    testPack.name = manifest->value(QStringLiteral("name")).toString();
    testPack.cloud = cloud;

    m_testing = true;
    const QUrl parsed(photoUrl);
    const QString source = parsed.isLocalFile() ? parsed.toLocalFile() : photoUrl;
    const QString cached = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                           + QStringLiteral("/cloud-test-photo");
    const QString apiKey = answers.value(QStringLiteral("apiKey")).toString().trimmed();

    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(watcher, &QFutureWatcher<QPair<bool, QString>>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        m_testing = false;
        const auto [ok, message] = watcher->result();
        emit cloudTestFinished(ok, message);
    });
    watcher->setFuture(QtConcurrent::run([source, cached, testPack, apiKey]() -> QPair<bool, QString> {
        QString copyError;
        if (!copyToCache(source, cached, &copyError)) {
            QFile::remove(cached);
            return {false, PackManager::tr("Cannot read the photo: %1").arg(copyError)};
        }
        const QImage image = UploadDestination::readImageUpright(cached);
        QFile::remove(cached);
        if (image.isNull())
            return {false, PackManager::tr("This file is not a photo the app can open")};
        const CloudRecognizer::Result result = CloudRecognizer::recognize(image, testPack, apiKey, [] { return true; });
        if (!result.error.isEmpty())
            return {false, result.error};
        if (result.predictions.isEmpty())
            return {true, PackManager::tr("The server answered, and found nothing in this photo")};
        QStringList names;
        for (const QVariantMap &box : result.predictions) {
            const int classId = box.value(QStringLiteral("class")).toInt();
            names.append(result.classNames.value(classId, PackManager::tr("class %1").arg(classId)));
        }
        names.removeDuplicates();
        return {true, PackManager::tr("Found %n object(s): %1", nullptr, int(result.predictions.size())).arg(names.join(QStringLiteral(", ")))};
    }));
}

QString PackManager::removePack(const QString &id)
{
    if (id == m_bundledId || !pack(id))
        return tr("This model cannot be deleted");
    if (m_importing)
        return tr("Wait until the model being added is ready");
    QString error;
    if (!PackLibrary::remove(installDir(), id, &error)) {
        qWarning() << "Model pack:" << error;
        return tr("Cannot delete the model: %1").arg(error);
    }
    forgetCloudSettings(id);
    reload();
    emit cloudSettingsChanged();
    emit classNamesChanged(id);
    if (id == m_activeId) {
        const QString next = m_packs.isEmpty() ? QString() : PackLibrary::keyOf(m_packs.first());
        QSettings().setValue(activeKey, next);
        apply(next);
    }
    return QString();
}

QVariantMap PackManager::labelNames(const QString &id) const
{
    QVariantMap names;
    QSettings settings;
    settings.beginGroup(learnedNamesGroup + id);
    for (const QString &classId : settings.childKeys()) {
        // A number is not a name: older versions kept "9 = 16" for a class the server calls "16"
        const QString learned = settings.value(classId).toString();
        const bool isNumber = !learned.isEmpty()
                              && std::all_of(learned.cbegin(), learned.cend(), [](QChar c) { return c.isDigit(); });
        if (!isNumber)
            names.insert(classId, learned);
    }
    settings.endGroup();
    // The pack's own labels win over names learned from its server
    if (const auto p = pack(id)) {
        for (auto it = p->labels.cbegin(); it != p->labels.cend(); ++it)
            names.insert(QString::number(it.key()), it->name);
    }
    return names;
}

QString PackManager::classNamesText(const QString &id) const
{
    // Only the pack's own labels: the text is the advanced way to write them; the class list in
    // Edit pack (classList) shows the names the server gave as well.
    const auto p = pack(id);
    if (!p || p->labels.isEmpty())
        return QString();
    QList<int> ids = p->labels.keys();
    std::sort(ids.begin(), ids.end());
    QStringList lines;
    lines.reserve(ids.size());
    for (int classId : ids)
        lines.append(QStringLiteral("%1 = %2").arg(classId).arg(p->labels.value(classId).name));
    return lines.join(QLatin1Char('\n'));
}

namespace {

// The names a cloud server gave to the pack's classes (a number is not a name, see labelNames)
// seen: every class the server has returned, also one it names only by its number
QHash<int, QString> serverNames(const QString &id, QSet<int> *seen = nullptr)
{
    QHash<int, QString> names;
    QSettings settings;
    settings.beginGroup(learnedNamesGroup + id);
    for (const QString &key : settings.childKeys()) {
        bool ok = false;
        const int classId = key.toInt(&ok);
        if (!ok)
            continue;
        if (seen)
            seen->insert(classId);
        const QString name = settings.value(key).toString();
        const bool isNumber = !name.isEmpty()
                              && std::all_of(name.cbegin(), name.cend(), [](QChar c) { return c.isDigit(); });
        if (!name.isEmpty() && !isNumber)
            names.insert(classId, name);
    }
    return names;
}

}

QVariantList PackManager::classList(const QString &id) const
{
    const auto p = pack(id);
    if (!p)
        return {};
    QSet<int> ids;
    const QHash<int, QString> original = serverNames(id, &ids);
    for (auto it = p->labels.cbegin(); it != p->labels.cend(); ++it)
        ids.insert(it.key());
    QList<int> sorted(ids.cbegin(), ids.cend());
    std::sort(sorted.begin(), sorted.end());

    QVariantList list;
    for (int classId : sorted) {
        const ModelPack::Label label = p->labels.value(classId);
        const QString server = original.value(classId);
        list.append(QVariantMap{
            {QStringLiteral("classId"), classId},
            {QStringLiteral("original"), server},
            {QStringLiteral("alias"), label.name},
            {QStringLiteral("description"), label.description},
            {QStringLiteral("infoUrl"), label.infoUrl},
            // what a box shows for this class
            {QStringLiteral("display"), !label.name.isEmpty() ? label.name
                                         : !server.isEmpty() ? server
                                                             : QStringLiteral("#%1").arg(classId)}});
    }
    return list;
}

void PackManager::forgetClass(const QString &id, int classId)
{
    if (id.isEmpty() || !pack(id))
        return;
    QSettings().remove(learnedNamesGroup + id + QLatin1Char('/') + QString::number(classId));
    // The alias, description and link of the class go too; this also reloads and tells the views
    if (id != m_bundledId && pack(id)->labels.contains(classId)) {
        setClassProperties(id, classId, QString(), QString(), QString());
        return;
    }
    emit classNamesChanged(id);
}

void PackManager::forgetServerClasses(const QString &id)
{
    if (id.isEmpty() || !pack(id))
        return;
    QSettings().remove(learnedNamesGroup + id);
    emit classNamesChanged(id);
}

QString PackManager::setClassProperties(const QString &id, int classId, const QString &alias,
                                        const QString &description, const QString &infoUrl)
{
    if (id.isEmpty() || id == m_bundledId || !pack(id))
        return tr("That model cannot be edited");
    if (classId < 0 || classId >= DetectorConfig::maxClassIndex)
        return tr("The class number must be below %1").arg(DetectorConfig::maxClassIndex);
    const QString name = alias.trimmed();
    const QString about = description.trimmed();
    const QString link = infoUrl.trimmed();

    QJsonObject labels;
    const auto previous = pack(id);
    for (auto it = previous->labels.cbegin(); it != previous->labels.cend(); ++it) {
        if (it.key() == classId)
            continue;
        QJsonObject entry{{QStringLiteral("name"), it->name}};
        if (!it->description.isEmpty())
            entry.insert(QStringLiteral("description"), it->description);
        if (!it->infoUrl.isEmpty())
            entry.insert(QStringLiteral("infoUrl"), it->infoUrl);
        labels.insert(QString::number(it.key()), entry);
    }
    // Nothing set: the class goes back to the name the server gave it
    if (!name.isEmpty() || !about.isEmpty() || !link.isEmpty()) {
        // A description or a link without an alias keeps the name the box shows now
        const QString shown = !name.isEmpty() ? name : serverNames(id).value(classId, QString::number(classId));
        QJsonObject entry{{QStringLiteral("name"), shown}};
        if (!about.isEmpty())
            entry.insert(QStringLiteral("description"), about);
        if (!link.isEmpty())
            entry.insert(QStringLiteral("infoUrl"), link);
        labels.insert(QString::number(classId), entry);
    }

    QString error;
    if (!PackLibrary::setLabels(installDir(), id, labels, &error))
        return tr("Cannot save the class: %1").arg(error);
    reload();
    emit classNamesChanged(id);
    if (id == m_activeId)
        apply(id);
    return QString();
}

QString PackManager::setClassNames(const QString &id, const QString &text)
{
    if (id.isEmpty() || id == m_bundledId || !pack(id))
        return tr("That model cannot be edited");
    QString parseError;
    const auto parsed = CloudWizard::parseClassNames(text, &parseError);
    if (!parsed)
        return parseError;

    // Keep description and infoUrl of a class whose id is still there; only the name changes
    QJsonObject labels;
    const auto previous = pack(id);
    for (auto it = parsed->constBegin(); it != parsed->constEnd(); ++it) {
        bool ok = false;
        const int classId = it.key().toInt(&ok);
        const QString name = it.value().toString();
        if (ok && previous->labels.contains(classId)
            && (!previous->labels.value(classId).description.isEmpty()
                || !previous->labels.value(classId).infoUrl.isEmpty())) {
            const ModelPack::Label &old = previous->labels.value(classId);
            QJsonObject entry{{QStringLiteral("name"), name}};
            if (!old.description.isEmpty())
                entry.insert(QStringLiteral("description"), old.description);
            if (!old.infoUrl.isEmpty())
                entry.insert(QStringLiteral("infoUrl"), old.infoUrl);
            labels.insert(it.key(), entry);
        } else {
            labels.insert(it.key(), name);
        }
    }

    QString error;
    if (!PackLibrary::setLabels(installDir(), id, labels, &error))
        return tr("Cannot save the class names: %1").arg(error);
    reload();
    emit classNamesChanged(id);
    if (id == m_activeId)
        apply(id); // reload the detector's copy of the pack's labels
    return QString();
}

namespace {

// A cloud pack's API key is kept for that pack alone, so another pack on the same host never
// reuses it silently.
QString apiKeySetting(const std::optional<ModelPack> &pack, const QString &id)
{
    if (!pack || !pack->cloud || id.isEmpty())
        return QString();
    return apiKeyGroup + id;
}

// Consent is for a pack and the host it sends to: a pack replaced by one with another host asks
// again
QString consentSetting(const std::optional<ModelPack> &pack, const QString &id)
{
    return pack && pack->cloud ? cloudAllowedGroup + id + QLatin1Char('@') + pack->cloud->host() : QString();
}

}

void PackManager::migrateHostScopedApiKeys()
{
    QSettings settings;
    settings.beginGroup(legacyApiKeyGroupName);
    const QStringList legacyKeys = settings.childKeys();
    QHash<QString, QString> legacy;
    for (const QString &key : legacyKeys)
        legacy.insert(key, settings.value(key).toString());
    settings.endGroup();
    if (legacy.isEmpty())
        return;

    // A generic "http" pack only ever used its own id@host key (one host can serve many tenants);
    // any other service used the key saved for its host
    for (const ModelPack &p : m_packs) {
        if (!p.cloud)
            continue;
        const QString id = PackLibrary::keyOf(p);
        const QString dest = apiKeyGroup + id;
        if (!settings.value(dest).toString().isEmpty())
            continue;
        const QString host = p.cloud->host();
        const QString value = p.cloud->service == QStringLiteral("http")
                                  ? legacy.value(id + QLatin1Char('@') + host)
                                  : legacy.value(host);
        if (!value.isEmpty())
            settings.setValue(dest, value);
    }
    settings.remove(legacyApiKeyGroupName);
}

void PackManager::forgetCloudSettings(const QString &id)
{
    QSettings settings;
    settings.remove(learnedNamesGroup + id);
    settings.remove(apiKeyGroup + id);
    settings.beginGroup(cloudAllowedGroup);
    for (const QString &key : settings.childKeys()) {
        if (key.startsWith(id + QLatin1Char('@')))
            settings.remove(key);
    }
    settings.endGroup();
}

QString PackManager::apiKey(const QString &id) const
{
    const QString setting = apiKeySetting(pack(id), id);
    return setting.isEmpty() ? QString() : QSettings().value(setting).toString();
}

void PackManager::setApiKey(const QString &id, const QString &key)
{
    const QString setting = apiKeySetting(pack(id), id);
    if (setting.isEmpty())
        return;
    QSettings().setValue(setting, key.trimmed());
    CloudRecognizer::forgetRefusedKeys(); // saving the key again means: try it again
    emit cloudSettingsChanged();
}

QString PackManager::cloudConsentKey(const QString &id) const
{
    return consentSetting(pack(id), id);
}

bool PackManager::cloudAllowed(const QString &id) const
{
    const QString setting = consentSetting(pack(id), id);
    return !setting.isEmpty() && QSettings().value(setting, false).toBool();
}

void PackManager::allowCloud(const QString &id, bool allowed)
{
    const QString setting = consentSetting(pack(id), id);
    if (setting.isEmpty())
        return;
    QSettings().setValue(setting, allowed);
    emit cloudSettingsChanged();
}

void PackManager::rememberClassNames(const QString &id, const QHash<int, QString> &names)
{
    QSettings settings;
    settings.beginGroup(learnedNamesGroup + id);
    bool changed = false;
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        const QString key = QString::number(it.key());
        if (settings.value(key).toString() != it.value()) {
            settings.setValue(key, it.value());
            changed = true;
        }
    }
    settings.endGroup();
    if (changed)
        emit classNamesChanged(id);
}
