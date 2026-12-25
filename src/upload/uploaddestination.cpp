#include "uploaddestination.h"
#include "huggingfaceupload.h"

#include "brand.h"

#include "cloudconfig.h"
#include "sharedstructs.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDomDocument>
#include <QFileInfo>
#include <QImage>
#include <QImageIOHandler>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <functional>

namespace UploadDestination {
namespace {

QString hostOf(const QUrl &url)
{
    return url.isEmpty() ? QString() : url.host();
}

bool urlOk(const QUrl &url)
{
    if (!url.isValid() || url.host().isEmpty())
        return false;
    if (url.scheme() == QStringLiteral("https"))
        return true;
    const bool loopback = url.host() == QStringLiteral("localhost")
                          || url.host() == QStringLiteral("127.0.0.1")
                          || url.host() == QStringLiteral("::1");
    return url.scheme() == QStringLiteral("http") && loopback;
}

void addApiKey(OutgoingRequest *request, const HttpSettings &settings, const QString &apiKey)
{
    if (apiKey.isEmpty() || settings.keyHeader.trimmed().isEmpty())
        return;
    request->headers.append({settings.keyHeader.trimmed().toUtf8(),
                             (settings.keyPrefix + apiKey).toUtf8()});
}

Body::Kind bodyKind(const QString &name)
{
    if (name == QLatin1String(Body::base64))
        return Body::Kind::Base64;
    if (name == QLatin1String(Body::multipart))
        return Body::Kind::Multipart;
    return Body::Kind::Jpeg;
}

class NoneDestination final : public Interface {
public:
    QString id() const override { return QString::fromLatin1(noneId); }
    QString displayName() const override { return QStringLiteral("Nowhere"); }
    QString host() const override { return {}; }
    bool isConfigured() const override { return true; }
    std::optional<OutgoingRequest> fileRequest(const FileSend &, QString *error) const override
    {
        *error = QStringLiteral("no upload destination is selected");
        return std::nullopt;
    }
    std::optional<OutgoingRequest> annotationRequest(const AnnotationSend &, QString *error) const override
    {
        *error = QStringLiteral("no upload destination is selected");
        return std::nullopt;
    }
};

class GcpDestination final : public Interface {
public:
    QString id() const override { return QString::fromLatin1(gcpId); }
    QString displayName() const override {
        return QCoreApplication::translate("UploadDestination", "%1 cloud (GCP)")
            .arg(QString::fromUtf8(Brand::displayName()));
    }
    QString host() const override
    {
        const QUrl file = CloudConfig::endpoint(QStringLiteral("file"));
        return file.isEmpty() ? QString() : hostOf(file);
    }
    bool isConfigured() const override
    {
        return !CloudConfig::endpoint(QStringLiteral("file")).isEmpty()
               && !CloudConfig::endpoint(QStringLiteral("annotation")).isEmpty();
    }
    bool needsAccount() const override { return true; }
    std::optional<OutgoingRequest> fileRequest(const FileSend &send, QString *error) const override
    {
        return gcpFileRequest(send, error);
    }
    std::optional<OutgoingRequest> annotationRequest(const AnnotationSend &send, QString *error) const override
    {
        return gcpAnnotationRequest(send, error);
    }
};

class HttpDestination final : public Interface {
public:
    HttpDestination(HttpSettings settings, QString apiKey, QString annotationApiKey)
        : m_settings(std::move(settings))
        , m_apiKey(std::move(apiKey))
        , m_annotationApiKey(std::move(annotationApiKey))
    {
    }
    QString id() const override { return QString::fromLatin1(httpId); }
    QString displayName() const override { return QStringLiteral("Own server (HTTP)"); }
    QString host() const override { return hostOf(QUrl(m_settings.fileUrl.trimmed(), QUrl::StrictMode)); }
    QStringList hosts() const override
    {
        QStringList out;
        const QString fileHost = host();
        if (!fileHost.isEmpty())
            out.append(fileHost);
        const QString annotationHost =
            hostOf(QUrl(m_settings.annotationUrl.trimmed(), QUrl::StrictMode));
        if (!annotationHost.isEmpty() && annotationHost != fileHost)
            out.append(annotationHost);
        return out;
    }
    bool isConfigured() const override
    {
        return urlOk(QUrl(m_settings.fileUrl.trimmed(), QUrl::StrictMode));
    }
    std::optional<OutgoingRequest> fileRequest(const FileSend &send, QString *error) const override
    {
        return httpFileRequest(m_settings, send, m_apiKey, error);
    }
    std::optional<OutgoingRequest> annotationRequest(const AnnotationSend &send, QString *error) const override
    {
        return httpAnnotationRequest(m_settings, send, m_annotationApiKey, error);
    }

private:
    HttpSettings m_settings;
    QString m_apiKey;
    QString m_annotationApiKey;
};

class RoboflowDestination final : public Interface {
public:
    RoboflowDestination(RoboflowSettings settings, QString apiKey)
        : m_settings(std::move(settings)), m_apiKey(std::move(apiKey))
    {
    }
    QString id() const override { return QString::fromLatin1(roboflowDatasetId); }
    QString displayName() const override { return QStringLiteral("Roboflow dataset"); }
    QString host() const override { return QString::fromLatin1(roboflowHost); }
    bool isConfigured() const override
    {
        return isRoboflowDatasetSlug(m_settings.dataset) && !m_apiKey.trimmed().isEmpty();
    }
    std::optional<OutgoingRequest> fileRequest(const FileSend &send, QString *error) const override
    {
        return roboflowFileRequest(m_settings, send, m_apiKey, error);
    }
    std::optional<OutgoingRequest> annotationRequest(const AnnotationSend &send, QString *error) const override
    {
        return roboflowAnnotationRequest(m_settings, send, m_apiKey, error);
    }

private:
    RoboflowSettings m_settings;
    QString m_apiKey;
};

class HuggingFaceDestination final : public Interface {
public:
    HuggingFaceDestination(HuggingFaceSettings settings, QString token)
        : m_settings(std::move(settings)), m_token(std::move(token))
    {
    }
    QString id() const override { return QString::fromLatin1(huggingFaceDatasetId); }
    QString displayName() const override { return QStringLiteral("Hugging Face dataset"); }
    QString host() const override { return QString::fromLatin1(HuggingFace::host); }
    bool isConfigured() const override
    {
        return HuggingFace::isDatasetRepoId(m_settings.repo.trimmed()) && !m_token.trimmed().isEmpty();
    }
    std::optional<OutgoingRequest> fileRequest(const FileSend &, QString *error) const override
    {
        *error = QStringLiteral("Hugging Face uploads are not single requests");
        return std::nullopt;
    }
    std::optional<OutgoingRequest> annotationRequest(const AnnotationSend &, QString *error) const override
    {
        *error = QStringLiteral("Hugging Face uploads are not single requests");
        return std::nullopt;
    }

private:
    HuggingFaceSettings m_settings;
    QString m_token;
};

QString formatYoloNumber(double value)
{
    return QString::number(value, 'f', 6);
}

}

OutgoingRequest gcpFileRequestAt(QUrl base, const FileSend &send)
{
    QUrlQuery params;
    params.addQueryItem(QStringLiteral("username"), send.userName);
    params.addQueryItem(QStringLiteral("filename"), send.fileName);
    if (send.resized && send.imageWidth && send.imageHeight) {
        params.addQueryItem(QStringLiteral("resize"),
                            QStringLiteral("%1x%2").arg(send.imageWidth).arg(send.imageHeight));
    }
    base.setQuery(params);
    return OutgoingRequest{base, send.imageBody, QByteArrayLiteral("application/octet-stream")};
}

OutgoingRequest gcpAnnotationRequestAt(QUrl base, const AnnotationSend &send)
{
    QUrlQuery params;
    params.addQueryItem(QStringLiteral("username"), send.userName);
    params.addQueryItem(QStringLiteral("name"), send.annotationFileName);
    if (send.overwrite)
        params.addQueryItem(QStringLiteral("overwrite"), QStringLiteral("true"));
    if (send.resized && send.imageWidth && send.imageHeight) {
        params.addQueryItem(QStringLiteral("resize"),
                            QStringLiteral("%1x%2").arg(send.imageWidth).arg(send.imageHeight));
    }
    base.setQuery(params);
    return OutgoingRequest{base, send.annotationBody, QByteArrayLiteral("text/plain")};
}

std::optional<OutgoingRequest> gcpFileRequest(const FileSend &send, QString *error)
{
    if (send.userName.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("registered user name is required for GCP upload");
        return std::nullopt;
    }
    const QUrl gcpUrl = CloudConfig::endpoint(QStringLiteral("file"));
    if (gcpUrl.isEmpty()) {
        if (error)
            *error = QStringLiteral("the cloud is not configured");
        return std::nullopt;
    }
    return gcpFileRequestAt(gcpUrl, send);
}

std::optional<OutgoingRequest> gcpAnnotationRequest(const AnnotationSend &send, QString *error)
{
    if (send.userName.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("registered user name is required for GCP upload");
        return std::nullopt;
    }
    const QUrl gcpUrl = CloudConfig::endpoint(QStringLiteral("annotation"));
    if (gcpUrl.isEmpty()) {
        if (error)
            *error = QStringLiteral("the cloud is not configured");
        return std::nullopt;
    }
    return gcpAnnotationRequestAt(gcpUrl, send);
}

bool isAllowedUploadUrl(const QUrl &url)
{
    return urlOk(url);
}

std::optional<OutgoingRequest> httpFileRequest(const HttpSettings &settings, const FileSend &send,
                                               const QString &apiKey, QString *error)
{
    const QUrl url(settings.fileUrl.trimmed(), QUrl::StrictMode);
    if (!urlOk(url)) {
        *error = QStringLiteral("enter an https address for the photo (http only to localhost)");
        return std::nullopt;
    }
    OutgoingRequest request;
    request.url = url;
    QUrlQuery params(request.url);
    if (!send.fileName.isEmpty())
        params.addQueryItem(QStringLiteral("name"), send.fileName);
    request.url.setQuery(params);

    switch (bodyKind(settings.body)) {
    case Body::Kind::Base64:
        request.contentType = QByteArrayLiteral("application/x-www-form-urlencoded");
        request.body = send.imageBody; // already base64
        break;
    case Body::Kind::Multipart: {
        const QByteArray boundary = "----boundary" + QUuid::createUuid().toByteArray(QUuid::Id128);
        request.contentType = "multipart/form-data; boundary=" + boundary;
        const QByteArray jpeg = QByteArray::fromBase64(send.imageBody);
        request.body = "--" + boundary + "\r\nContent-Disposition: form-data; name=\""
                       + settings.fileField.toUtf8() + "\"; filename=\"" + send.fileName.toUtf8()
                       + "\"\r\nContent-Type: image/jpeg\r\n\r\n" + jpeg + "\r\n--" + boundary + "--\r\n";
        break;
    }
    case Body::Kind::Jpeg:
        request.contentType = QByteArrayLiteral("image/jpeg");
        request.body = QByteArray::fromBase64(send.imageBody);
        break;
    }
    addApiKey(&request, settings, apiKey);
    return request;
}

std::optional<OutgoingRequest> httpAnnotationRequest(const HttpSettings &settings,
                                                     const AnnotationSend &send, const QString &apiKey,
                                                     QString *error)
{
    if (settings.annotationUrl.trimmed().isEmpty()) {
        *error = QStringLiteral("this HTTP destination has no annotation address");
        return std::nullopt;
    }
    const QUrl url(settings.annotationUrl.trimmed(), QUrl::StrictMode);
    if (!urlOk(url)) {
        *error = QStringLiteral("the annotation address must be https (http only to localhost)");
        return std::nullopt;
    }
    OutgoingRequest request;
    request.url = url;
    QUrlQuery params(request.url);
    if (!send.annotationFileName.isEmpty())
        params.addQueryItem(QStringLiteral("name"), send.annotationFileName);
    if (send.overwrite)
        params.addQueryItem(QStringLiteral("overwrite"), QStringLiteral("true"));
    request.url.setQuery(params);
    request.contentType = QByteArrayLiteral("text/plain");
    request.body = send.annotationBody;
    addApiKey(&request, settings, apiKey);
    return request;
}

bool isRoboflowDatasetSlug(const QString &dataset)
{
    const QString slug = dataset.trimmed();
    if (slug.isEmpty() || slug.size() > 64)
        return false;
    for (const QChar c : slug) {
        const bool ok = c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_');
        if (!ok)
            return false;
    }
    return true;
}

QNetworkRequest roboflowListRequest(const QString &workspace, const QString &apiKey)
{
    // A workspace name is a single path segment, as a project's is
    const QString path = isRoboflowDatasetSlug(workspace) ? workspace.trimmed() : QString();
    QNetworkRequest request(QUrl(QStringLiteral("https://%1/%2").arg(QLatin1String(roboflowHost), path)));
    request.setRawHeader(QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + apiKey.trimmed().toUtf8());
    configureUploadNetworkRequest(&request);
    return request;
}

QString roboflowWorkspaceFrom(const QByteArray &reply)
{
    const QString workspace = QJsonDocument::fromJson(reply).object().value(QStringLiteral("workspace")).toString();
    return isRoboflowDatasetSlug(workspace) ? workspace : QString();
}

QVariantList roboflowProjectsFrom(const QByteArray &reply)
{
    const QJsonArray projects = QJsonDocument::fromJson(reply)
                                    .object()
                                    .value(QStringLiteral("workspace"))
                                    .toObject()
                                    .value(QStringLiteral("projects"))
                                    .toArray();
    QVariantList out;
    for (const QJsonValue &value : projects) {
        const QJsonObject project = value.toObject();
        if (project.value(QStringLiteral("type")).toString() != QLatin1String("object-detection"))
            continue;
        // "workspace/project": uploads name the project alone
        const QString dataset = project.value(QStringLiteral("id")).toString().section(QLatin1Char('/'), -1);
        if (!isRoboflowDatasetSlug(dataset))
            continue;
        const QString name = project.value(QStringLiteral("name")).toString();
        out.append(QVariantMap{{QStringLiteral("dataset"), dataset},
                               {QStringLiteral("name"), name.isEmpty() ? dataset : name},
                               {QStringLiteral("images"), project.value(QStringLiteral("images")).toInt()}});
    }
    return out;
}

std::optional<OutgoingRequest> roboflowFileRequest(const RoboflowSettings &settings, const FileSend &send,
                                                   const QString &apiKey, QString *error)
{
    if (!isRoboflowDatasetSlug(settings.dataset)) {
        *error = QStringLiteral("enter the Roboflow dataset (project) name");
        return std::nullopt;
    }
    if (apiKey.trimmed().isEmpty()) {
        *error = QStringLiteral("enter a Roboflow API key");
        return std::nullopt;
    }
    const QString split = normalizeRoboflowSplit(settings.split);

    QUrl url(QStringLiteral("https://%1/dataset/%2/upload")
                 .arg(QLatin1String(roboflowHost), settings.dataset.trimmed()));
    QUrlQuery params;
    if (!send.fileName.isEmpty())
        params.addQueryItem(QStringLiteral("name"), send.fileName);
    params.addQueryItem(QStringLiteral("split"), split);
    url.setQuery(params);

    OutgoingRequest request;
    request.url = url;
    // Base64 body is the public Upload API form when the client cannot build multipart
    request.contentType = QByteArrayLiteral("application/x-www-form-urlencoded");
    request.body = send.imageBody;
    request.headers.append({QByteArrayLiteral("Authorization"),
                            QByteArrayLiteral("Bearer ") + apiKey.trimmed().toUtf8()});
    return request;
}

std::optional<OutgoingRequest> roboflowAnnotationRequest(const RoboflowSettings &settings,
                                                         const AnnotationSend &send, const QString &apiKey,
                                                         QString *error)
{
    if (!isRoboflowDatasetSlug(settings.dataset)) {
        *error = QStringLiteral("enter the Roboflow dataset (project) name");
        return std::nullopt;
    }
    if (apiKey.trimmed().isEmpty()) {
        *error = QStringLiteral("enter a Roboflow API key");
        return std::nullopt;
    }
    if (send.remoteImageId.trimmed().isEmpty()) {
        *error = QStringLiteral("Roboflow did not return an image id for the annotation");
        return std::nullopt;
    }
    if (send.annotationBody.isEmpty()) {
        *error = QStringLiteral("the annotation is empty");
        return std::nullopt;
    }

    const QString name = send.annotationFileName.trimmed().isEmpty()
                             ? QStringLiteral("labels.txt")
                             : send.annotationFileName.trimmed();
    QUrl url(QStringLiteral("https://%1/dataset/%2/annotate/%3")
                 .arg(QLatin1String(roboflowHost), settings.dataset.trimmed(),
                      send.remoteImageId.trimmed()));
    QUrlQuery params;
    params.addQueryItem(QStringLiteral("name"), name);
    if (send.overwrite)
        params.addQueryItem(QStringLiteral("overwrite"), QStringLiteral("true"));
    url.setQuery(params);

    OutgoingRequest request;
    request.url = url;
    request.contentType = QByteArrayLiteral("application/json");
    request.body = send.annotationBody;
    request.headers.append({QByteArrayLiteral("Authorization"),
                            QByteArrayLiteral("Bearer ") + apiKey.trimmed().toUtf8()});
    return request;
}

std::optional<QByteArray> roboflowAnnotationBodyFromVoc(const QByteArray &vocXml,
                                                        const QMap<int, QString> &labelmap, QString *error)
{
    QDomDocument doc;
    if (!doc.setContent(vocXml)) {
        *error = QStringLiteral("annotation is not valid XML");
        return std::nullopt;
    }
    const QDomElement root = doc.documentElement();
    const QDomElement size = root.firstChildElement(QStringLiteral("size"));
    const int width = size.firstChildElement(QStringLiteral("width")).text().toInt();
    const int height = size.firstChildElement(QStringLiteral("height")).text().toInt();
    if (width <= 0 || height <= 0) {
        *error = QStringLiteral("annotation has no photo size");
        return std::nullopt;
    }

    QString yolo;
    QMap<int, QString> used;
    const QDomNodeList objects = root.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.count(); ++i) {
        const QDomElement object = objects.at(i).toElement();
        bool ok = false;
        const int classId = object.firstChildElement(QStringLiteral("name")).text().toInt(&ok);
        if (!ok || classId < 0)
            continue;
        const QDomElement box = object.firstChildElement(QStringLiteral("bndbox"));
        const double xmin = std::clamp(box.firstChildElement(QStringLiteral("xmin")).text().toDouble(), 0.0,
                                       double(width));
        const double xmax = std::clamp(box.firstChildElement(QStringLiteral("xmax")).text().toDouble(), 0.0,
                                       double(width));
        const double ymin = std::clamp(box.firstChildElement(QStringLiteral("ymin")).text().toDouble(), 0.0,
                                       double(height));
        const double ymax = std::clamp(box.firstChildElement(QStringLiteral("ymax")).text().toDouble(), 0.0,
                                       double(height));
        const double w = xmax - xmin;
        const double h = ymax - ymin;
        if (w <= 0 || h <= 0)
            continue;
        yolo += QStringLiteral("%1 %2 %3 %4 %5\n")
                    .arg(classId)
                    .arg(formatYoloNumber((xmin + w / 2) / width), formatYoloNumber((ymin + h / 2) / height),
                         formatYoloNumber(w / width), formatYoloNumber(h / height));
        if (labelmap.contains(classId))
            used.insert(classId, labelmap.value(classId));
        else
            used.insert(classId, unnamedClass(classId));
    }
    if (yolo.isEmpty()) {
        *error = QStringLiteral("annotation has no boxes with a class id");
        return std::nullopt;
    }

