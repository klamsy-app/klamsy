#include "huggingfaceupload.h"

#include "uploaddestination.h"

#include <QCryptographicHash>
#include <QDomDocument>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSharedPointer>

#include <algorithm>

namespace HuggingFace {
namespace {
constexpr int preuploadChunk = 256;
constexpr int sampleBytes = 512;
constexpr int shardChars = 2;
constexpr int httpSuccessMin = 200;
constexpr int httpSuccessMaxExclusive = 300;
constexpr int httpNotFound = 404;
constexpr int httpTooManyRequests = 429;
constexpr int maxServerMessage = 200;
constexpr int coordinateDecimals = 2;
constexpr char split[] = "train";
constexpr char photoSuffix[] = ".jpg";
constexpr char metadataName[] = "metadata.jsonl";
constexpr char cardName[] = "README.md";
// The column types of the box lists. Without them the loader types the columns from whichever
// metadata file it reads first, and a photo without boxes then breaks the whole dataset.
// They have to be under "configs": the loader ignores them under "dataset_info".
constexpr char datasetCard[] = "---\n"
                               "configs:\n"
                               "- config_name: default\n"
                               "  features:\n"
                               "  - name: image\n"
                               "    dtype: image\n"
                               "  - name: objects\n"
                               "    struct:\n"
                               "    - name: bbox\n"
                               "      sequence:\n"
                               "        sequence: float64\n"
                               "    - name: categories\n"
                               "      sequence: int64\n"
                               "    - name: category_names\n"
                               "      sequence: string\n"
                               "---\n";
constexpr char jsonType[] = "application/json";
constexpr char lfsJsonType[] = "application/vnd.git-lfs+json";
constexpr char ndjsonType[] = "application/x-ndjson";

QByteArray compactJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QList<QPair<QByteArray, QByteArray>> headerList(const QJsonObject &headers)
{
    QList<QPair<QByteArray, QByteArray>> out;
    for (auto it = headers.begin(); it != headers.end(); ++it)
        out.append({it.key().toUtf8(), it.value().toString().toUtf8()});
    return out;
}
}

bool isDatasetRepoId(const QString &repoId)
{
    static const QRegularExpression part(QStringLiteral("^[A-Za-z0-9_](?:[A-Za-z0-9_.-]*[A-Za-z0-9_])?$"));
    const QStringList parts = repoId.split(QLatin1Char('/'));
    if (parts.size() != 2)
        return false;
    return std::all_of(parts.begin(), parts.end(), [](const QString &name) {
        return part.match(name).hasMatch() && !name.contains(QLatin1String(".."));
    });
}

QString photoKey(const QString &hash, int projectId)
{
    return projectId > 0 ? QStringLiteral("p%1-%2").arg(projectId).arg(hash) : hash;
}

QString photoFileName(const QString &key)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_-]+$"));
    const QString stem = safe.match(key).hasMatch()
        ? key
        : QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
    return stem + QLatin1String(photoSuffix);
}

QString photoDir(const QString &key)
{
    const QString stem = photoFileName(key).chopped(int(qstrlen(photoSuffix)));
    return QStringLiteral("%1/%2/%3/").arg(QLatin1String(split), stem.left(shardChars), stem);
}

