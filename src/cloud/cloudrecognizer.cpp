#include "cloudrecognizer.h"

#include "brand.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSet>
#include <QTimeZone>
#include <QtDebug>

#include <atomic>
#include <memory>

namespace {

// Ultralytics' shared endpoint gives up after about 30 seconds
constexpr int timeoutMs = 40 * 1000;
// How long to wait after "too many requests" when the server does not say
constexpr int defaultRetryAfterSeconds = 60;
// The longest server explanation shown to the user
constexpr int maxServerMessage = 200;
constexpr int secondsPerMinute = 60;

enum HttpStatus : int { unauthorized = 401, forbidden = 403, tooManyRequests = 429 };

QString tr(const char *text)
{
    return QCoreApplication::translate("CloudRecognizer", text);
}

// One request at a time: the services limit requests per minute, and a refused key or a
// "too many requests" stops the photos queued behind it instead of sending each one
struct RequestQueue {
    QMutex mutex;
    QSet<QString> refusedKeys;                // endpoint + key the server answered 401 to
    QHash<QString, QDeadlineTimer> waitUntil; // host -> when "too many requests" is over
} queue;

struct RunningRequest {
    QMutex mutex;
    QPointer<QNetworkReply> reply; // the request in flight, for cancelAll()
} running;

std::atomic_bool cancelled{false};

void setRunning(QNetworkReply *reply)
{
    QMutexLocker lock(&running.mutex);
    running.reply = reply;
}

// The server's own explanation, if its answer has one, as one line of plain text
QString serverMessage(const QByteArray &answer)
{
    const QJsonObject json = QJsonDocument::fromJson(answer).object();
    for (const char *key : {"message", "error", "detail"}) {
        const QJsonValue v = json.value(QLatin1String(key));
        if (v.isString() && !v.toString().isEmpty())
            return v.toString().simplified().left(maxServerMessage);
    }
    return QString();
}

// Retry-After is a number of seconds or an HTTP date
int retryAfterSeconds(const QByteArray &value)
{
    bool isNumber = false;
    const int seconds = value.trimmed().toInt(&isNumber);
    if (isNumber)
        return seconds;
    const QDateTime when = QLocale::c().toDateTime(QString::fromLatin1(value.trimmed()),
                                                   QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'"));
    if (when.isValid())
        return int(QDateTime::currentDateTimeUtc().secsTo(QDateTime(when.date(), when.time(), QTimeZone::UTC)));
    return -1;
}

}

namespace CloudRecognizer {

void cancelAll()
{
    cancelled = true;
    QMutexLocker lock(&running.mutex);
    // The reply lives on a worker thread, so the abort is queued to it
    if (QNetworkReply *reply = running.reply.data())
        QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
}

void forgetRefusedKeys()
{
    QMutexLocker lock(&queue.mutex);
    queue.refusedKeys.clear();
}

Result recognize(const QImage &image, const ModelPack &pack, const QString &apiKey,
                 const std::function<bool()> &stillWanted)
{
    Result result;
    if (!pack.cloud || !Brand::cloudPacks()) {
        result.error = tr("not a cloud model");
        return result;
    }
    const CloudModel &model = *pack.cloud;
    const QString host = model.host();
    const QString refusalKey = model.endpoint().toString() + QLatin1Char('\n') + apiKey;
    if (image.isNull()) {
        result.error = tr("cannot read the photo");
        return result;
    }

    // Encoded before waiting for the request in front of it
    const QImage sent = qMax(image.width(), image.height()) > CloudModel::maxSentSide
                            ? image.scaled(CloudModel::maxSentSide, CloudModel::maxSentSide, Qt::KeepAspectRatio,
                                           Qt::SmoothTransformation)
                            : image;
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!sent.save(&buffer, "JPG", CloudModel::jpegQuality)) {
        result.error = tr("cannot encode the photo");
        return result;
    }