    QJsonObject map;
    for (auto it = used.begin(); it != used.end(); ++it)
        map.insert(QString::number(it.key()), it.value());
    const QJsonObject body{{QStringLiteral("annotationFile"), yolo}, {QStringLiteral("labelmap"), map}};
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QString unnamedClass(int classId)
{
    return QStringLiteral("class_%1").arg(classId);
}

QByteArray withServerClassNumbers(const QByteArray &vocXml, const QHash<int, int> &numbers)
{
    QDomDocument doc;
    if (!doc.setContent(vocXml))
        return vocXml;
    const QDomNodeList found = doc.documentElement().elementsByTagName(QStringLiteral("object"));
    QList<QDomElement> objects;
    for (int i = 0; i < found.count(); ++i)
        objects.append(found.at(i).toElement());
    bool renumbered = false;
    for (QDomElement object : std::as_const(objects)) {
        QDomElement name = object.firstChildElement(QStringLiteral("name"));
        bool ok = false;
        const int number = name.text().trimmed().toInt(&ok);
        // Nothing goes rather than a photo short of a box
        if (!ok || !numbers.contains(number))
            return QByteArray();
        if (numbers.value(number) == number)
            continue;
        name.firstChild().setNodeValue(QString::number(numbers.value(number)));
        renumbered = true;
    }
    // Untouched where the server's numbers are the project's own
    return renumbered ? doc.toByteArray() : vocXml;
}

std::optional<QByteArray> httpAnnotationBodyFromVoc(const QByteArray &vocXml,
                                                    const QMap<int, QString> &labelmap,
                                                    const QString &packId, QString *error)
{
    QDomDocument doc;
    if (!doc.setContent(vocXml)) {
        *error = QStringLiteral("annotation is not valid XML");
        return std::nullopt;
    }
    QDomElement root = doc.documentElement();
    if (root.isNull() || root.tagName() != QLatin1String("annotation")) {
        *error = QStringLiteral("annotation has no root");
        return std::nullopt;
    }

    // Drop device path (file:///storage/…); own servers must not see it.
    const QDomNodeList paths = root.elementsByTagName(QStringLiteral("path"));
    for (int i = paths.count() - 1; i >= 0; --i) {
        QDomNode pathNode = paths.at(i);
        pathNode.parentNode().removeChild(pathNode);
    }

    QDomElement source = root.firstChildElement(QStringLiteral("source"));
    if (source.isNull()) {
        source = doc.createElement(QStringLiteral("source"));
        const QDomElement filename = root.firstChildElement(QStringLiteral("filename"));
        if (!filename.isNull() && !filename.nextSibling().isNull())
            root.insertAfter(source, filename);
        else
            root.insertBefore(source, root.firstChild());
    }
    // Replace any existing <pack> so a re-send stays idempotent.
    QDomElement packEl = source.firstChildElement(QStringLiteral("pack"));
    if (packEl.isNull()) {
        packEl = doc.createElement(QStringLiteral("pack"));
        source.appendChild(packEl);
    }
    while (!packEl.firstChild().isNull())
        packEl.removeChild(packEl.firstChild());
    packEl.appendChild(doc.createTextNode(packId));

    const QDomNodeList objects = root.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.count(); ++i) {
        QDomElement object = objects.at(i).toElement();
        QDomElement name = object.firstChildElement(QStringLiteral("name"));
        if (name.isNull())
            continue;
        bool ok = false;
        const int classId = name.text().trimmed().toInt(&ok);
        if (!ok)
            continue;
        const QString label = labelmap.contains(classId) ? labelmap.value(classId) : unnamedClass(classId);
        while (!name.firstChild().isNull())
            name.removeChild(name.firstChild());
        name.appendChild(doc.createTextNode(label));
    }

