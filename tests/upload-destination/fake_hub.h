#ifndef FAKE_HUB_H
#define FAKE_HUB_H

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

// Local stand-in for the Hugging Face Hub and its LFS storage. Storage addresses use
// "localhost" while the Hub uses 127.0.0.1, so they count as another origin.
class FakeHub : public QTcpServer
{
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QMap<QByteArray, QByteArray> headers; // lower-case names
        QByteArray body;
    };

    QList<Request> requests;
    int createStatus = 200;
    int commitStatus = 200;
    int storageStatus = 200;
    QByteArray commitError;
    bool alreadyStored = false;
    bool hasCard = false;
    QByteArray cardText;
    QString uploadHrefBase; // empty: this server as "localhost"

    FakeHub()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { read(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QUrl endpoint() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort())); }

    QList<Request> requestsTo(const QByteArray &fragment) const
    {
        QList<Request> out;
        for (const Request &request : requests) {
            if (request.path.contains(fragment))
                out.append(request);
        }
        return out;
    }

private:
    QMap<QTcpSocket *, QByteArray> m_buffers;

    void read(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
        Request request;
        const QList<QByteArray> first = lines.first().trimmed().split(' ');
        request.method = first.value(0);
        request.path = first.value(1);
        for (int i = 1; i < lines.size(); ++i) {
            const int colon = lines.at(i).indexOf(':');
            request.headers.insert(lines.at(i).left(colon).trimmed().toLower(),
                                   lines.at(i).mid(colon + 1).trimmed());
        }
        const int length = request.headers.value("content-length").toInt();
        if (buffer.size() < headerEnd + 4 + length)
            return;
        request.body = buffer.mid(headerEnd + 4, length);
        m_buffers.remove(socket);
        requests.append(request);
        answer(socket, request);
    }

    void answer(QTcpSocket *socket, const Request &request)
    {
        int status = 200;
        QByteArray body = "{}";
        const auto json = [](const QJsonObject &object) { return QJsonDocument(object).toJson(); };
        if (request.path.contains("/raw/main/README.md")) {
            status = hasCard ? 200 : 404;
            body = cardText;
        } else if (request.path == "/api/repos/create") {
            status = createStatus;
        } else if (request.path.contains("/preupload/")) {
            QJsonArray files;
            const QJsonArray asked = QJsonDocument::fromJson(request.body).object().value("files").toArray();
            for (const QJsonValue &file : asked) {
                const QString path = file["path"].toString();
                files.append(QJsonObject{{"path", path},
                                         {"uploadMode", path.endsWith(".jpg") ? "lfs" : "regular"}});
            }
            body = json({{"files", files}});
        } else if (request.path.contains("/info/lfs/objects/batch")) {
            QJsonArray objects;
            const QJsonArray asked = QJsonDocument::fromJson(request.body).object().value("objects").toArray();
            const QString storage = uploadHrefBase.isEmpty()
                ? QStringLiteral("http://localhost:%1").arg(serverPort())
                : uploadHrefBase;
            for (const QJsonValue &object : asked) {
                QJsonObject entry = object.toObject();
                if (!alreadyStored) {
                    entry.insert("actions", QJsonObject{
                        {"upload", QJsonObject{{"href", storage + "/storage/" + entry.value("oid").toString()}}},
                        {"verify", QJsonObject{{"href", endpoint().toString() + "/verify"}}}});
                }
                objects.append(entry);
            }
            body = json({{"objects", objects}});
        } else if (request.path.startsWith("/storage/")) {
            status = storageStatus;
        } else if (request.path.contains("/commit/")) {
            status = commitStatus;
            if (!commitError.isEmpty())
                body = json({{"error", QString::fromUtf8(commitError)}});
        }
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\n"
                      "Connection: close\r\nContent-Length: " + QByteArray::number(body.size())
                      + "\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
};

#endif // FAKE_HUB_H
