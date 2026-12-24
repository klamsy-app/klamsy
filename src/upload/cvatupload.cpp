#include "cvatupload.h"

#include "uploaddestination.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QSharedPointer>
#include <QTimer>

namespace Cvat {

namespace {

constexpr int httpSuccessMin = 200;
constexpr int httpSuccessMaxExclusive = 300;
constexpr int httpNotFound = 404;
constexpr int imageQuality = 95; // of the copy CVAT shows while annotating
constexpr int projectPageSize = 100;
constexpr int labelPageSize = 500;
constexpr int maxPolls = 150;
constexpr int maxServerMessage = 200;

QByteArray compactJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject jsonObject(const QByteArray &data)
{
    return QJsonDocument::fromJson(data).object();
}

QHttpPart formPart(const QString &name, const QByteArray &value, const QString &fileName = QString())
{
    QHttpPart part;
    QString disposition = QStringLiteral("form-data; name=\"%1\"").arg(name);
    if (!fileName.isEmpty()) {
        disposition += QStringLiteral("; filename=\"%1\"").arg(fileName);
        part.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("image/jpeg"));
    }
    part.setHeader(QNetworkRequest::ContentDispositionHeader, disposition);
    part.setBody(value);
    return part;
}

} // namespace

Uploader::Uploader(QNetworkAccessManager *network, const QUrl &server, const QString &token,
                   const QString &organization, const QString &projectName,
                   const QStringList &labels, QObject *parent)
    : QObject(parent), m_network(network), m_server(server), m_token(token),
      m_organization(organization), m_projectName(projectName), m_labels(labels)
{
}

QNetworkRequest Uploader::request(const QString &path, const QString &query) const
{
    QUrl url = m_server;
    QString base = url.path();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    url.setPath(base + path);
    if (!query.isEmpty())
        url.setQuery(query, QUrl::StrictMode);
    QNetworkRequest out(url);
    out.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    if (!m_organization.isEmpty())
        out.setRawHeader("X-Organization", m_organization.toUtf8());
    // A redirect would carry the token somewhere the user did not allow
    out.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    out.setTransferTimeout(UploadDestination::uploadTransferTimeoutMs);
    return out;
}

void Uploader::send(const QByteArray &verb, QNetworkRequest request, const QByteArray &body,
                    const Reply &onSuccess, QHttpMultiPart *parts, bool isRetry)
{
    if (!parts && !body.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply *reply = parts ? m_network->post(request, parts)
                                 : m_network->sendCustomRequest(request, verb, body);
    if (parts)
        parts->setParent(reply);
    const auto clock = QSharedPointer<QElapsedTimer>::create();
    clock->start();
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, clock, verb, request, body, onSuccess, isRetry]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto error = reply->error();
        const bool timedOut = error == QNetworkReply::OperationCanceledError
                              && clock->elapsed() >= UploadDestination::uploadTransferTimeoutMs;
        // Only reading is repeated: a repeated POST could make a second project, task or photo
        if (!isRetry && verb == "GET"
            && UploadDestination::isRetryableUploadNetworkError(error, reply->errorString(), timedOut)) {
            send(verb, request, body, onSuccess, nullptr, true);
            return;
        }
        const QByteArray answer = reply->readAll();
        if (status >= httpSuccessMin && status < httpSuccessMaxExclusive
            && error == QNetworkReply::NoError) {
            onSuccess(answer);
            return;
        }
        QString server = QString::fromUtf8(answer).simplified();
        server.replace(m_token, QStringLiteral("***"));
        server.truncate(maxServerMessage);
        QString message;
        if (status == UploadDestination::httpUnauthorized || status == UploadDestination::httpForbidden)
            message = QStringLiteral("CVAT refused the token. It needs write access.");
        else if (status == httpNotFound)
            message = QStringLiteral("This does not look like a CVAT server. Check the address.");
        else if (UploadDestination::isUploadRedirectStatus(status))
            message = QStringLiteral("The server redirects. Enter its final https address.");
        else if (status > 0)
            message = QStringLiteral("CVAT answered %1 %2").arg(status).arg(server).trimmed();
        else
            message = UploadDestination::uploadFailureComment(error, reply->errorString(), timedOut, status);
        fail(message, status, error);
    });
}