    return doc.toByteArray();
}

QStringList availableIds()
{
    QStringList ids{QString::fromLatin1(noneId)};
    GcpDestination gcp;
    if (gcp.isConfigured())
        ids.append(QString::fromLatin1(gcpId));
    ids.append(QString::fromLatin1(httpId));
    ids.append(QString::fromLatin1(roboflowDatasetId));
    ids.append(QString::fromLatin1(huggingFaceDatasetId));
    ids.removeIf([](const QString &id) { return !isAllowedByBrand(id); });
    return ids;
}

bool hasOwnKeyTarget()
{
    const QStringList ids = availableIds();
    return std::any_of(ids.cbegin(), ids.cend(), [](const QString &id) {
        return id != QLatin1String(noneId) && id != QLatin1String(gcpId);
    });
}

bool isAllowedByBrand(const QString &id)
{
    const QString targets = QString::fromLatin1(Brand::uploadTargets());
    return targets.isEmpty() || id == QLatin1String(noneId)
           || targets.split(QLatin1Char(';')).contains(id);
}

std::unique_ptr<Interface> create(const QString &id)
{
    if (id == QLatin1String(gcpId) && isAllowedByBrand(id))
        return std::make_unique<GcpDestination>();
    if (id == QLatin1String(httpId))
        return createHttp({}, {}, {});
    if (id == QLatin1String(roboflowDatasetId))
        return createRoboflow({}, {});
    if (id == QLatin1String(huggingFaceDatasetId))
        return createHuggingFace({}, {});
    return std::make_unique<NoneDestination>();
}