std::optional<QByteArray> metadataLineFromVoc(const QByteArray &vocXml,
                                              const QMap<int, QString> &labelmap,
                                              const QString &fileName, QString *error)
{
    QDomDocument doc;
    if (!doc.setContent(vocXml)) {
        *error = QStringLiteral("annotation is not valid XML");
        return std::nullopt;
    }
    const QDomElement root = doc.documentElement();
    const QDomElement size = root.firstChildElement(QStringLiteral("size"));
    const double width = size.firstChildElement(QStringLiteral("width")).text().toInt();
    const double height = size.firstChildElement(QStringLiteral("height")).text().toInt();

    QByteArrayList boxes;
    QJsonArray categories;
    QJsonArray names;
    const QDomNodeList objects = root.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.count(); ++i) {
        if (width <= 0 || height <= 0) {
            *error = QStringLiteral("annotation has no photo size");
            return std::nullopt;
        }
        const QDomElement object = objects.at(i).toElement();
        bool ok = false;
        const int classId = object.firstChildElement(QStringLiteral("name")).text().toInt(&ok);
        if (!ok || classId < 0)
            continue;
        const QDomElement box = object.firstChildElement(QStringLiteral("bndbox"));
        const auto edge = [&box](const char *tag, double limit) {
            return std::clamp(box.firstChildElement(QLatin1String(tag)).text().toDouble(), 0.0, limit);
        };
        const double x = edge("xmin", width);
        const double y = edge("ymin", height);
        const double w = edge("xmax", width) - x;
        const double h = edge("ymax", height) - y;
        if (w <= 0 || h <= 0)
            continue;
        // Always with decimals: a loader types the column from one file, and "10" would make it
        // integer while another photo has 10.50
        QByteArrayList edges;
        for (const double value : {x, y, w, h})
            edges.append(QByteArray::number(value, 'f', coordinateDecimals));
        boxes.append('[' + edges.join(',') + ']');
        categories.append(classId);
        names.append(labelmap.value(classId, UploadDestination::unnamedClass(classId)));
    }

    const auto array = [](const QJsonArray &values) {
        return QJsonDocument(values).toJson(QJsonDocument::Compact);
    };
    // QJsonDocument writes 10.0 as 10, so the line is put together here
    QByteArray line = compactJson({{QStringLiteral("file_name"), fileName}});
    line.chop(1);
    line += ",\"objects\":{\"bbox\":[" + boxes.join(',') + "],\"categories\":" + array(categories)
            + ",\"category_names\":" + array(names) + "}}\n";
    return line;
}

Uploader::Uploader(QNetworkAccessManager *network, const QUrl &endpoint, const QString &repoId,
                   const QString &token, QObject *parent)
    : QObject(parent), m_network(network), m_endpoint(endpoint), m_repoId(repoId.trimmed()),
      m_token(token.trimmed())
{
}

void Uploader::add(const Photo &photo, const Done &done)
{
    m_queue.append({photo, done});
    if (m_running || m_scheduled)
        return;
    m_scheduled = true;
    QMetaObject::invokeMethod(this, [this]() { startBatch(); }, Qt::QueuedConnection);
}

void Uploader::startBatch()
{
    m_scheduled = false;
    if (m_running || m_queue.isEmpty())
        return;
    m_running = true;
    m_batch = std::exchange(m_queue, {});
    m_files.clear();
    m_uploads.clear();

    if (!isDatasetRepoId(m_repoId) || m_token.isEmpty()
        || !UploadDestination::isAllowedUploadUrl(m_endpoint)) {
        fail(tr("enter the dataset as name/dataset and a Hugging Face token"));
        return;
    }
    for (const Pending &pending : std::as_const(m_batch)) {
        const QString dir = photoDir(pending.photo.key);
        const auto file = [](const QString &path, const QByteArray &content) {
            return File{path, content,
                        QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex(), false};
        };
        m_files.append(file(dir + photoFileName(pending.photo.key), pending.photo.jpeg));
        m_files.append(file(dir + QLatin1String(metadataName), pending.photo.metadataLine));
    }
    if (m_repoExists)
        addCardIfMissing();
    else
        createRepo();
}

// A README that is already there is the owner's and stays as it is; it is read to see whether
// it declares the column types
void Uploader::addCardIfMissing()
{
    if (m_hasTypedCard) {
        preupload(0);
        return;
    }
    const QUrl url = apiUrl(QStringLiteral("/datasets/%1/raw/main/%2")
                                .arg(m_repoId, QLatin1String(cardName)));
    send("GET", apiRequest(url, {}), {},
         [this](const QByteArray &answer, int status) {
             const QByteArray card(datasetCard);
             if (status == httpNotFound) {
                 m_files.append({QString::fromLatin1(cardName), card,
                                 QCryptographicHash::hash(card, QCryptographicHash::Sha256).toHex(),
                                 false});
             } else if (answer.contains(card.mid(card.indexOf("configs:"),
                                                 card.lastIndexOf("---") - card.indexOf("configs:")))) {
                 m_hasTypedCard = true;
             } else {
                 leaveOutBoxless();
                 if (m_batch.isEmpty()) {
                     finishBatch({true});
                     return;
                 }
             }
             preupload(0);
         },
         {httpNotFound});
}