void Uploader::add(const QList<Photo> &photos, const Done &done)
{
    m_done = done;
    if (!m_failure.message.isEmpty()) {
        fail(m_failure.message, m_failure.httpStatus, m_failure.networkError);
        return;
    }
    if (!UploadDestination::isAllowedUploadUrl(m_server)) {
        fail(QStringLiteral("The CVAT address has to start with https://"));
        return;
    }
    if (m_taskId) {
        uploadFiles(photos);
        return;
    }
    findProject([this, photos](const QByteArray &) {
        readLabels([this, photos](const QByteArray &) {
            createTask([this, photos](const QByteArray &) { uploadFiles(photos); });
        });
    });
}

void Uploader::findProject(const Reply &onReady)
{
    const QString query = QStringLiteral("page_size=%1&search=%2")
                              .arg(projectPageSize)
                              .arg(QString::fromLatin1(QUrl::toPercentEncoding(m_projectName)));
    send("GET", request(QStringLiteral("/api/projects"), query), {},
         [this, onReady](const QByteArray &data) {
             const QJsonArray found = jsonObject(data).value(QStringLiteral("results")).toArray();
             for (const QJsonValue &project : found) {
                 if (project[QStringLiteral("name")].toString() == m_projectName) {
                     m_projectId = project[QStringLiteral("id")].toInt();
                     onReady({});
                     return;
                 }
             }
             createProject(onReady);
         });
}

void Uploader::createProject(const Reply &onReady)
{
    QJsonArray labels;
    for (const QString &label : std::as_const(m_labels))
        labels.append(QJsonObject{{QStringLiteral("name"), label},
                                  {QStringLiteral("type"), QStringLiteral("rectangle")}});
    send("POST", request(QStringLiteral("/api/projects")),
         compactJson({{QStringLiteral("name"), m_projectName}, {QStringLiteral("labels"), labels}}),
         [this, onReady](const QByteArray &data) {
             m_projectId = jsonObject(data).value(QStringLiteral("id")).toInt();
             if (!m_projectId) {
                 fail(QStringLiteral("CVAT did not return the new project."));
                 return;
             }
             onReady({});
         });
}

void Uploader::readLabels(const Reply &onReady)
{
    const QString query = QStringLiteral("page_size=%1&project_id=%2").arg(labelPageSize).arg(m_projectId);
    send("GET", request(QStringLiteral("/api/labels"), query), {},
         [this, onReady](const QByteArray &data) {
             const QJsonArray found = jsonObject(data).value(QStringLiteral("results")).toArray();
             for (const QJsonValue &label : found)
                 m_labelIds.insert(label[QStringLiteral("name")].toString(),
                                   label[QStringLiteral("id")].toInt());
             for (const QString &label : std::as_const(m_labels)) {
                 if (!m_labelIds.contains(label)) {
                     fail(QStringLiteral("The CVAT project %1 has no class %2.").arg(m_projectName, label));
                     return;
                 }
             }
             onReady({});
         });
}

void Uploader::createTask(const Reply &onReady)
{
    const QString name = QStringLiteral("Klamsy ")
                         + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    send("POST", request(QStringLiteral("/api/tasks")),
         compactJson({{QStringLiteral("name"), name}, {QStringLiteral("project_id"), m_projectId}}),
         [this, onReady](const QByteArray &data) {
             m_taskId = jsonObject(data).value(QStringLiteral("id")).toInt();
             if (!m_taskId) {
                 fail(QStringLiteral("CVAT did not return the new task."));
                 return;
             }
             QNetworkRequest start = request(QStringLiteral("/api/tasks/%1/data/").arg(m_taskId));
             start.setRawHeader("Upload-Start", "true");
             send("POST", start, {}, onReady);
         });
}

void Uploader::uploadFiles(const QList<Photo> &photos)
{
    auto *parts = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    parts->append(formPart(QStringLiteral("image_quality"), QByteArray::number(imageQuality)));
    for (int i = 0; i < photos.size(); ++i) {
        parts->append(formPart(QStringLiteral("client_files[%1]").arg(i), photos.at(i).jpeg,
                               photos.at(i).fileName));
    }
    QNetworkRequest upload = request(QStringLiteral("/api/tasks/%1/data/").arg(m_taskId));
    upload.setRawHeader("Upload-Multiple", "true");
    QList<Photo> kept = photos;
    for (Photo &photo : kept)
        photo.jpeg.clear();
    send("POST", upload, {}, [this, kept](const QByteArray &) {
        m_sent += kept;
        succeed();
    }, parts);
}

