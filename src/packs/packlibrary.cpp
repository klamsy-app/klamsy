#include "packlibrary.h"

#include "zipextract.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>

#include <algorithm>

namespace {

const QString manifestFile = QStringLiteral("manifest.json");

}

namespace PackLibrary {

QString keyOf(const ModelPack &pack)
{
    return pack.id.isEmpty() ? QString::fromLatin1(unnamedBundledId) : pack.id;
}

bool isValidId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}$"));
    return re.match(id).hasMatch();
}

QList<ModelPack> list(const QString &bundledDir, const QString &installDir, QStringList *errors)
{
    QList<ModelPack> packs;
    QString error;
    if (const auto bundled = ModelPack::load(bundledDir, &error))
        packs.append(*bundled);
    else if (errors && QFileInfo::exists(bundledDir + QLatin1Char('/') + manifestFile))
        errors->append(error);

    QList<ModelPack> installed;
    const QStringList names = QDir(installDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &name : names) {
        if (name.startsWith(QLatin1Char('.'))) // an unfinished import
            continue;
        auto pack = ModelPack::load(installDir + QLatin1Char('/') + name, &error);
        if (pack && pack->id != name) {
            error = QStringLiteral("%1/%2: the manifest id is \"%3\"").arg(installDir, name, pack->id);
            pack.reset();
        }
        if (pack)
            installed.append(*pack);
        else if (errors)
            errors->append(error);
    }
    std::stable_sort(installed.begin(), installed.end(), [](const ModelPack &a, const ModelPack &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return packs + installed;
}

// Checks the pack unpacked in staging and moves it to <installDir>/<id>/, replacing an installed pack
// with the same id. source names where the pack came from, for the messages.
static std::optional<QString> installStaged(QTemporaryDir &staging, const QString &installDir,
                                            const QStringList &reservedIds, const QString &source, QString *error)
{
    QString loadError;
    const auto pack = ModelPack::load(staging.path(), &loadError);
    if (!pack) {
        *error = QStringLiteral("the pack in %1 is not valid: %2").arg(source, loadError);
        return std::nullopt;
    }
    if (!pack->cloud && !QFileInfo(pack->modelPath).isFile()) {
        *error = QStringLiteral("%1 has no %2, which its manifest names as the model")
                     .arg(source, pack->modelPath.mid(staging.path().size() + 1));
        return std::nullopt;
    }
    if (!isValidId(pack->id)) {
        *error = QStringLiteral("the pack's manifest needs an \"id\" of letters, digits, '.', '_' or '-'");
        return std::nullopt;
    }
    if (reservedIds.contains(pack->id) || pack->id == QLatin1String(unnamedBundledId)) {
        *error = QStringLiteral("the pack id \"%1\" belongs to the built-in pack").arg(pack->id);
        return std::nullopt;
    }

    // Replace an installed pack with the same id: move it aside, move the new one in, then
    // delete the old one, so a failure leaves one of the two in place.
    const QString target = installDir + QLatin1Char('/') + pack->id;
    QString old;
    if (QFileInfo::exists(target)) {
        old = installDir + QStringLiteral("/.old-") + QFileInfo(staging.path()).fileName();
        if (!QDir().rename(target, old)) {
            *error = QStringLiteral("cannot replace the installed pack %1").arg(pack->id);
            return std::nullopt;
        }
    }
    if (!QDir().rename(staging.path(), target)) {
        if (!old.isEmpty())
            QDir().rename(old, target);
        *error = QStringLiteral("cannot move the pack into %1").arg(target);
        return std::nullopt;
    }
    staging.setAutoRemove(false);
    if (!old.isEmpty())
        QDir(old).removeRecursively();
    return pack->id;
}

std::optional<QString> installZip(const QString &zipPath, const QString &installDir,
                                  const QStringList &reservedIds, QString *error,
                                  const ZipExtract::Limits &limits)
{
    if (!QDir().mkpath(installDir)) {
        *error = QStringLiteral("cannot create %1").arg(installDir);
        return std::nullopt;
    }
    recoverInterruptedImports(installDir);

    QTemporaryDir staging(installDir + QStringLiteral("/.import-XXXXXX"));
    if (!staging.isValid()) {
        *error = QStringLiteral("cannot create a folder in %1: %2").arg(installDir, staging.errorString());
        return std::nullopt;
    }

    if (!ZipExtract::extractTo(zipPath, staging.path(), limits, error))
        return std::nullopt;

    return installStaged(staging, installDir, reservedIds, QStringLiteral("the zip"), error);
}

std::optional<QString> installManifest(const QJsonObject &manifest, const QString &installDir,
                                       const QStringList &reservedIds, QString *error)
{
    if (!QDir().mkpath(installDir)) {
        *error = QStringLiteral("cannot create %1").arg(installDir);
        return std::nullopt;
    }
    recoverInterruptedImports(installDir);

    QTemporaryDir staging(installDir + QStringLiteral("/.import-XXXXXX"));
    if (!staging.isValid()) {
        *error = QStringLiteral("cannot create a folder in %1: %2").arg(installDir, staging.errorString());
        return std::nullopt;
    }
    QFile out(staging.filePath(manifestFile));
    const QByteArray json = QJsonDocument(manifest).toJson();
    if (!out.open(QIODevice::WriteOnly) || out.write(json) != json.size() || !out.flush()) {
        *error = QStringLiteral("cannot write %1: %2").arg(out.fileName(), out.errorString());
        return std::nullopt;
    }
    out.close();
    return installStaged(staging, installDir, reservedIds, QStringLiteral("the manifest"), error);
}

namespace {

bool writeJsonFile(const QString &path, const QJsonObject &object, QString *error)
{
    QSaveFile out(path);
    const QByteArray json = QJsonDocument(object).toJson();
    if (!out.open(QIODevice::WriteOnly) || out.write(json) != json.size() || !out.commit()) {
        *error = QStringLiteral("cannot write %1: %2").arg(path, out.errorString());
        return false;
    }
    return true;
}

}

bool setLabels(const QString &installDir, const QString &id, const QJsonObject &labels, QString *error)
{
    if (!isValidId(id)) {
        *error = QStringLiteral("no installed pack \"%1\"").arg(id);
        return false;
    }
    const QString packDir = installDir + QLatin1Char('/') + id;
    const QString manifestPath = packDir + QLatin1Char('/') + manifestFile;
    QFile file(manifestPath);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("no installed pack \"%1\"").arg(id);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        *error = QStringLiteral("%1 is not a JSON object: %2").arg(manifestPath, parseError.errorString());
        return false;
    }
    QJsonObject json = doc.object();
    const QJsonValue existing = json.value(QStringLiteral("labels"));

    // Keep a copy so a labels object that ModelPack refuses can be put back
    QByteArray previousLabelsFile;
    QString labelsPath;
    bool wroteLabelsFile = false;
    bool wroteManifest = false;
    const QByteArray previousManifest = QJsonDocument(json).toJson();

    if (existing.isString()) {
        const QString name = existing.toString();
        if (!ZipExtract::isSafeRelativePath(name)) {
            *error = QStringLiteral("\"labels\" must name a file inside the pack");
            return false;
        }
        labelsPath = packDir + QLatin1Char('/') + name;
        // Closed before the write: Windows does not replace a file that is open
        {
            QFile old(labelsPath);
            if (old.open(QIODevice::ReadOnly))
                previousLabelsFile = old.readAll();
        }
        if (!writeJsonFile(labelsPath, labels, error))
            return false;
        wroteLabelsFile = true;
    } else {
        if (labels.isEmpty())
            json.remove(QStringLiteral("labels"));
        else
            json.insert(QStringLiteral("labels"), labels);
        if (!writeJsonFile(manifestPath, json, error))
            return false;
        wroteManifest = true;
    }

    QString loadError;
    if (!ModelPack::load(packDir, &loadError)) {
        if (wroteLabelsFile) {
            if (previousLabelsFile.isEmpty())
                QFile::remove(labelsPath);
            else {
                QSaveFile restore(labelsPath);
                if (restore.open(QIODevice::WriteOnly) && restore.write(previousLabelsFile) == previousLabelsFile.size())
                    restore.commit();
            }
        }
        if (wroteManifest) {
            QSaveFile restore(manifestPath);
            if (restore.open(QIODevice::WriteOnly) && restore.write(previousManifest) == previousManifest.size())
                restore.commit();
        }
        *error = QStringLiteral("the new class names are not valid: %1").arg(loadError);
        return false;
    }
    return true;
}

void recoverInterruptedImports(const QString &installDir)
{
    const QDir dir(installDir);
    for (const QString &name : dir.entryList({QStringLiteral(".import-*")}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot))
        QDir(dir.filePath(name)).removeRecursively();
    // A pack being replaced is moved to .old-* before the new one is moved in
    for (const QString &name : dir.entryList({QStringLiteral(".old-*")}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        QString error;
        const auto pack = ModelPack::load(dir.filePath(name), &error);
        const bool restore = pack && isValidId(pack->id) && !QFileInfo::exists(dir.filePath(pack->id));
        if (!restore || !QDir().rename(dir.filePath(name), dir.filePath(pack->id)))
            QDir(dir.filePath(name)).removeRecursively();
    }
}

bool remove(const QString &installDir, const QString &id, QString *error)
{
    QDir dir(installDir + QLatin1Char('/') + id);
    if (!isValidId(id) || !dir.exists()) {
        *error = QStringLiteral("no installed pack \"%1\"").arg(id);
        return false;
    }
    if (!dir.removeRecursively()) {
        *error = QStringLiteral("cannot delete %1").arg(dir.path());
        return false;
    }
    return true;
}

}