// Without declared column types one photo without boxes can stop the whole dataset from
// loading, and a README that is already there is not ours to change
void Uploader::leaveOutBoxless()
{
    QList<Pending> kept;
    QList<Pending> left;
    for (const Pending &pending : std::as_const(m_batch))
        (pending.photo.metadataLine.contains("\"bbox\":[]") ? left : kept).append(pending);
    m_batch = kept;
    for (const Pending &pending : std::as_const(left)) {
        const QString dir = photoDir(pending.photo.key);
        m_files.removeIf([&dir](const File &file) { return file.path.startsWith(dir); });
    }
    for (const Pending &pending : std::as_const(left)) {
        Result result;
        result.message = Uploader::tr("Not sent: these photos have no boxes, and the README of this "
                                      "dataset does not describe the columns yet. Draw boxes, or add the text "
                                      "from the Klamsy guide to the README on Hugging Face and send again.");
        pending.done(result);
    }
}

QUrl Uploader::apiUrl(const QString &path) const
{
    QUrl url = m_endpoint;
    url.setPath(path);
    return url;
}

bool Uploader::isOwnOrigin(const QUrl &url) const
{
    return url.scheme() == m_endpoint.scheme() && url.host() == m_endpoint.host()
           && url.port() == m_endpoint.port();
}

// The token goes to the Hub itself only, never to the storage addresses it answers with.
QNetworkRequest Uploader::apiRequest(const QUrl &url, const QByteArray &contentType) const
{
    QNetworkRequest request(url);
    UploadDestination::configureUploadNetworkRequest(&request);
    if (!contentType.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    if (isOwnOrigin(url))
        request.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    return request;
}

void Uploader::send(const QByteArray &verb, const QNetworkRequest &request, const QByteArray &body,
                    const Reply &onSuccess, const QList<int> &accepted, bool isRetry)
{
    QNetworkReply *reply = m_network->sendCustomRequest(request, verb, body);
    const auto clock = QSharedPointer<QElapsedTimer>::create();
    clock->start();
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, clock, verb, request, body, onSuccess, accepted, isRetry]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto error = reply->error();
        const bool timedOut = error == QNetworkReply::OperationCanceledError
                              && clock->elapsed() >= UploadDestination::uploadTransferTimeoutMs;
        if (!isRetry && UploadDestination::isRetryableUploadNetworkError(error, reply->errorString(), timedOut)) {
            send(verb, request, body, onSuccess, accepted, true);
            return;
        }
        const QByteArray answer = reply->readAll();
        const bool success = status >= httpSuccessMin && status < httpSuccessMaxExclusive
                             && error == QNetworkReply::NoError;
        if (success || accepted.contains(status)) {
            onSuccess(answer, status);
            return;
        }
        QString server = QJsonDocument::fromJson(answer).object().value(QStringLiteral("error")).toString();
        server.replace(m_token, QStringLiteral("***"));
        server.truncate(maxServerMessage);

        // The storage behind the signed addresses is not the Hub: its statuses say nothing
        // about the token or the dataset
        if (status > 0 && !isOwnOrigin(request.url())) {
            fail(tr("Hugging Face storage did not take a photo (%1)").arg(status));
            return;
        }
        const bool stopRun = status == httpNotFound || status == httpTooManyRequests;
        QString message;
        if (status == UploadDestination::httpUnauthorized || status == UploadDestination::httpForbidden)
            message = tr("Hugging Face refused the token. It needs write access to %1.").arg(m_repoId);
        else if (status == httpNotFound)
            message = tr("Hugging Face has no dataset %1 that this token can see.").arg(m_repoId);
        else if (status == httpTooManyRequests)
            message = tr("Hugging Face asks to slow down. Try again in a few minutes.");
        else if (UploadDestination::isUploadRedirectStatus(status))
            message = tr("Hugging Face moved %1. Check the dataset name.").arg(m_repoId);
        else if (status > 0)
            message = tr("Hugging Face answered %1 %2").arg(status).arg(server).trimmed();
        else
            message = UploadDestination::uploadFailureComment(error, reply->errorString(), timedOut, status);
        fail(message, status, error, stopRun);
    });
}