std::unique_ptr<Interface> createHttp(const HttpSettings &settings, const QString &apiKey,
                                      const QString &annotationApiKey)
{
    if (!isAllowedByBrand(QString::fromLatin1(httpId)))
        return std::make_unique<NoneDestination>();
    // Two-arg callers omit annotationApiKey (null): same key on both requests. An explicit empty
    // string means the annotation request carries no key header.
    const QString annotationKey = annotationApiKey.isNull() ? apiKey : annotationApiKey;
    return std::make_unique<HttpDestination>(settings, apiKey, annotationKey);
}

std::unique_ptr<Interface> createRoboflow(const RoboflowSettings &settings, const QString &apiKey)
{
    if (!isAllowedByBrand(QString::fromLatin1(roboflowDatasetId)))
        return std::make_unique<NoneDestination>();
    return std::make_unique<RoboflowDestination>(settings, apiKey);
}

std::unique_ptr<Interface> createHuggingFace(const HuggingFaceSettings &settings, const QString &token)
{
    if (!isAllowedByBrand(QString::fromLatin1(huggingFaceDatasetId)))
        return std::make_unique<NoneDestination>();
    return std::make_unique<HuggingFaceDestination>(settings, token);
}

bool isPublishableRoboflowKey(const QString &apiKey)
{
    return apiKey.trimmed().startsWith(QLatin1String("rf_"));
}