void Uploader::finish(const Done &done)
{
    m_done = done;
    if (!m_failure.message.isEmpty()) {
        fail(m_failure.message, m_failure.httpStatus, m_failure.networkError);
        return;
    }
    if (m_sent.isEmpty()) {
        succeed();
        return;
    }
    QJsonArray order;
    for (const Photo &photo : std::as_const(m_sent))
        order.append(photo.fileName);
    QNetworkRequest close = request(QStringLiteral("/api/tasks/%1/data/").arg(m_taskId));
    close.setRawHeader("Upload-Finish", "true");
    send("POST", close,
         compactJson({{QStringLiteral("image_quality"), imageQuality},
                      {QStringLiteral("sorting_method"), QStringLiteral("predefined")},
                      {QStringLiteral("upload_file_order"), order}}),
         [this](const QByteArray &data) {
             const QString id = jsonObject(data).value(QStringLiteral("rq_id")).toString();
             if (id.isEmpty()) {
                 fail(QStringLiteral("CVAT did not say how to follow the upload."));
                 return;
             }
             m_pollsLeft = maxPolls;
             poll(id);
         });
}

void Uploader::poll(const QString &requestId)
{
    // request() encodes the path, so the id goes in as it is
    send("GET", request(QStringLiteral("/api/requests/") + requestId), {},
         [this, requestId](const QByteArray &data) {
             const QJsonObject state = jsonObject(data);
             const QString status = state.value(QStringLiteral("status")).toString();
             if (status == QLatin1String("finished")) {
                 readFrames();
             } else if (status == QLatin1String("failed")) {
                 QString why = state.value(QStringLiteral("message")).toString();
                 why.truncate(maxServerMessage);
                 fail(QStringLiteral("CVAT could not read the photos. %1").arg(why).trimmed());
             } else if (--m_pollsLeft <= 0) {
                 fail(QStringLiteral("CVAT is still processing the photos; the boxes were not added."));
             } else {
                 QTimer::singleShot(m_pollIntervalMs, this, [this, requestId]() { poll(requestId); });
             }
         });
}

void Uploader::readFrames()
{
    send("GET", request(QStringLiteral("/api/tasks/%1/data/meta").arg(m_taskId)), {},
         [this](const QByteArray &data) {
             QHash<QString, int> frames;
             const QJsonArray found = jsonObject(data).value(QStringLiteral("frames")).toArray();
             for (int i = 0; i < found.size(); ++i)
                 frames.insert(QFileInfo(found.at(i)[QStringLiteral("name")].toString()).fileName(), i);
             addBoxes(frames);
         });
}

void Uploader::addBoxes(const QHash<QString, int> &frames)
{
    QJsonArray shapes;
    for (const Photo &photo : std::as_const(m_sent)) {
        const auto frame = frames.constFind(photo.fileName);
        if (frame == frames.constEnd()) {
            fail(QStringLiteral("CVAT lost the photo %1.").arg(photo.fileName));
            return;
        }
        for (const Box &box : photo.boxes) {
            const auto label = m_labelIds.constFind(box.label);
            if (label == m_labelIds.constEnd()) {
                fail(QStringLiteral("The CVAT project %1 has no class %2.").arg(m_projectName, box.label));
                return;
            }
            shapes.append(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("rectangle")},
                {QStringLiteral("frame"), *frame},
                {QStringLiteral("label_id"), *label},
                {QStringLiteral("points"), QJsonArray{box.x1, box.y1, box.x2, box.y2}}});
        }
    }
    if (shapes.isEmpty()) {
        succeed();
        return;
    }
    send("PATCH",
         request(QStringLiteral("/api/tasks/%1/annotations/").arg(m_taskId), QStringLiteral("action=create")),
         compactJson({{QStringLiteral("shapes"), shapes}}), [this](const QByteArray &) { succeed(); });
}

void Uploader::succeed()
{
    const Done done = std::exchange(m_done, nullptr);
    if (done)
        done({true, 0, QNetworkReply::NoError, {}});
}

void Uploader::fail(const QString &message, int status, QNetworkReply::NetworkError error)
{
    m_failure = {false, status, error, message};
    const Done done = std::exchange(m_done, nullptr);
    if (done)
        done(m_failure);
}

} // namespace Cvat
