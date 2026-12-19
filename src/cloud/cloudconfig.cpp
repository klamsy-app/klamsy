#include "cloudconfig.h"

#include <QDebug>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

QHash<QString, QUrl> loadEndpoints()
{
    QHash<QString, QUrl> endpoints;
    QFile file(QStringLiteral(":/config/cloud-config.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        qDebug() << "CloudConfig: no cloud config bundled, the cloud is off";
        return endpoints;
    }

    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        qWarning() << "CloudConfig: invalid cloud config:" << error.errorString();
        return endpoints;
    }

    const QJsonObject json = doc.object().value(QStringLiteral("endpoints")).toObject();
    for (auto it = json.begin(); it != json.end(); ++it) {
        const QUrl url(it.value().toString());
        if (url.isValid() && !url.isEmpty())
            endpoints.insert(it.key(), url);
    }
    qDebug() << "CloudConfig: endpoints configured:" << endpoints.keys();
    return endpoints;
}

const QHash<QString, QUrl>& endpoints()
{
    static const QHash<QString, QUrl> loaded = loadEndpoints();
    return loaded;
}

}

bool CloudConfig::isConfigured()
{
    return !endpoints().isEmpty();
}

QUrl CloudConfig::endpoint(const QString& name)
{
    return endpoints().value(name);
}