bool isRoboflowAlreadyAnnotated(int httpStatus, const QByteArray &body)
{
    if (httpStatus != httpConflict)
        return false;
    const QJsonValue error = QJsonDocument::fromJson(body).object().value(QStringLiteral("error"));
    const QString message = error.isObject()
                                ? error.toObject().value(QStringLiteral("message")).toString()
                                : error.toString();
    return message.contains(QStringLiteral("already annotated"));
}

QString nextSendRowStatus(const QString &current, bool photoAnswer, bool success)
{
    if (current == QLatin1String(rowFail))
        return QString::fromLatin1(rowFail);
    if (!success)
        return QString::fromLatin1(rowFail);
    return QString::fromLatin1(photoAnswer ? rowPhotoOk : rowDone);
}

QString fileNameWithoutUser(const QString &fileName, const QString &userName)
{
    if (userName.isEmpty())
        return fileName;
    const QString token = QLatin1Char('_') + userName;
    const int at = fileName.indexOf(token);
    if (at <= 0)
        return fileName;
    return fileName.left(at) + fileName.mid(at + token.size());
}

QString fileNameWithResizedSide(const QString &fileName, const QSize &original, const QSize &box)
{
    if (original.isEmpty() || box.isEmpty())
        return fileName;
    const QSize resized = original.scaled(box, Qt::KeepAspectRatio);
    const QString from = QString::number(qMin(original.width(), original.height()));
    const QString to = QString::number(qMin(resized.width(), resized.height()));
    // Replace only the dimension segment generateFileNameWithAnnotations wrote: the last
    // "_<side>" followed by "_" or "." (so IMG_3024_…_3024_… hits the second 3024, not the base).
    const QRegularExpression side(
        QStringLiteral("_%1(?=[_.])").arg(QRegularExpression::escape(from)));
    QRegularExpressionMatchIterator it = side.globalMatch(fileName);
    QRegularExpressionMatch match;
    while (it.hasNext())
        match = it.next();
    if (!match.hasMatch())
        return fileName;
    return fileName.left(match.capturedStart()) + QLatin1Char('_') + to
           + fileName.mid(match.capturedEnd());
}

void configureUploadNetworkRequest(QNetworkRequest *request)
{
    if (!request)
        return;
    request->setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request->setTransferTimeout(uploadTransferTimeoutMs);
    // A redirect would carry the photo and the key to a host the user did not agree to
    request->setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                          QNetworkRequest::ManualRedirectPolicy);
}

bool isRetryableUploadNetworkError(QNetworkReply::NetworkError error, const QString &errorString,
                                   bool transferTimedOut)
{
    if (error == QNetworkReply::NoError)
        return false;
    if (transferTimedOut)
        return true;
    if (error == QNetworkReply::RemoteHostClosedError || error == QNetworkReply::ProtocolFailure
        || error == QNetworkReply::TemporaryNetworkFailureError
        || error == QNetworkReply::TimeoutError)
        return true;
    // Qt sometimes reports the same failure as UnknownNetworkError with this text
    const QString lower = errorString.toLower();
    return lower.contains(QLatin1String("connection closed"))
           || lower.contains(QLatin1String("protocol failure"))
           || lower.contains(QLatin1String("header compression"));
}

bool isUploadTransferTimeout(const QNetworkReply *reply)
{
    return reply && reply->property(uploadTransferTimedOutProperty).toBool();
}

bool isUploadRedirectStatus(int httpStatus)
{
    constexpr int httpRedirectMin = 300;
    constexpr int httpRedirectMaxExclusive = 400;
    return httpStatus >= httpRedirectMin && httpStatus < httpRedirectMaxExclusive;
}

bool isSameServer(const QUrl &first, const QUrl &second)
{
    const auto port = [](const QUrl &url) {
        return url.port(url.scheme() == QLatin1String("https") ? 443 : 80);
    };
    return first.scheme() == second.scheme() && first.host() == second.host() && port(first) == port(second);
}

QString withoutQueries(const QString &text)
{
    static const QRegularExpression query(QStringLiteral("\\?[^\\s\"'<>]*=[^\\s\"'<>]*"));
    return QString(text).remove(query);
}

QString uploadFailureComment(QNetworkReply::NetworkError error, const QString &errorString,
                             bool transferTimedOut, int httpStatus)
{
    if (isUploadRedirectStatus(httpStatus))
        return QStringLiteral("the server redirected the upload — not followed");
    if (transferTimedOut || error == QNetworkReply::TimeoutError)
        return QStringLiteral("Timed out — try again");
    if (!errorString.isEmpty())
        return withoutQueries(errorString);
    return QStringLiteral("Upload failed");
}

QSharedPointer<std::function<void()>> makeUploadRetryRun(
    std::function<void(const QSharedPointer<std::function<void()>> &run)> body)
{
    const auto run = QSharedPointer<std::function<void()>>::create();
    *run = [body = std::move(body), run]() { body(run); };
    return run;
}

void clearUploadRetryRun(const QSharedPointer<std::function<void()>> &run)
{
    if (run)
        *run = {};
}

namespace {

bool isUnsafeFileNameChar(QChar c)
{
    // Path / Windows-reserved only; keep spaces (GCP name parsers may rely on them).
    if (c.isNull() || c.unicode() < 0x20)
        return true;
    switch (c.unicode()) {
    case '/':
    case '\\':
    case ':':
    case '*':
    case '?':
    case '"':
    case '<':
    case '>':
    case '|':
        return true;
    default:
        return false;
    }
}

QString replaceUnsafeFileNameChars(const QString &text)
{
    QString out;
    out.reserve(text.size());
    bool lastWasDash = false;
    for (const QChar c : text) {
        if (isUnsafeFileNameChar(c)) {
            if (!lastWasDash && !out.isEmpty()) {
                out.append(QLatin1Char('-'));
                lastWasDash = true;
            }
            continue;
        }
        out.append(c);
        lastWasDash = false;
    }
    while (out.endsWith(QLatin1Char('-')))
        out.chop(1);
    return out;
}

} // namespace

QString sanitizeClassNameForFile(const QString &className)
{
    return replaceUnsafeFileNameChars(className.trimmed());
}