    QMutexLocker lock(&queue.mutex);
    if (cancelled) {
        result.error = tr("the app is closing");
        return result;
    }
    // Checked now, not when the photo was queued: the user may have withdrawn consent or
    // switched packs while it waited
    if (stillWanted && !stillWanted()) {
        result.error = QString(); // nothing to tell: the user changed their mind
        result.dropped = true;
        return result;
    }
    if (queue.refusedKeys.contains(refusalKey)) {
        result.error = tr("%1 refused the API key; check it in Settings → Models and classes").arg(host);
        return result;
    }
    if (const auto wait = queue.waitUntil.value(host); !wait.isForever() && !wait.hasExpired()) {
        const qint64 seconds = (wait.remainingTime() + 999) / 1000;
        result.error = seconds > secondsPerMinute
                           ? tr("%1 is limiting requests; try again in %2 minutes").arg(host).arg((seconds + secondsPerMinute - 1) / secondsPerMinute)
                           : tr("%1 is limiting requests; try again in %2 seconds").arg(host).arg(seconds);
        return result;
    }

    const CloudModel::Request request = model.request(jpeg, pack.detector.postprocess.confidence,
                                                      pack.detector.postprocess.iou, apiKey);
    QNetworkRequest networkRequest(request.url);
    for (const auto &[name, value] : request.headers)
        networkRequest.setRawHeader(name, value);
    networkRequest.setTransferTimeout(timeoutMs);
    // A redirect would carry the photo and the key to a host the user did not agree to
    networkRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    // One manager per worker thread, kept, so the connection to the server is reused
    thread_local std::unique_ptr<QNetworkAccessManager> manager;
    if (!manager)
        manager = std::make_unique<QNetworkAccessManager>();
    QNetworkReply *reply = manager->post(networkRequest, request.body);
    setRunning(reply);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!cancelled && !reply->isFinished()) // cancelAll() may have run before the reply was registered
        loop.exec();
    setRunning(nullptr);
    reply->deleteLater();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray answer = reply->readAll();
    if (cancelled) {
        reply->abort();
        result.error = tr("the app is closing");
        return result;
    }
    if (status == unauthorized) {
        queue.refusedKeys.insert(refusalKey);
        result.error = tr("%1 refused the API key; check it in Settings → Models and classes").arg(host);
        return result;
    }
    if (status == forbidden) { // the key may be fine, and only this model out of its reach
        result.error = tr("%1 refused access to this model; check the key and the model address").arg(host);
        return result;
    }
    if (status == tooManyRequests) {
        const int seconds = retryAfterSeconds(reply->rawHeader("Retry-After"));
        queue.waitUntil.insert(host, QDeadlineTimer(qint64(seconds > 0 ? seconds : defaultRetryAfterSeconds) * 1000));
        result.error = tr("%1 is limiting requests; try again later").arg(host);
        return result;
    }
    if (status == 0) { // no answer at all
        result.error = tr("cannot reach %1").arg(host);
        qWarning() << "CloudRecognizer:" << host << reply->error();
        return result;
    }
    if (reply->error() != QNetworkReply::NoError || status / 100 != 2) {
        const QString message = serverMessage(answer);
        result.error = message.isEmpty() ? tr("%1 answered with error %2").arg(host).arg(status)
                                         : tr("%1 answered with error %2: %3").arg(host).arg(status).arg(message);
        return result;
    }

    QString error;
    const auto boxes = model.parse(answer, sent.size(), image.size(), &error);
    if (!boxes) {
        result.error = tr("%1 answered in an unexpected form: %2").arg(host, error);
        return result;
    }
    const float threshold = pack.detector.postprocess.confidence;
    for (const CloudModel::Detection &d : *boxes) {
        if (!(d.confidence >= threshold))
            continue;
        result.predictions.append({{"x", d.x}, {"y", d.y}, {"width", d.width}, {"height", d.height},
                                   {"confidence", d.confidence}, {"class", d.classId}});
        if (!d.className.isEmpty())
            result.classNames.insert(d.classId, d.className);
    }
    qDebug() << "CloudRecognizer:" << result.predictions.size() << "detections from" << host;
    return result;
}

}
