#include "cloudwizard.h"

#include "cloudmodel.h"
#include "detectorconfig.h"

#include <QList>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace {

constexpr int maxIdLength = 64; // as PackLibrary::isValidId
constexpr int roboflowModelParts = 2;     // project/version
constexpr int workflowModelParts = 3;     // workspace/workflows/workflow-id
constexpr int ultralyticsModelParts = 3;  // owner/project/model
const QString fallbackId = QStringLiteral("cloud-pack");

// What a model id may hold: it goes into a URL path
bool isModelId(const QString &model, int parts)
{
    static const QRegularExpression part(QStringLiteral("^[A-Za-z0-9._-]+$"));
    const QStringList pieces = model.split(QLatin1Char('/'));
    if (pieces.size() != parts)
        return false;
    for (const QString &piece : pieces) {
        if (!part.match(piece).hasMatch() || piece == QStringLiteral(".") || piece == QStringLiteral(".."))
            return false;
    }
    return true;
}

std::optional<int> modelParts(const QString &service)
{
    if (service == QLatin1String("roboflow"))
        return roboflowModelParts;
    if (service == QLatin1String("roboflow-workflow"))
        return workflowModelParts;
    if (service == QLatin1String("ultralytics"))
        return ultralyticsModelParts;
    return std::nullopt;
}

QString expectedModel(const QString &service)
{
    if (service == QLatin1String("roboflow"))
        return QStringLiteral("project/version, for example my-project/3");
    if (service == QLatin1String("roboflow-workflow"))
        return QStringLiteral("workspace/workflows/workflow-id");
    return QStringLiteral("owner/project/model");
}

}