namespace {

bool transformationSwapsAxes(QImageIOHandler::Transformations transform)
{
    // Values 4–7 are the 90° / 270° Orientation cases (see QImageIOHandler::Transformation).
    const int value = int(transform);
    return value == int(QImageIOHandler::TransformationRotate90)
           || value == int(QImageIOHandler::TransformationMirrorAndRotate90)
           || value == int(QImageIOHandler::TransformationFlipAndRotate90)
           || value == int(QImageIOHandler::TransformationRotate270);
}

} // namespace

QImage readImageUpright(const QString &imagePath)
{
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    return reader.read();
}

QSize imageSizeStored(const QString &imagePath)
{
    QImageReader reader(imagePath);
    return reader.size();
}

QSize imageSizeUpright(const QString &imagePath)
{
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (!size.isValid())
        return readImageUpright(imagePath).size();
    // QImageReader::size() is the stored size even when autoTransform is on; swap for 90°/270°.
    if (transformationSwapsAxes(reader.transformation()))
        size.transpose();
    return size;
}

QByteArray jpegBytesWithoutMetadata(const QString &imagePath, int quality, const QSize &box)
{
    // Upright pixels: EXIF Orientation is applied on decode and stripped by the re-encode.
    QImage image = readImageUpright(imagePath);
    if (image.isNull())
        return {};
    if (!box.isEmpty() && image.size() != box)
        image = image.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const int clamped = std::clamp(quality, PhotoDefaults::minJpegQuality,
                                   PhotoDefaults::maxJpegQuality);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly))
        return {};
    // QImage::save writes a fresh JPEG without EXIF/GPS/APP1 from the source file.
    if (!image.save(&buffer, "JPG", clamped))
        return {};
    return bytes;
}

QString sanitizeUploadFileName(const QString &fileName, const QString &fallbackExtension)
{
    // Replace path separators in the whole name (a class "/" must not split the path)
    QString cleaned = replaceUnsafeFileNameChars(fileName.trimmed());
    while (cleaned.endsWith(QLatin1Char('.')))
        cleaned.chop(1);

    QString extension = QFileInfo(cleaned).suffix();
    QString stem = extension.isEmpty() ? cleaned : QFileInfo(cleaned).completeBaseName();
    stem = replaceUnsafeFileNameChars(stem);
    if (stem.isEmpty())
        stem = QStringLiteral("photo");

    QString ext = extension.trimmed().toLower();
    if (ext.isEmpty()) {
        ext = fallbackExtension.trimmed().toLower();
        if (ext.startsWith(QLatin1Char('.')))
            ext = ext.mid(1);
        if (ext.isEmpty())
            ext = QStringLiteral("jpg");
    }
    ext = replaceUnsafeFileNameChars(ext);
    if (ext.isEmpty())
        ext = QStringLiteral("jpg");

    return stem + QLatin1Char('.') + ext;
}

bool photoNeedsSend(const SendSelectionState &state)
{
    return classifySendReason(state) != SendReason::None;
}

SendReason classifySendReason(const SendSelectionState &state)
{
    // Never sent (both statuses unset / SQL NULL)
    if (state.sendFileStatus == statusUnset && state.sendAnnotationStatus == statusUnset)
        return SendReason::NeverSent;

    const auto attemptFailed = [](int status) {
        return status == statusRescheduled || status == statusFailed;
    };
    if (attemptFailed(state.sendFileStatus) || attemptFailed(state.sendAnnotationStatus))
        return SendReason::FailedEarlier;

    // Photo arrived but annotation was never finished — retry the incomplete send
    if (state.sendFileStatus == statusSucceeded && state.sendAnnotationStatus == statusUnset)
        return SendReason::BoxesNotSent;

    // Boxes changed after the last good annotation send. Files.UpdateDate (capture time) is ignored.
    if (state.boxesUpdateDate.isValid() && state.sendAnnotationStatus == statusSucceeded
        && state.sendAnnotationDate.isValid()
        && state.boxesUpdateDate > state.sendAnnotationDate) {
        return SendReason::BoxesChanged;
    }

    Q_UNUSED(state.filesUpdateDate);
    return SendReason::None;
}

void addSendReason(SendBreakdownCounts &counts, SendReason reason)
{
    switch (reason) {
    case SendReason::NeverSent:
        ++counts.neverSent;
        break;
    case SendReason::FailedEarlier:
        ++counts.failedEarlier;
        break;
    case SendReason::BoxesNotSent:
        ++counts.boxesNotSent;
        break;
    case SendReason::BoxesChanged:
        ++counts.boxesChanged;
        break;
    case SendReason::None:
        break;
    }
}

QString formatSendBreakdown(const SendBreakdownCounts &counts)
{
    QStringList parts;
    if (counts.neverSent > 0) {
        parts.append(QCoreApplication::translate("UploadDestination", "%1 new")
                         .arg(counts.neverSent));
    }
    if (counts.failedEarlier > 0) {
        parts.append(QCoreApplication::translate("UploadDestination", "%1 failed earlier")
                         .arg(counts.failedEarlier));
    }
    if (counts.boxesNotSent > 0) {
        parts.append(QCoreApplication::translate("UploadDestination", "%1 boxes not sent")
                         .arg(counts.boxesNotSent));
    }
    if (counts.boxesChanged > 0) {
        parts.append(QCoreApplication::translate("UploadDestination", "%1 boxes changed")
                         .arg(counts.boxesChanged));
    }
    return parts.join(QCoreApplication::translate("UploadDestination", " · "));
}

QString normalizeRoboflowSplit(const QString &split)
{
    QString next = split.trimmed().toLower();
    if (next == QLatin1String("val") || next == QLatin1String("validation"))
        next = QStringLiteral("valid");
    if (next != QLatin1String("train") && next != QLatin1String("valid")
        && next != QLatin1String("test")) {
        next = QStringLiteral("train");
    }
    return next;
}

bool isKnownPhotoSize(const QString &size)
{
    return size == QLatin1String(photoSizeOriginal) || size == QLatin1String(photoSize2048)
           || size == QLatin1String(photoSize1024);
}

int photoSizeSide(const QString &size)
{
    if (size == QLatin1String(photoSize2048))
        return photoSide2048;
    if (size == QLatin1String(photoSize1024))
        return photoSide1024;
    return 0;
}

QString photoSizeLabel(const QString &photoSize)
{
    if (photoSize == QLatin1String(photoSize2048))
        return QCoreApplication::translate("UploadDestination", "2048 px");
    if (photoSize == QLatin1String(photoSize1024))
        return QCoreApplication::translate("UploadDestination", "1024 px");
    return QCoreApplication::translate("UploadDestination", "original");
}