// A token limited to one repository may not create repositories; the next step tells whether
// the dataset is there.
void Uploader::createRepo()
{
    const QStringList parts = m_repoId.split(QLatin1Char('/'));
    const QJsonObject body{{QStringLiteral("organization"), parts.at(0)},
                           {QStringLiteral("name"), parts.at(1)},
                           {QStringLiteral("type"), QStringLiteral("dataset")},
                           {QStringLiteral("visibility"), QStringLiteral("private")}};
    send("POST", apiRequest(apiUrl(QStringLiteral("/api/repos/create")), jsonType), compactJson(body),
         [this](const QByteArray &, int) {
             m_repoExists = true;
             addCardIfMissing();
         },
         {UploadDestination::httpForbidden, UploadDestination::httpConflict});
}

void Uploader::preupload(int firstFile)
{
    if (firstFile >= m_files.size()) {
        requestLfsBatch();
        return;
    }
    const int end = std::min<int>(firstFile + preuploadChunk, m_files.size());
    QJsonArray files;
    for (int i = firstFile; i < end; ++i) {
        const File &file = m_files.at(i);
        files.append(QJsonObject{
            {QStringLiteral("path"), file.path},
            {QStringLiteral("size"), file.content.size()},
            {QStringLiteral("sample"), QString::fromLatin1(file.content.left(sampleBytes).toBase64())}});
    }
    const QUrl url = apiUrl(QStringLiteral("/api/datasets/%1/preupload/main").arg(m_repoId));
    send("POST", apiRequest(url, jsonType), compactJson({{QStringLiteral("files"), files}}),
         [this, firstFile, end](const QByteArray &answer, int) {
        QMap<QString, QString> modes;
        const QJsonArray entries = QJsonDocument::fromJson(answer).object().value(QStringLiteral("files")).toArray();
        for (const QJsonValue &entry : entries)
            modes.insert(entry[QLatin1String("path")].toString(), entry[QLatin1String("uploadMode")].toString());
        for (int i = firstFile; i < end; ++i) {
            const QString mode = modes.value(m_files.at(i).path);
            if (mode != QLatin1String("lfs") && mode != QLatin1String("regular")) {
                fail(tr("Hugging Face gave no usable way to upload %1").arg(m_files.at(i).path));
                return;
            }
            m_files[i].lfs = mode == QLatin1String("lfs");
        }
        preupload(end);
    });
}

void Uploader::requestLfsBatch()
{
    QJsonArray objects;
    QMap<QByteArray, QByteArray> contentByOid;
    for (const File &file : std::as_const(m_files)) {
        if (!file.lfs || contentByOid.contains(file.sha256Hex))
            continue;
        contentByOid.insert(file.sha256Hex, file.content);
        objects.append(QJsonObject{{QStringLiteral("oid"), QString::fromLatin1(file.sha256Hex)},
                                   {QStringLiteral("size"), file.content.size()}});
    }
    if (objects.isEmpty()) {
        commit();
        return;
    }
    // "basic" only: one PUT per object
    const QJsonObject body{{QStringLiteral("operation"), QStringLiteral("upload")},
                           {QStringLiteral("transfers"), QJsonArray{QStringLiteral("basic")}},
                           {QStringLiteral("objects"), objects},
                           {QStringLiteral("hash_algo"), QStringLiteral("sha256")},
                           {QStringLiteral("ref"), QJsonObject{{QStringLiteral("name"), QStringLiteral("main")}}}};
    QNetworkRequest request = apiRequest(
        apiUrl(QStringLiteral("/datasets/%1.git/info/lfs/objects/batch").arg(m_repoId)), lfsJsonType);
    request.setRawHeader("Accept", lfsJsonType);
    send("POST", request, compactJson(body), [this, contentByOid](const QByteArray &answer, int) {
        const QJsonArray entries = QJsonDocument::fromJson(answer).object().value(QStringLiteral("objects")).toArray();
        QList<QByteArray> answered;
        for (const QJsonValue &entry : entries) {
            const QByteArray oid = entry[QLatin1String("oid")].toString().toLatin1();
            if (!contentByOid.contains(oid) || !entry[QLatin1String("error")].isUndefined()) {
                fail(tr("Hugging Face storage refused a photo"));
                return;
            }
            answered.append(oid);
            const QJsonValue actions = entry[QLatin1String("actions")];
            const QJsonValue upload = actions[QLatin1String("upload")];
            if (!upload.isObject())
                continue; // already stored
            Upload item;
            item.content = contentByOid.value(oid);
            item.sha256Hex = oid;
            item.href = QUrl(upload[QLatin1String("href")].toString(), QUrl::StrictMode);
            const QJsonObject headers = upload[QLatin1String("header")].toObject();
            if (headers.contains(QStringLiteral("chunk_size"))
                || !UploadDestination::isAllowedUploadUrl(item.href)) {
                fail(tr("Hugging Face storage asked for an upload this app cannot do"));
                return;
            }
            item.headers = headerList(headers);
            const QJsonValue verify = actions[QLatin1String("verify")];
            if (verify.isObject()) {
                item.verifyHref = QUrl(verify[QLatin1String("href")].toString(), QUrl::StrictMode);
                item.verifyHeaders = headerList(verify[QLatin1String("header")].toObject());
                if (!UploadDestination::isAllowedUploadUrl(item.verifyHref)) {
                    fail(tr("Hugging Face storage gave an address that is not https"));
                    return;
                }
            }
            m_uploads.append(item);
        }
        if (answered.size() != contentByOid.size()) {
            fail(tr("Hugging Face storage did not answer for every photo"));
            return;
        }
        putNextObject();
    });
}

