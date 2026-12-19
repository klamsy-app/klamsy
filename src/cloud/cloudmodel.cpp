#include "cloudmodel.h"

#include "detectorconfig.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QStringList>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace {

constexpr float percent = 100.f;

// Where the photo (as base64) goes in a JSON request body
constexpr char imagePlaceholder[] = "{image}";

// `value` with every string equal to imagePlaceholder replaced by the photo
QJsonValue withImage(const QJsonValue &value, const QString &base64)
{
    if (value.isString())
        return value.toString() == QLatin1String(imagePlaceholder) ? QJsonValue(base64) : value;
    if (value.isArray()) {
        QJsonArray out;
        for (const QJsonValue &v : value.toArray())
            out.append(withImage(v, base64));
        return out;
    }
    if (value.isObject()) {
        QJsonObject out;
        const QJsonObject in = value.toObject();
        for (auto it = in.begin(); it != in.end(); ++it)
            out.insert(it.key(), withImage(it.value(), base64));
        return out;
    }
    return value;
}

bool hasImagePlaceholder(const QJsonValue &value)
{
    if (value.isString())
        return value.toString() == QLatin1String(imagePlaceholder);
    if (value.isArray()) {
        const QJsonArray a = value.toArray();
        return std::any_of(a.begin(), a.end(), [](const QJsonValue &v) { return hasImagePlaceholder(v); });
    }
    if (value.isObject()) {
        const QJsonObject o = value.toObject();
        return std::any_of(o.begin(), o.end(), [](const QJsonValue &v) { return hasImagePlaceholder(v); });
    }
    return false;
}

// A section's keys must all be known, so a typo is caught (as in DetectorConfig)
bool onlyKnownKeys(const QJsonObject &json, const QString &section, std::initializer_list<const char *> known, QString *error)
{
    for (const QString &key : json.keys()) {
        const bool isKnown = std::any_of(known.begin(), known.end(), [&](const char *k) { return key == QLatin1String(k); });
        if (!isKnown) {
            QStringList allowed;
            for (const char *k : known)
                allowed.append(QLatin1String(k));
            *error = QStringLiteral("%1.%2 is not a setting; %1 has %3").arg(section, key, allowed.join(QStringLiteral(", ")));
            return false;
        }
    }
    return true;
}

bool readString(const QJsonObject &json, const char *key, const QString &section, QString *value, QString *error)
{
    const QJsonValue v = json.value(QLatin1String(key));
    if (v.isUndefined())
        return true;
    if (!v.isString() || v.toString().isEmpty()) {
        *error = QStringLiteral("%1.%2 must be a non-empty string").arg(section, QLatin1String(key));
        return false;
    }
    *value = v.toString();
    return true;
}

bool readPairs(const QJsonObject &json, const char *key, const QString &section, QList<QPair<QString, QString>> *value,
               QString *error)
{
    const QJsonValue v = json.value(QLatin1String(key));
    if (v.isUndefined())
        return true;
    if (!v.isObject()) {
        *error = QStringLiteral("%1.%2 must be an object of strings").arg(section, QLatin1String(key));
        return false;
    }
    value->clear();
    const QJsonObject o = v.toObject();
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!it.value().isString()) {
            *error = QStringLiteral("%1.%2.%3 must be a string").arg(section, QLatin1String(key), it.key());
            return false;
        }
        value->append({it.key(), it.value().toString()});
    }
    return true;
}

template <typename Enum>
bool readChoice(const QJsonObject &json, const char *key, const QString &section,
                std::initializer_list<std::pair<const char *, Enum>> names, Enum *value, QString *error)
{
    const QJsonValue v = json.value(QLatin1String(key));
    if (v.isUndefined())
        return true;
    QStringList allowed;
    for (const auto &[name, e] : names) {
        if (v.toString() == QLatin1String(name)) {
            *value = e;
            return true;
        }
        allowed.append(QStringLiteral("\"%1\"").arg(QLatin1String(name)));
    }
    *error = QStringLiteral("%1.%2 must be one of %3").arg(section, QLatin1String(key), allowed.join(QStringLiteral(", ")));
    return false;
}

