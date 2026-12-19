#ifndef SETTINGSREDACT_H
#define SETTINGSREDACT_H

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

// Redacts secret and personal fields in settings sync JSON before it is logged. Everything under
// a secret key (a nested {"value": …}, an object or an array) is redacted; ordinary keys such as
// "monkey" or "keyboard" stay.

inline bool isSecretSettingsKey(const QString &key)
{
    const QString lower = key.toLower();
    return lower.contains(QLatin1String("apikey"))
           || lower.contains(QLatin1String("password"))
           || lower.contains(QLatin1String("token"))
           || lower.contains(QLatin1String("secret"))
           || lower.contains(QLatin1String("email"))
           || lower == QLatin1String("username")
           || lower == QLatin1String("firstname")
           || lower == QLatin1String("lastname");
}

inline QString describeSecretValue(const QString &value)
{
    if (value.isEmpty())
        return QStringLiteral("empty");
    return QStringLiteral("set, length %1").arg(value.size());
}

inline QJsonValue redactSettingsJsonValue(const QJsonValue &value, const QString &keyHint = {},
                                          bool underSecret = false)
{
    const bool secret = underSecret || isSecretSettingsKey(keyHint);
    if (value.isObject()) {
        const QJsonObject obj = value.toObject();
        QJsonObject out;
        for (auto it = obj.begin(); it != obj.end(); ++it)
            out.insert(it.key(), redactSettingsJsonValue(it.value(), it.key(), secret));
        return out;
    }
    if (value.isArray()) {
        QJsonArray arr;
        for (const QJsonValue &item : value.toArray())
            arr.append(redactSettingsJsonValue(item, keyHint, secret));
        return arr;
    }
    if (secret && value.isString())
        return describeSecretValue(value.toString());
    return value;
}

inline QJsonObject redactSettingsSyncJson(const QJsonObject &json)
{
    return redactSettingsJsonValue(json).toObject();
}

#endif // SETTINGSREDACT_H