void Uploader::putNextObject()
{
    if (m_uploads.isEmpty()) {
        commit();
        return;
    }
    const Upload &item = m_uploads.constFirst();
    QNetworkRequest request(item.href);
    UploadDestination::configureUploadNetworkRequest(&request);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    for (const auto &header : item.headers)
        request.setRawHeader(header.first, header.second);
    send("PUT", request, item.content, [this](const QByteArray &, int) { verifyObject(); });
}

void Uploader::verifyObject()
{
    const Upload item = m_uploads.takeFirst();
    if (item.verifyHref.isEmpty()) {
        putNextObject();
        return;
    }
    QNetworkRequest request = apiRequest(item.verifyHref, lfsJsonType);
    request.setRawHeader("Accept", lfsJsonType);
    for (const auto &header : item.verifyHeaders)
        request.setRawHeader(header.first, header.second);
    const QJsonObject body{{QStringLiteral("oid"), QString::fromLatin1(item.sha256Hex)},
                           {QStringLiteral("size"), item.content.size()}};
    send("POST", request, compactJson(body), [this](const QByteArray &, int) { putNextObject(); });
}

void Uploader::commit()
{
    const auto line = [](const char *key, const QJsonObject &value) {
        return compactJson({{QStringLiteral("key"), QLatin1String(key)}, {QStringLiteral("value"), value}}) + '\n';
    };
    QByteArray body = line("header", {{QStringLiteral("summary"),
                                       QStringLiteral("Add %1 photo(s)").arg(m_batch.size())}});
    for (const File &file : std::as_const(m_files)) {
        if (file.lfs) {
            body += line("lfsFile", {{QStringLiteral("path"), file.path},
                                     {QStringLiteral("algo"), QStringLiteral("sha256")},
                                     {QStringLiteral("oid"), QString::fromLatin1(file.sha256Hex)},
                                     {QStringLiteral("size"), file.content.size()}});
        } else {
            body += line("file", {{QStringLiteral("path"), file.path},
                                  {QStringLiteral("content"), QString::fromLatin1(file.content.toBase64())},
                                  {QStringLiteral("encoding"), QStringLiteral("base64")}});
        }
    }
    const QUrl url = apiUrl(QStringLiteral("/api/datasets/%1/commit/main").arg(m_repoId));
    send("POST", apiRequest(url, ndjsonType), body, [this](const QByteArray &, int status) {
        finishBatch({true, status, QNetworkReply::NoError, {}});
    });
}

void Uploader::fail(const QString &message, int status, QNetworkReply::NetworkError error,
                    bool stopRun)
{
    if (status == httpNotFound) {
        m_repoExists = false;
        m_hasTypedCard = false;
    }
    finishBatch({false, status, error, message, stopRun});
}

void Uploader::finishBatch(const Result &result)
{
    const QList<Pending> batch = std::exchange(m_batch, {});
    m_files.clear();
    m_uploads.clear();
    m_running = false;
    Result each = result;
    for (const Pending &pending : batch) {
        pending.done(each);
        each.sameFailure = true;
    }
    if (!m_queue.isEmpty() && !m_scheduled) {
        m_scheduled = true;
        QMetaObject::invokeMethod(this, [this]() { startBatch(); }, Qt::QueuedConnection);
    }
}

}