bool isFatalUploadFailure(QNetworkReply::NetworkError error, int httpStatus,
                          const QString &errorString, bool missingConsent)
{
    if (missingConsent)
        return true;
    if (httpStatus == httpUnauthorized || httpStatus == httpForbidden)
        return true;
    if (error == QNetworkReply::AuthenticationRequiredError
        || error == QNetworkReply::ContentAccessDenied)
        return true;
    // No network / DNS — will repeat for every photo
    if (error == QNetworkReply::HostNotFoundError
        || error == QNetworkReply::ConnectionRefusedError
        || error == QNetworkReply::TemporaryNetworkFailureError
        || error == QNetworkReply::NetworkSessionFailedError)
        return true;
    // UnknownNetworkError is fatal only when it is not the retryable HTTP/2 drop class
    if (error == QNetworkReply::UnknownNetworkError
        && !isRetryableUploadNetworkError(error, errorString)) {
        const QString lower = errorString.toLower();
        if (lower.contains(QLatin1String("network unreachable"))
            || lower.contains(QLatin1String("name or service not known"))
            || lower.contains(QLatin1String("nodename nor servname"))
            || lower.contains(QLatin1String("network down"))
            || lower.contains(QLatin1String("no route to host"))) {
            return true;
        }
    }
    return false;
}

QString fatalUploadMessage(FatalStopKind kind, const QString &host,
                           const QString &destinationName, const QString &configurationReason,
                           const QString &errorString)
{
    QString base;
    switch (kind) {
    case FatalStopKind::MissingConsent:
        base = host.isEmpty()
                   ? QCoreApplication::translate("UploadDestination", "Agree in Settings to send photos before uploading.")
                   : QCoreApplication::translate("UploadDestination", "Agree in Settings to send photos to %1").arg(host);
        break;
    case FatalStopKind::NeedsRegistration:
        base = !configurationReason.isEmpty()
                   ? configurationReason
                   : QCoreApplication::translate("UploadDestination", "Register with email and invite before sending.");
        break;
    case FatalStopKind::Configuration:
        base = !configurationReason.isEmpty() ? configurationReason
               : !errorString.isEmpty()       ? errorString
                                              : QCoreApplication::translate("UploadDestination", "Upload is not configured.");
        break;
    case FatalStopKind::Auth:
        if (!destinationName.isEmpty())
            base = QCoreApplication::translate("UploadDestination", "%1 rejected the key — check it in Settings").arg(destinationName);
        else if (host.contains(QLatin1String("huggingface"), Qt::CaseInsensitive))
            base = QCoreApplication::translate("HuggingFace::Uploader",
                                               "Hugging Face refused the token. It needs write access to the dataset.");
        else if (host.contains(QLatin1String("roboflow"), Qt::CaseInsensitive))
            base = QCoreApplication::translate("UploadDestination", "Roboflow rejected the API key — check it in Settings.");
        else if (!host.isEmpty())
            base = QCoreApplication::translate("UploadDestination", "%1 rejected the request (authorisation) — check the key in Settings.")
                       .arg(host);
        else
            base = QCoreApplication::translate("UploadDestination", "The destination rejected the key — check it in Settings");
        break;
    case FatalStopKind::Network:
        base = QCoreApplication::translate("UploadDestination", "No network — check the connection and try again");
        break;
    }
    if (kind == FatalStopKind::Auth || destinationName.isEmpty())
        return base;
    return QStringLiteral("%1: %2").arg(destinationName, base);
}

QString fatalUploadMessage(QNetworkReply::NetworkError error, int httpStatus,
                           const QString &errorString, bool missingConsent, const QString &host,
                           const QString &destinationName)
{
    if (missingConsent)
        return fatalUploadMessage(FatalStopKind::MissingConsent, host, destinationName);
    if (httpStatus == httpUnauthorized || httpStatus == httpForbidden
        || error == QNetworkReply::AuthenticationRequiredError
        || error == QNetworkReply::ContentAccessDenied) {
        return fatalUploadMessage(FatalStopKind::Auth, host, destinationName);
    }
    if (error == QNetworkReply::HostNotFoundError
        || error == QNetworkReply::ConnectionRefusedError
        || error == QNetworkReply::TemporaryNetworkFailureError
        || error == QNetworkReply::NetworkSessionFailedError
        || (error == QNetworkReply::UnknownNetworkError
            && !isRetryableUploadNetworkError(error, errorString))) {
        return fatalUploadMessage(FatalStopKind::Network, host, destinationName);
    }
    if (!errorString.isEmpty())
        return errorString;
    return QCoreApplication::translate("UploadDestination", "Upload stopped after a repeated error.");
}

