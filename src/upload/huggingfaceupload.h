#ifndef HUGGINGFACEUPLOAD_H
#define HUGGINGFACEUPLOAD_H

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QNetworkReply>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <optional>

class QNetworkAccessManager;
class QNetworkRequest;

// Upload to a Hugging Face dataset repository over plain HTTPS. A dataset is a git repository,
// so photos cannot be posted one by one with their boxes following: the photos queued together
// go up to LFS storage and then enter the repository in a single commit. See
// src/upload/AGENTS.md.
namespace HuggingFace {

inline constexpr char host[] = "huggingface.co";
inline constexpr char defaultEndpoint[] = "https://huggingface.co";

// "namespace/name"
bool isDatasetRepoId(const QString &repoId);

// Folder of one photo inside the dataset, ending in "/". The same key always gives the same
// folder, so sending a photo again replaces it.
QString photoDir(const QString &key);
QString photoFileName(const QString &key);

// What a photo is stored under: each project of a person (projectId above 0) has its own boxes
// for it, so it must not replace what another project sent
QString photoKey(const QString &hash, int projectId);

// One line of metadata.jsonl: ImageFolder's object detection columns, boxes as
// [x, y, width, height] in pixels. A photo without boxes keeps empty lists.
std::optional<QByteArray> metadataLineFromVoc(const QByteArray &vocXml,
                                              const QMap<int, QString> &labelmap,
                                              const QString &fileName, QString *error);

struct Photo {
    QString key; // stable id of the photo (file hash)
    QByteArray jpeg;
    QByteArray metadataLine;
};

struct Result {
    bool ok = false;
    int httpStatus = 0;
    QNetworkReply::NetworkError networkError = QNetworkReply::NoError;
    QString message; // for the user; never holds the token
    bool stopRun = false; // the next photos would get the same answer
    bool sameFailure = false; // one answer for the whole commit, told with its first photo already
};

class Uploader : public QObject
{
    Q_OBJECT
public:
    using Done = std::function<void(const Result &)>;

    Uploader(QNetworkAccessManager *network, const QUrl &endpoint, const QString &repoId,
             const QString &token, QObject *parent = nullptr);

    // Photos added before control returns to the event loop share one commit.
    void add(const Photo &photo, const Done &done);

private:
    struct File {
        QString path;
        QByteArray content;
        QByteArray sha256Hex;
        bool lfs = false;
    };
    struct Pending {
        Photo photo;
        Done done;
    };
    using Reply = std::function<void(const QByteArray &body, int status)>;

    void startBatch();
    void createRepo();
    void addCardIfMissing();
    void leaveOutBoxless();
    void preupload(int firstFile);
    void requestLfsBatch();
    void putNextObject();
    void verifyObject();
    void commit();
    void finishBatch(const Result &result);
    void fail(const QString &message, int status = 0,
              QNetworkReply::NetworkError error = QNetworkReply::NoError, bool stopRun = false);
    // Runs one request. accepted lists statuses that are not failures besides 2xx.
    void send(const QByteArray &verb, const QNetworkRequest &request, const QByteArray &body,
              const Reply &onSuccess, const QList<int> &accepted = {}, bool isRetry = false);
    QNetworkRequest apiRequest(const QUrl &url, const QByteArray &contentType) const;
    QUrl apiUrl(const QString &path) const;
    bool isOwnOrigin(const QUrl &url) const;

    struct Upload {
        QByteArray content;
        QByteArray sha256Hex;
        QUrl href;
        QList<QPair<QByteArray, QByteArray>> headers;
        QUrl verifyHref;
        QList<QPair<QByteArray, QByteArray>> verifyHeaders;
    };

    QNetworkAccessManager *m_network;
    QUrl m_endpoint;
    QString m_repoId;
    QString m_token;
    QList<Pending> m_queue;
    QList<Pending> m_batch;
    QList<File> m_files;
    QList<Upload> m_uploads;
    bool m_scheduled = false;
    bool m_running = false;
    bool m_repoExists = false;
    bool m_hasTypedCard = false; // asked until the dataset declares the column types
};

}

#endif // HUGGINGFACEUPLOAD_H
