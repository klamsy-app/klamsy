#include "modelpack.h"

#include "brand.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QUrl>

namespace {

// Names are shown in controls that may render rich text, so a pack cannot put markup in them
bool hasMarkup(const QString &text)
{
    return text.contains(QLatin1Char('<'));
}

bool readLabels(const QJsonObject &json, QHash<int, ModelPack::Label> *labels, QString *error)
{
    for (auto it = json.begin(); it != json.end(); ++it) {
        bool ok = false;
        const int id = it.key().toInt(&ok);
        if (!ok) {
            *error = QStringLiteral("label key \"%1\" is not a class id").arg(it.key());
            return false;
        }
        ModelPack::Label label;
        if (it.value().isString()) {
            label.name = it.value().toString();
        } else {
            const QJsonObject entry = it.value().toObject();
            label.name = entry.value(QStringLiteral("name")).toString();
            label.description = entry.value(QStringLiteral("description")).toString();
            label.infoUrl = entry.value(QStringLiteral("infoUrl")).toString();
        }
        if (label.name.isEmpty()) {
            *error = QStringLiteral("label %1 has no name").arg(id);
            return false;
        }
        if (hasMarkup(label.name) || hasMarkup(label.description)) {
            *error = QStringLiteral("label %1 must not contain '<'").arg(id);
            return false;
        }
        labels->insert(id, label);
    }
    return true;
}

bool isHttpUrl(const QString &url)
{
    const QString scheme = QUrl(url).scheme();
    return scheme == QStringLiteral("https") || scheme == QStringLiteral("http");
}

}

QString ModelPack::defaultDir()
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("assets:/pack");
#else
    return QCoreApplication::applicationDirPath() + QStringLiteral("/pack");
#endif
}

std::optional<ModelPack> ModelPack::load(const QString &dir, QString *error)
{
    QFile file(dir + QStringLiteral("/manifest.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("no model pack installed (%1 not found)").arg(file.fileName());
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        *error = QStringLiteral("%1 is not a JSON object: %2").arg(file.fileName(), parseError.errorString());
        return std::nullopt;
    }
    const QJsonObject json = doc.object();

    ModelPack pack;
    pack.dir = dir;
    pack.id = json.value(QStringLiteral("id")).toString();
    pack.name = json.value(QStringLiteral("name")).toString();
    pack.version = json.value(QStringLiteral("version")).toString();
    // The pack's own name and notice in the app's language, by its two-letter code
    const QString language = QLocale().name().section(QLatin1Char('_'), 0, 0);
    const QJsonObject translated =
        json.value(QStringLiteral("translations")).toObject().value(language).toObject();
    pack.name = translated.value(QStringLiteral("name")).toString(pack.name);
    if (hasMarkup(pack.name) || hasMarkup(pack.version)) {
        *error = QStringLiteral("the pack name and version must not contain '<'");
        return std::nullopt;
    }

    const QString task = json.value(QStringLiteral("task")).toString(QStringLiteral("detect"));
    if (task != QStringLiteral("detect")) {
        *error = QStringLiteral("unsupported task \"%1\", only \"detect\" is supported").arg(task);
        return std::nullopt;
    }
    std::optional<DetectorConfig> detector = DetectorConfig::fromManifest(json, error);
    if (!detector)
        return std::nullopt;
    pack.detector = *detector;

    const QJsonValue cloud = json.value(QStringLiteral("cloud"));
    if (!cloud.isUndefined()) {
        if (!cloud.isObject() || json.contains(QStringLiteral("model"))) {
            *error = QStringLiteral("\"cloud\" must be an object, and a pack has either \"model\" or \"cloud\"");
            return std::nullopt;
        }
        if (!Brand::cloudPacks()) {
            *error = QStringLiteral("this app recognises only on the device, and the pack needs a server");
            return std::nullopt;
        }
        pack.cloud = CloudModel::fromManifest(cloud.toObject(), error);
        if (!pack.cloud)
            return std::nullopt;
    } else {
        const QString model = json.value(QStringLiteral("model")).toString();
        if (model.isEmpty() || model.contains(QStringLiteral("..")) || model.startsWith(QLatin1Char('/'))) {
            *error = QStringLiteral("\"model\" must name a file inside the pack");
            return std::nullopt;
        }
        pack.modelPath = dir + QLatin1Char('/') + model;
    }

    const QJsonValue labels = json.value(QStringLiteral("labels"));
    if (labels.isString()) {
        const QString name = labels.toString();
        if (name.contains(QStringLiteral("..")) || name.startsWith(QLatin1Char('/'))) {
            *error = QStringLiteral("\"labels\" must name a file inside the pack");
            return std::nullopt;
        }
        QFile labelsFile(dir + QLatin1Char('/') + name);
        if (!labelsFile.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("cannot open %1").arg(labelsFile.fileName());
            return std::nullopt;
        }
        const QJsonDocument labelsDoc = QJsonDocument::fromJson(labelsFile.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !labelsDoc.isObject()) {
            *error = QStringLiteral("%1 is not a JSON object: %2").arg(labelsFile.fileName(), parseError.errorString());
            return std::nullopt;
        }
        if (!readLabels(labelsDoc.object(), &pack.labels, error))
            return std::nullopt;
    } else if (labels.isObject()) {
        if (!readLabels(labels.toObject(), &pack.labels, error))
            return std::nullopt;
    }

    pack.infoUrl = json.value(QStringLiteral("infoUrl")).toString();
    pack.notice = translated.value(QStringLiteral("notice"))
                      .toString(json.value(QStringLiteral("notice")).toString());
    if (!pack.infoUrl.isEmpty() && !isHttpUrl(pack.infoUrl)) {
        *error = QStringLiteral("\"infoUrl\" must be an http(s) URL");
        return std::nullopt;
    }
    for (auto it = pack.labels.cbegin(); it != pack.labels.cend(); ++it) {
        if (!it->infoUrl.isEmpty() && !isHttpUrl(it->infoUrl)) {
            *error = QStringLiteral("infoUrl of label %1 must be an http(s) URL").arg(it.key());
            return std::nullopt;
        }
    }

    return pack;
}

QVariantMap ModelPack::toVariantMap() const
{
    QVariantMap labelsMap;
    for (auto it = labels.cbegin(); it != labels.cend(); ++it) {
        labelsMap.insert(QString::number(it.key()),
                         QVariantMap{{"name", it->name}, {"description", it->description}, {"infoUrl", it->infoUrl}});
    }
    QVariantMap map{{"name", name},
                    {"version", version},
                    {"infoUrl", infoUrl},
                    {"notice", notice},
                    {"labels", labelsMap},
                    {"defaultIou", double(detector.postprocess.iou)},
                    // Settings → Duplicate boxes applies only where the pack merges by overlap
                    {"mergesDuplicates", detector.postprocess.selection == DetectorConfig::Selection::Nms},
                    {"classAgnostic", detector.postprocess.classAgnostic}};
    if (cloud)
        map.insert(QStringLiteral("cloud"), QVariantMap{{"service", cloud->service}, {"host", cloud->host()}});
    return map;
}
