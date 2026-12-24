#ifndef FAKE_CVAT_H
#define FAKE_CVAT_H

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

// Local stand-in for a CVAT server: the requests one upload run makes.
class FakeCvat : public QTcpServer
{
public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QMap<QByteArray, QByteArray> headers; // lower-case names
        QByteArray body;
    };

    QList<Request> requests;
    QStringList frameNames; // as data/meta returns them
    QStringList labels{QStringLiteral("cat"), QStringLiteral("dog")};
    bool projectExists = false;
    int tokenStatus = 200;
    QByteArray processing = "finished";
    int pendingPolls = 1;

    FakeCvat()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { read(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
    QUrl address() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort())); }

    QStringList calls() const
    {
        QStringList out;
        for (const Request &request : requests)
            out.append(QString::fromLatin1(request.method + ' ' + request.path.split('?').first()));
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
        int status = tokenStatus;
        QJsonObject body;
        const QByteArray path = request.path.split('?').first();
        const auto labelList = [this]() {
            QJsonArray results;
            for (int i = 0; i < labels.size(); ++i)
                results.append(QJsonObject{{"id", 11 + i}, {"name", labels.at(i)}});
            return results;
        };
        if (status != 200) {
            body = {{"detail", "Invalid token."}};
        } else if (path == "/api/projects" && request.method == "GET") {
            QJsonArray results{QJsonObject{{"id", 3}, {"name", "Klamsy old"}}};
            if (projectExists)
                results.append(QJsonObject{{"id", 5}, {"name", "Klamsy"}});
            body = {{"results", results}};
        } else if (path == "/api/projects") {
            status = 201;
            body = {{"id", 5}};
        } else if (path == "/api/labels") {
            body = {{"results", labelList()}};
        } else if (path == "/api/tasks") {
            status = 201;
            body = {{"id", 7}};
        } else if (path == "/api/tasks/7/data/") {
            status = request.headers.contains("upload-multiple") ? 200 : 202;
            if (request.headers.contains("upload-finish"))
                body = {{"rq_id", "action=create&target=task&target_id=7"}};
        } else if (path.startsWith("/api/requests/")) {
            body = {{"status", pendingPolls-- > 0 ? "started" : QString::fromLatin1(processing)},
                    {"message", "broken image"}};
        } else if (path == "/api/tasks/7/data/meta") {
            QJsonArray frames;
            for (const QString &name : std::as_const(frameNames))
                frames.append(QJsonObject{{"name", name}});
            body = {{"frames", frames}};
        }
        const QByteArray text = QJsonDocument(body).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\n"
                      "Connection: close\r\nContent-Length: " + QByteArray::number(text.size())
                      + "\r\n\r\n" + text);
        socket->disconnectFromHost();
    }
};

#endif // FAKE_CVAT_H