// Ultralytics accepts conf 0.01..1 and iou 0..0.95
constexpr float ultralyticsMinConfidence = 0.01f;
constexpr float ultralyticsMaxIou = 0.95f;

QString fill(QString text, float confidence, float iou)
{
    // A lower confidence and a higher IoU make the server keep more boxes: rounded that way, it
    // never drops one the pack's own settings keep
    // The slack keeps float noise (0.3f * 100 = 30.0000012) from moving a whole step
    constexpr double roundingSlack = 1e-4;
    return text.replace(QStringLiteral("{confidence100}"), QString::number(std::floor(confidence * percent + roundingSlack)))
        .replace(QStringLiteral("{iou100}"), QString::number(std::ceil(iou * percent - roundingSlack)))
        .replace(QStringLiteral("{confidence}"), QString::number(confidence))
        .replace(QStringLiteral("{iou}"), QString::number(iou));
}

// The value at a dotted path ("images.0.results"); numbers index arrays
QJsonValue at(QJsonValue value, const QString &path)
{
    if (path.isEmpty())
        return value;
    for (const QString &part : path.split(QLatin1Char('.'))) {
        bool isIndex = false;
        const int index = part.toInt(&isIndex);
        if (isIndex && value.isArray())
            value = value.toArray().at(index);
        else if (value.isObject())
            value = value.toObject().value(part);
        else
            return QJsonValue(QJsonValue::Undefined);
    }
    return value;
}

std::optional<CloudModel> preset(const QString &service)
{
    CloudModel m;
    m.service = service;
    if (service == QStringLiteral("roboflow")) {
        // https://docs.roboflow.com/deploy/serverless/object-detection
        m.url = QStringLiteral("https://serverless.roboflow.com/{model}");
        m.body = CloudModel::Body::Base64;
        m.query = {{QStringLiteral("confidence"), QStringLiteral("{confidence100}")},
                   {QStringLiteral("overlap"), QStringLiteral("{iou100}")}};
        m.list = QStringLiteral("predictions");
        m.box = CloudModel::Box::Centre;
        m.classId = QStringLiteral("class_id");
        m.className = QStringLiteral("class");
        return m;
    }
    if (service == QStringLiteral("roboflow-workflow")) {
        // A Roboflow Workflow: model is "workspace/workflows/workflow-id". The answer is a list with an entry
        // per photo, each a dict keyed by the workflow's own output names; the boxes are taken from the
        // output named "predictions", whose value holds a "predictions" list. Another output name goes
        // in response.list ("0.<output>.predictions").
        m.url = QStringLiteral("https://serverless.roboflow.com/{model}");
        m.body = CloudModel::Body::Json;
        m.json = QJsonObject{{QStringLiteral("inputs"),
                              QJsonObject{{QStringLiteral("image"),
                                           QJsonObject{{QStringLiteral("type"), QStringLiteral("base64")},
                                                       {QStringLiteral("value"), QString::fromLatin1(imagePlaceholder)}}}}}};
        m.list = QStringLiteral("0.predictions.predictions");
        m.box = CloudModel::Box::Centre;
        m.classId = QStringLiteral("class_id");
        m.className = QStringLiteral("class");
        return m;
    }
    if (service == QStringLiteral("ultralytics")) {
        // https://docs.ultralytics.com/platform/deploy/inference
        m.url = QStringLiteral("https://platform.ultralytics.com/api/models/{model}/predict");
        m.body = CloudModel::Body::Multipart;
        m.fileField = QStringLiteral("file");
        m.form = {{QStringLiteral("conf"), QStringLiteral("{confidence}")}, {QStringLiteral("iou"), QStringLiteral("{iou}")}};
        m.list = QStringLiteral("images.0.results");
        m.box = CloudModel::Box::Corners;
        m.x1 = QStringLiteral("box.x1");
        m.y1 = QStringLiteral("box.y1");
        m.x2 = QStringLiteral("box.x2");
        m.y2 = QStringLiteral("box.y2");
        m.classId = QStringLiteral("class");
        m.className = QStringLiteral("name");
        m.minServerConfidence = ultralyticsMinConfidence;
        m.maxServerIou = ultralyticsMaxIou;
        return m;
    }
    if (service == QStringLiteral("http"))
        return m;
    return std::nullopt;
}

}

