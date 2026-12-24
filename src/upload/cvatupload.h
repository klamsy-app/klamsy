#ifndef CVATUPLOAD_H
#define CVATUPLOAD_H

#include <QHash>
#include <QList>
#include <QNetworkReply>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <functional>

class QHttpMultiPart;
class QNetworkAccessManager;
class QNetworkRequest;

// Sends annotated photos to a CVAT server (app.cvat.ai or self-hosted).
namespace Cvat {

struct Box {
    QString label;
    double x1 = 0;
    double y1 = 0;
    double x2 = 0;
    double y2 = 0;
};

struct Photo {
    QString fileName; // unique within the run
    QByteArray jpeg;
    QList<Box> boxes;
};

struct Result {
    bool ok = false;
    int httpStatus = 0;
    QNetworkReply::NetworkError networkError = QNetworkReply::NoError;
    QString message; // for the user; never holds the token
};

// One uploader makes one task in the project: add() for each batch of photos, then finish().
// CVAT takes the data of a task once, so the boxes go in after finish() has closed it. Call
// the next method only after the previous one has answered. Any failure ends the run.
class Uploader : public QObject
{
    Q_OBJECT
public:
    using Done = std::function<void(const Result &)>;

    Uploader(QNetworkAccessManager *network, const QUrl &server, const QString &token,
             const QString &organization, const QString &projectName, const QStringList &labels,
             QObject *parent = nullptr);

    void add(const QList<Photo> &photos, const Done &done);
    void finish(const Done &done);
    int taskId() const { return m_taskId; }
    void setPollInterval(int milliseconds) { m_pollIntervalMs = milliseconds; }

private:
    using Reply = std::function<void(const QByteArray &)>;

    QNetworkAccessManager *m_network = nullptr;
    QUrl m_server;
    QString m_token;
    QString m_organization;
    QString m_projectName;
    QStringList m_labels;
    QHash<QString, int> m_labelIds;
    QList<Photo> m_sent; // names and boxes; the image bytes are dropped once sent
    int m_projectId = 0;
    int m_taskId = 0;
    int m_pollIntervalMs = 2000;
    int m_pollsLeft = 0;
    Result m_failure;
    Done m_done;

    QNetworkRequest request(const QString &path, const QString &query = QString()) const;
    void send(const QByteArray &verb, QNetworkRequest request, const QByteArray &body,
              const Reply &onSuccess, QHttpMultiPart *parts = nullptr, bool isRetry = false);
    void findProject(const Reply &onReady);
    void createProject(const Reply &onReady);
    void readLabels(const Reply &onReady);
    void createTask(const Reply &onReady);
    void uploadFiles(const QList<Photo> &photos);
    void poll(const QString &requestId);
    void readFrames();
    void addBoxes(const QHash<QString, int> &frames);
    void succeed();
    void fail(const QString &message, int status = 0,
              QNetworkReply::NetworkError error = QNetworkReply::NoError);
};

} // namespace Cvat

#endif // CVATUPLOAD_H