namespace CloudWizard {

QString makeId(const QString &name, const QStringList &takenIds)
{
    static const QRegularExpression notAllowed(QStringLiteral("[^a-z0-9._-]+"));
    static const QRegularExpression edges(QStringLiteral("^[.\\-_]+|[.\\-_]+$"));
    QString base = name.toLower().trimmed().replace(notAllowed, QStringLiteral("-")).remove(edges);
    base = base.left(maxIdLength).remove(edges);
    if (base.isEmpty())
        base = fallbackId;

    // Pack folders are named by id, and a file system may not tell "Helmets" from "helmets"
    const auto isTaken = [&](const QString &candidate) {
        return std::any_of(takenIds.cbegin(), takenIds.cend(),
                           [&](const QString &other) { return other.compare(candidate, Qt::CaseInsensitive) == 0; });
    };
    QString id = base;
    for (int number = 2; isTaken(id); ++number) {
        const QString suffix = QLatin1Char('-') + QString::number(number);
        id = base.left(maxIdLength - suffix.size()) + suffix;
    }
    return id;
}

std::optional<QJsonObject> parseClassNames(const QString &text, QString *error)
{
    struct Line {
        int number;
        QString text;
    };
    QList<Line> lines;
    // A text copied from a file may start with a byte order mark
    const QString clean = text.startsWith(QChar(0xFEFF)) ? text.mid(1) : text;
    const QStringList raw = clean.split(QLatin1Char('\n'));
    for (int i = 0; i < raw.size(); ++i) {
        const QString line = raw.at(i).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (lines.size() >= DetectorConfig::maxClassIndex) {
            *error = QStringLiteral("line %1: too many classes").arg(i + 1);
            return std::nullopt;
        }
        lines.append({i + 1, line});
    }

    // A line is "id = name" when it starts with a whole number and '=', so a plain name may hold an '='
    static const QRegularExpression idAndName(QStringLiteral("^-?\\d+\\s*="));
    const bool explicitIds = std::any_of(lines.cbegin(), lines.cend(),
                                         [](const Line &line) { return idAndName.match(line.text).hasMatch(); });
    QJsonObject labels;
    int nextId = 0;
    for (const Line &line : lines) {
        int id = nextId++;
        QString name = line.text;
        if (explicitIds) {
            const int equals = idAndName.match(line.text).hasMatch() ? line.text.indexOf(QLatin1Char('=')) : -1;
            if (equals < 0) {
                *error = QStringLiteral("line %1: write every class as id = name, or none of them").arg(line.number);
                return std::nullopt;
            }
            bool ok = false;
            id = line.text.left(equals).trimmed().toInt(&ok);
            name = line.text.mid(equals + 1).trimmed();
            if (!ok || id < 0) {
                *error = QStringLiteral("line %1: the id before = must be a whole number from 0").arg(line.number);
                return std::nullopt;
            }
        }
        if (id >= DetectorConfig::maxClassIndex) {
            *error = QStringLiteral("line %1: the class id must be below %2").arg(line.number).arg(DetectorConfig::maxClassIndex);
            return std::nullopt;
        }
        if (name.isEmpty()) {
            *error = QStringLiteral("line %1: the class has no name").arg(line.number);
            return std::nullopt;
        }
        const QString key = QString::number(id);
        if (labels.contains(key)) {
            *error = QStringLiteral("line %1: class %2 is named twice").arg(line.number).arg(id);
            return std::nullopt;
        }
        labels.insert(key, name);
    }
    return labels;
}

std::optional<QJsonObject> buildManifest(const Answers &answers, const QStringList &takenIds, QString *error)
{
    const QString service = answers.service.trimmed();
    const QString model = answers.model.trimmed();
    QJsonObject cloud{{QStringLiteral("service"), service}};

    if (const auto parts = modelParts(service)) {
        // A Roboflow *model* typed as workspace/workflows/name is almost always a Workflow the
        // user meant to pick on the first step.
        if (service == QLatin1String("roboflow")) {
            const QStringList pieces = model.split(QLatin1Char('/'));
            if (pieces.size() == workflowModelParts
                && pieces.at(1).compare(QStringLiteral("workflows"), Qt::CaseInsensitive) == 0) {
                *error = QStringLiteral(
                    "this looks like a Workflow: go Back and choose Roboflow Workflow");
                return std::nullopt;
            }
        }
        if (!isModelId(model, *parts)) {
            *error = QStringLiteral("the model must look like %1").arg(expectedModel(service));
            return std::nullopt;
        }
        cloud.insert(QStringLiteral("model"), model);
        if (!answers.responseList.trimmed().isEmpty())
            cloud.insert(QStringLiteral("response"), QJsonObject{{QStringLiteral("list"), answers.responseList.trimmed()}});
    } else if (service == QLatin1String("http")) {
        if (answers.url.contains(QStringLiteral("{model}"))) {
            *error = QStringLiteral("write the whole address of your server: {model} is only for a manifest written by hand");
            return std::nullopt;
        }
        const QUrl url(answers.url.trimmed(), QUrl::StrictMode);
        if (answers.url.trimmed().isEmpty() || !url.isValid() || url.host().isEmpty()) {
            *error = QStringLiteral("enter the address of your server, for example https://example.org/detect");
            return std::nullopt;
        }
        cloud.insert(QStringLiteral("url"), answers.url.trimmed());
        if (!model.isEmpty())
            cloud.insert(QStringLiteral("model"), model);
        if (!answers.keyHeader.trimmed().isEmpty())
            cloud.insert(QStringLiteral("key"), QJsonObject{{QStringLiteral("header"), answers.keyHeader.trimmed()}});
        if (!answers.body.trimmed().isEmpty())
            cloud.insert(QStringLiteral("request"), QJsonObject{{QStringLiteral("body"), answers.body.trimmed()}});
        if (!answers.responseList.trimmed().isEmpty())
            cloud.insert(QStringLiteral("response"), QJsonObject{{QStringLiteral("list"), answers.responseList.trimmed()}});
    } else {
        *error = QStringLiteral("choose a service");
        return std::nullopt;
    }

    // The same checks as for a pack from a zip, so a manifest the wizard builds always loads
    QString cloudError;
    if (!CloudModel::fromManifest(cloud, &cloudError)) {
        *error = cloudError;
        return std::nullopt;
    }

    const QString name = answers.name.trimmed().isEmpty()
                             ? (model.isEmpty() ? service : service + QLatin1Char(' ') + model)
                             : answers.name.trimmed();
    QString namesError;
    const auto labels = parseClassNames(answers.classNames, &namesError);
    if (!labels) {
        *error = QStringLiteral("class names, %1").arg(namesError);
        return std::nullopt;
    }
    QJsonObject manifest{{QStringLiteral("id"), makeId(name, takenIds)},
                         {QStringLiteral("name"), name},
                         {QStringLiteral("cloud"), cloud}};
    if (!labels->isEmpty())
        manifest.insert(QStringLiteral("labels"), *labels);
    return manifest;
}

}