QUrl CloudModel::endpoint() const
{
    return QUrl(QString(url).replace(QStringLiteral("{model}"), model));
}

QString CloudModel::host() const
{
    const QUrl url = endpoint();
    QString host = url.host(QUrl::EncodeUnicode);
    if (host.contains(QLatin1Char(':')))
        host = QLatin1Char('[') + host + QLatin1Char(']');
    return url.port() > 0 ? host + QLatin1Char(':') + QString::number(url.port()) : host;
}

std::optional<CloudModel> CloudModel::fromManifest(const QJsonObject &cloud, QString *error)
{
    const QString section = QStringLiteral("cloud");
    if (!onlyKnownKeys(cloud, section, {"service", "model", "url", "key", "request", "response"}, error))
        return std::nullopt;
    const QString service = cloud.value(QStringLiteral("service")).toString();
    std::optional<CloudModel> m = preset(service);
    if (!m) {
        *error = QStringLiteral("cloud.service must be \"roboflow\", \"roboflow-workflow\", \"ultralytics\" or \"http\"");
        return std::nullopt;
    }
    if (!readString(cloud, "model", section, &m->model, error) || !readString(cloud, "url", section, &m->url, error))
        return std::nullopt;

    for (const auto &[parent, name] : {std::pair{cloud, "key"}, std::pair{cloud, "request"}, std::pair{cloud, "response"},
                                       std::pair{cloud.value(QStringLiteral("response")).toObject(), "fields"}}) {
        const QJsonValue v = parent.value(QLatin1String(name));
        if (!v.isUndefined() && !v.isObject()) {
            *error = QStringLiteral("cloud: \"%1\" must be an object").arg(QLatin1String(name));
            return std::nullopt;
        }
    }
    const QJsonObject key = cloud.value(QStringLiteral("key")).toObject();
    const QJsonObject request = cloud.value(QStringLiteral("request")).toObject();
    const QJsonObject response = cloud.value(QStringLiteral("response")).toObject();
    const QJsonObject fields = response.value(QStringLiteral("fields")).toObject();
    const QString keyS = QStringLiteral("cloud.key"), reqS = QStringLiteral("cloud.request"),
                  resS = QStringLiteral("cloud.response"), fieldS = QStringLiteral("cloud.response.fields");
    if (!onlyKnownKeys(key, keyS, {"header", "prefix"}, error)
        || !onlyKnownKeys(request, reqS, {"body", "fileField", "query", "form", "json"}, error)
        || !onlyKnownKeys(response, resS, {"list", "box", "units", "fields"}, error)
        || !onlyKnownKeys(fields, fieldS,
                          {"x", "y", "width", "height", "x1", "y1", "x2", "y2", "score", "classId", "className"}, error))
        return std::nullopt;
    if (!readString(key, "header", keyS, &m->keyHeader, error))
        return std::nullopt;
    if (key.contains(QStringLiteral("prefix")))
        m->keyPrefix = key.value(QStringLiteral("prefix")).toString(); // may be empty
    if (!readChoice<Body>(request, "body", reqS, {{"base64", Body::Base64}, {"json", Body::Json}, {"multipart", Body::Multipart}, {"jpeg", Body::Jpeg}},
                          &m->body, error)
        || !readString(request, "fileField", reqS, &m->fileField, error) || !readPairs(request, "query", reqS, &m->query, error)
        || !readPairs(request, "form", reqS, &m->form, error)
        || !readString(response, "list", resS, &m->list, error)
        || !readChoice<Box>(response, "box", resS, {{"centre", Box::Centre}, {"corners", Box::Corners}}, &m->box, error)
        || !readChoice<Units>(response, "units", resS, {{"pixels", Units::Pixels}, {"fractions", Units::Fractions}},
                              &m->units, error))
        return std::nullopt;
    for (const auto &[name, target] : std::initializer_list<std::pair<const char *, QString *>>{
             {"x", &m->x}, {"y", &m->y}, {"width", &m->width}, {"height", &m->height}, {"x1", &m->x1}, {"y1", &m->y1},
             {"x2", &m->x2}, {"y2", &m->y2}, {"score", &m->score}, {"classId", &m->classId}, {"className", &m->className}}) {
        if (!readString(fields, name, fieldS, target, error))
            return std::nullopt;
    }

    if (m->url.contains(QStringLiteral("{model}")) && m->model.isEmpty()) {
        *error = QStringLiteral("cloud.model is needed for service \"%1\"").arg(service);
        return std::nullopt;
    }
    const QUrl url = m->endpoint();
    // {model} goes in the path: the host the user agrees to is the host the photos go to
    if (QUrl(QString(m->url).replace(QStringLiteral("{model}"), QStringLiteral("x"))).host() != url.host()) {
        *error = QStringLiteral("cloud.model must not change the server: put {model} in the URL's path");
        return std::nullopt;
    }
    // Plain http only to this computer, for a server under development
    const bool loopback = url.host() == QStringLiteral("localhost") || url.host() == QStringLiteral("127.0.0.1");
    if (m->url.isEmpty() || !url.isValid()
        || !(url.scheme() == QStringLiteral("https") || (url.scheme() == QStringLiteral("http") && loopback))) {
        *error = QStringLiteral("cloud.url must be an https URL (http only to localhost)");
        return std::nullopt;
    }
    if (request.contains(QStringLiteral("json"))) {
        if (!request.value(QStringLiteral("json")).isObject() || request.value(QStringLiteral("json")).toObject().isEmpty()) {
            *error = QStringLiteral("cloud.request.json must be a non-empty object");
            return std::nullopt;
        }
        m->json = request.value(QStringLiteral("json")).toObject();
    }
    if (m->body == Body::Json && !hasImagePlaceholder(m->json)) {
        *error = QStringLiteral("cloud.request.json must hold the string \"{image}\" where the photo goes");
        return std::nullopt;
    }
    if (m->body != Body::Json && request.contains(QStringLiteral("json"))) {
        *error = QStringLiteral("cloud.request.json needs \"body\": \"json\"");
        return std::nullopt;
    }
    if (m->body != Body::Multipart && !m->form.isEmpty()) {
        *error = QStringLiteral("cloud.request.form needs \"body\": \"multipart\"");
        return std::nullopt;
    }
    return m;
}