QString apiKeyFingerprint(const QString &apiKey)
{
    if (apiKey.isEmpty())
        return {};
    const QByteArray digest =
        QCryptographicHash::hash(apiKey.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QString::fromLatin1(digest.left(8));
}

QString destinationIdentity(const QString &destinationId, const QString &target,
                            const QString &splitOrAnnotationUrl, const QString &bodyFormat,
                            const QString &apiKey)
{
    if (destinationId.isEmpty() || destinationId == QLatin1String(noneId))
        return QString::fromLatin1(noneId);
    if (destinationId == QLatin1String(gcpId))
        return QString::fromLatin1(gcpId);
    if (destinationId == QLatin1String(roboflowDatasetId)) {
        const QString split = normalizeRoboflowSplit(splitOrAnnotationUrl);
        return QString::fromLatin1(roboflowDatasetId) + QLatin1Char('|')
               + target.trimmed().toLower() + QLatin1Char('|') + split + QLatin1Char('|')
               + apiKeyFingerprint(apiKey);
    }
    if (destinationId == QLatin1String(huggingFaceDatasetId)) {
        return QString::fromLatin1(huggingFaceDatasetId) + QLatin1Char('|')
               + target.trimmed().toLower() + QLatin1Char('|') + apiKeyFingerprint(apiKey);
    }
    if (destinationId == QLatin1String(httpId)) {
        return QString::fromLatin1(httpId) + QLatin1Char('|') + target.trimmed() + QLatin1Char('|')
               + splitOrAnnotationUrl.trimmed() + QLatin1Char('|') + bodyFormat.trimmed()
               + QLatin1Char('|') + apiKeyFingerprint(apiKey);
    }
    return destinationId;
}

QList<DestinationChoice> buildSendDestinationChoices(
    const QString &packId, int photoCount, bool packSetUp, const QString &ownDestinationId,
    const QString &ownLabel, const QString &ownIdentity,
    const QList<DestinationChoice> &otherSetUpChoices, const QString &bundledPackId,
    const QString &ownPhotoSize, int ownImageQuality, const QString &ownPackName,
    const QString &ownRoboflowSplit)
{
    Q_UNUSED(photoCount);
    QList<DestinationChoice> choices;
    QSet<QString> seen;
    const bool dropBundledOnly =
        packPhotosDroppedByBundledOnlyDestination(packId, bundledPackId);
    const QString resolvedOwnSize = isKnownPhotoSize(ownPhotoSize)
                                        ? ownPhotoSize
                                        : QString::fromLatin1(photoSizeOriginal);
    const QString resolvedOwnName = ownPackName.isEmpty() ? packId : ownPackName;

    const bool ownUsable =
        packSetUp
        && !(dropBundledOnly && restrictsUploadToBundledPack(ownDestinationId));

    // One dropdown entry per destination identity. Photo size / quality are chosen on the
    // send-sheet row (defaults from the source pack), not as destination variants.
    DestinationChoice own;
    if (ownUsable) {
        own.ownerPackId = packId;
        own.ownerPackName = resolvedOwnName;
        own.destinationId = ownDestinationId;
        own.label = ownLabel;
        own.identity = ownIdentity.isEmpty()
                           ? destinationIdentity(ownDestinationId, QString())
                           : ownIdentity;
        own.photoSize = resolvedOwnSize;
        own.imageQuality = ownImageQuality;
        own.roboflowSplit = ownRoboflowSplit;
        own.shortText = own.label;
        own.text = own.shortText;
        seen.insert(own.identity);
    } else if (packSetUp && dropBundledOnly
               && restrictsUploadToBundledPack(ownDestinationId)) {
        own.destinationId = QString::fromLatin1(noneId);
        own.label = QCoreApplication::translate(
            "UploadDestination", "%1 cloud (GCP) does not accept this pack")
            .arg(QString::fromUtf8(Brand::displayName()));
        own.identity = QString::fromLatin1(noneId);
        own.shortText = own.label;
        own.text = own.shortText;
        seen.insert(own.identity);
    } else {
        own.destinationId = QString::fromLatin1(noneId);
        own.label = QCoreApplication::translate("UploadDestination", "None");
        own.identity = QString::fromLatin1(noneId);
        own.shortText = own.label;
        own.text = own.shortText;
        seen.insert(own.identity);
    }
    choices.append(own);

    for (DestinationChoice other : otherSetUpChoices) {
        if (other.ownerPackId == packId || other.ownerPackId.isEmpty())
            continue;
        if (dropBundledOnly && restrictsUploadToBundledPack(other.destinationId))
            continue;
        if (other.identity.isEmpty())
            continue;
        if (seen.contains(other.identity))
            continue;
        seen.insert(other.identity);
        other.shortText = other.label;
        other.text = other.shortText;
        other.detailText.clear();
        choices.append(other);
    }
    return choices;
}

QString resolveUploadPackId(const QString &annotationPackId, const QString &overrideOwnerPackId,
                            const std::function<bool(const QString &packId)> &isSetUp)
{
    Q_UNUSED(annotationPackId);
    // Empty owner means skip (sheet "not set up" / GCP-refused row). Callers that want the
    // annotation pack's own destination pass that pack id as the override.
    if (overrideOwnerPackId.isEmpty())
        return {};
    if (isSetUp && !isSetUp(overrideOwnerPackId))
        return {};
    return overrideOwnerPackId;
}

QString ownerPackIdFromDestinationChoice(const QVariant &choice)
{
    if (choice.typeId() == QMetaType::QVariantMap)
        return choice.toMap().value(QStringLiteral("ownerPackId")).toString();
    return choice.toString();
}

QList<PackSendRow> buildPackSendRows(
    const QList<PackSendPhoto> &photos,
    const std::function<QString(const QString &packId)> &destinationForPack,
    const std::function<QString(const QString &packId)> &labelForPack,
    const std::function<bool(const QString &packId)> &isSetUp,
    const std::function<QString(const QString &packId)> &packName,
    const QString &activePackId)
{
    QMap<QString, PackSendRow> byPack;
    QStringList order;
    for (const PackSendPhoto &photo : photos) {
        const QString packId = photo.packId;
        if (!byPack.contains(packId)) {
            PackSendRow row;
            row.packId = packId;
            row.packName = packName ? packName(packId) : packId;
            row.destinationId = destinationForPack ? destinationForPack(packId) : QString();
            row.destinationLabel = labelForPack ? labelForPack(packId) : QString();
            row.setUp = isSetUp ? isSetUp(packId) : false;
            // Default tick every set-up pack; UploadManager clears rows that are not sendable
            // (no consent, GCP refused, not offered).
            row.checked = row.setUp;
            if (row.destinationLabel.isEmpty())
                row.destinationLabel = row.setUp ? row.destinationId
                                                 : QStringLiteral("not set up");
            byPack.insert(packId, row);
            order.append(packId);
        }
        byPack[packId].photoCount += 1;
    }
    QList<PackSendRow> rows;
    rows.reserve(order.size());
    // Active pack first so its row is visible without scrolling when the list is long.
    if (!activePackId.isEmpty() && byPack.contains(activePackId)) {
        rows.append(byPack.value(activePackId));
        order.removeAll(activePackId);
    }
    for (const QString &id : order)
        rows.append(byPack.value(id));
    return rows;
}

void applyPhotoSizeToSettings(int *imageWidth, int *imageHeight, const QString &photoSize)
{
    if (!imageWidth || !imageHeight)
        return;
    const int side = photoSizeSide(photoSize);
    if (side <= 0)
        return;
    *imageWidth = side;
    *imageHeight = side;
}

QSize annotationSizeAfterResize(QSize original, QSize targetBox)
{
    if (original.isEmpty() || targetBox.isEmpty())
        return original;
    return original.scaled(targetBox, Qt::KeepAspectRatio);
}

QList<PackSendPhoto> filterPhotosForSend(const QList<PackSendPhoto> &photos,
                                         const QSet<QString> &checkedPackIds,
                                         const std::function<bool(const QString &packId)> &isSendable)
{
    QList<PackSendPhoto> kept;
    for (const PackSendPhoto &photo : photos) {
        if (!checkedPackIds.contains(photo.packId))
            continue;
        if (isSendable && !isSendable(photo.packId))
            continue;
        kept.append(photo);
    }
    return kept;
}

}