CloudModel::Request CloudModel::request(const QByteArray &jpeg, float confidence, float iou, const QString &apiKey) const
{
    Request r;
    r.url = endpoint();
    confidence = std::max(confidence, minServerConfidence);
    iou = std::min(iou, maxServerIou);
    QUrlQuery q(r.url);
    for (const auto &[name, value] : query)
        q.addQueryItem(name, fill(value, confidence, iou));
    r.url.setQuery(q);
    if (!apiKey.isEmpty())
        r.headers.append({keyHeader.toUtf8(), (keyPrefix + apiKey).toUtf8()});

    switch (body) {
    case Body::Base64:
        r.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/x-www-form-urlencoded")});
        r.body = jpeg.toBase64();
        break;
    case Body::Json:
        r.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
        r.body = QJsonDocument(withImage(json, QString::fromLatin1(jpeg.toBase64())).toObject()).toJson(QJsonDocument::Compact);
        break;
    case Body::Jpeg:
        r.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("image/jpeg")});
        r.body = jpeg;
        break;
    case Body::Multipart: {
        const QByteArray boundary = "----boundary" + QUuid::createUuid().toByteArray(QUuid::Id128);
        r.headers.append({QByteArrayLiteral("Content-Type"), "multipart/form-data; boundary=" + boundary});
        for (const auto &[name, value] : form) {
            r.body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name.toUtf8() + "\"\r\n\r\n"
                      + fill(value, confidence, iou).toUtf8() + "\r\n";
        }
        r.body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + fileField.toUtf8()
                  + "\"; filename=\"photo.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n" + jpeg + "\r\n--" + boundary + "--\r\n";
        break;
    }
    }
    return r;
}

std::optional<QList<CloudModel::Detection>> CloudModel::parse(const QByteArray &response, QSize sent, QSize photo,
                                                              QString *error) const
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(response, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        *error = QCoreApplication::translate("CloudModel", "the answer is not JSON");
        return std::nullopt;
    }
    const QJsonValue listValue = at(doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object()), list);
    if (!listValue.isArray()) {
        // Names only — never values — so a Workflow user can set response.list to the right output
        QString keysHint;
        if (doc.isObject()) {
            const QStringList keys = doc.object().keys();
            if (!keys.isEmpty()) {
                keysHint = QCoreApplication::translate("CloudModel",
                                                       "; top-level keys in the answer: %1")
                               .arg(keys.join(QStringLiteral(", ")));
            }
        }
        *error = QCoreApplication::translate("CloudModel", "the answer has no list of boxes at \"%1\"%2")
                     .arg(list, keysHint);
        return std::nullopt;
    }
    if (sent.isEmpty() || photo.isEmpty()) {
        *error = QStringLiteral("no photo size");
        return std::nullopt;
    }
    // Answer units -> photo pixels
    const float toPhotoX = float(photo.width()) / (units == Units::Fractions ? 1.f : float(sent.width()));
    const float toPhotoY = float(photo.height()) / (units == Units::Fractions ? 1.f : float(sent.height()));
    QList<Detection> detections;
    for (const QJsonValue &item : listValue.toArray()) {
        const auto number = [&](const QString &path, bool *ok) {
            const QJsonValue v = at(item, path);
            *ok = *ok && v.isDouble() && std::isfinite(v.toDouble());
            return float(v.toDouble());
        };
        bool ok = true;
        Detection d{};
        if (box == Box::Centre) {
            d.x = number(x, &ok) * toPhotoX;
            d.y = number(y, &ok) * toPhotoY;
            d.width = number(width, &ok) * toPhotoX;
            d.height = number(height, &ok) * toPhotoY;
        } else {
            const float left = number(x1, &ok) * toPhotoX, top = number(y1, &ok) * toPhotoY;
            const float right = number(x2, &ok) * toPhotoX, bottom = number(y2, &ok) * toPhotoY;
            d = {(left + right) / 2, (top + bottom) / 2, right - left, bottom - top, 0.f, 0, QString()};
        }
        d.confidence = number(score, &ok);
        const QJsonValue id = at(item, classId);
        ok = ok && id.isDouble() && id.toDouble() == double(id.toInt()) && id.toInt() >= 0;
        if (!ok) {
            *error = QCoreApplication::translate("CloudModel", "a box in the answer lacks a number the pack names");
            return std::nullopt;
        }
        d.classId = id.toInt();
        if (!className.isEmpty())
            d.className = at(item, className).toString();
        // A model whose classes are named by numbers ("16", as a Roboflow project trained on a
        // numbered dataset): that number is the class id people use, not the model's own index
        // (9). Otherwise the app would show two ids for one class.
        if (!d.className.isEmpty() && std::all_of(d.className.cbegin(), d.className.cend(), [](QChar c) { return c.isDigit(); })) {
            bool numeric = false;
            const int named = d.className.toInt(&numeric);
            if (numeric && named < DetectorConfig::maxClassIndex)
                d.classId = named; // the name stays, so the class is remembered as seen
        }
        // Cut at the photo's edges, as the on-device detector does; drop a box with no area
        const float left = std::clamp(d.x - d.width / 2, 0.f, float(photo.width()));
        const float right = std::clamp(d.x + d.width / 2, 0.f, float(photo.width()));
        const float top = std::clamp(d.y - d.height / 2, 0.f, float(photo.height()));
        const float bottom = std::clamp(d.y + d.height / 2, 0.f, float(photo.height()));
        if (!(right > left && bottom > top))
            continue;
        d.x = (left + right) / 2;
        d.y = (top + bottom) / 2;
        d.width = right - left;
        d.height = bottom - top;
        detections.append(d);
    }
    return detections;
}
