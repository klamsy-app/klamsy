// A server on localhost and a controller whose real uploads reach it
#pragma once

#include "test_aimodelcontroller.h"

#include <QHostAddress>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <functional>

// The real network, with a short transfer timeout so a silent server costs seconds
class LoopController : public TestAiModelController
{
public:
    using TestAiModelController::TestAiModelController;
    int transferTimeoutMs = 1500;
    quint16 rewriteToPort = 0; // a destination with a fixed address is sent to this port on localhost

protected:
    QNetworkReply *postUploadReply(const QNetworkRequest &request, const QByteArray &body) override
    {
        QNetworkRequest shortened(request);
        if (rewriteToPort) {
            QUrl url = request.url();
            url.setScheme(QStringLiteral("http"));
            url.setHost(QStringLiteral("127.0.0.1"));
            url.setPort(rewriteToPort);
            shortened.setUrl(url);
        }
        shortened.setTransferTimeout(transferTimeoutMs);
        return AiModelController::postUploadReply(shortened, body);
    }
};

enum class Answer { Accept, Refuse, ServerError, Silent };
// Who the stand-in plays: an own server, Roboflow (upload gives an image id), Google Cloud (the answer names the file hash)
enum class Flavour { Http, Roboflow, Gcp };

// A server on localhost: answers each upload by the policy, remembers who was asked
class StandIn : public QTcpServer
{
public:
    std::function<Answer(int n)> policy = [](int) { return Answer::Accept; };
    std::function<void(int n)> onRequest; // before the answer
    std::function<void(int n)> onAnswered; // after the answer is written
    QStringList asked; // photo names in the order asked
    QHash<QString, int> times;
    int requests = 0;
    QString appendTo; // a file where each asked photo is written, for a process that may die
    Flavour flavour = Flavour::Http;
    int otherRequests = 0; // the annotation steps of Roboflow and Google Cloud
    QByteArray received;   // everything sent to it
    // How the annotation step of Roboflow is answered; 0: not at all
    int otherStatus = 200;
    QByteArray otherBody = "{}";

    bool start(quint16 port = 0)
    {
        if (!listen(QHostAddress::LocalHost, port))
            return false;
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = nextPendingConnection()) {
                m_sockets.append(socket);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { read(socket); });
            }
        });
        return true;
    }
    ~StandIn() override
    {
        for (QTcpSocket *socket : std::as_const(m_sockets)) {
            if (socket)
                socket->abort();
        }
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1/photo").arg(serverPort()); }

private:
    QList<QPointer<QTcpSocket>> m_sockets;
    QHash<QTcpSocket *, QByteArray> m_buffers;

    void read(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        const QByteArray head = buffer.left(headerEnd);
        const QRegularExpressionMatch length = QRegularExpression("[Cc]ontent-[Ll]ength: *(\\d+)").match(QString::fromLatin1(head));
        const int bodyLength = length.hasMatch() ? length.captured(1).toInt() : 0;
        if (buffer.size() < headerEnd + 4 + bodyLength)
            return;
        const QByteArray whole = buffer;
        buffer.clear();
        received += whole;
        const QString firstLine = QString::fromLatin1(whole.left(whole.indexOf("\r\n")));
        const bool aPhoto = flavour == Flavour::Http || firstLine.contains(QStringLiteral("/upload"))
                            || firstLine.contains(QStringLiteral("/file"));
        if (!aPhoto) {
            ++otherRequests;
            if (otherStatus == 0)
                return;
            socket->write("HTTP/1.1 " + QByteArray::number(otherStatus) + " X\r\nContent-Length: "
                          + QByteArray::number(otherBody.size()) + "\r\nConnection: close\r\n\r\n" + otherBody);
            socket->flush();
            socket->disconnectFromHost();
            return;
        }
        const int n = ++requests;
        const QRegularExpressionMatch name = QRegularExpression("(h\\d{4}x)").match(QString::fromLatin1(whole));
        const QString photo = name.hasMatch() ? name.captured(1) : QStringLiteral("unknown");
        asked << photo;
        ++times[photo];
        if (!appendTo.isEmpty()) {
            QFile file(appendTo);
            if (file.open(QIODevice::Append))
                file.write(photo.toUtf8() + '\n');
        }
        if (onRequest)
            onRequest(n);
        const Answer answer = policy(n);
        if (answer != Answer::Silent) {
            const int status = answer == Answer::Accept ? 200 : answer == Answer::Refuse ? 422 : 503;
            QByteArray body = "{}";
            if (status == 200 && flavour == Flavour::Roboflow)
                body = "{\"id\":\"img-" + photo.toUtf8() + "\"}";
            else if (status == 200 && flavour == Flavour::Gcp)
                body = "{\"file_hash\":\"" + photo.toUtf8() + "\"}";
            socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            socket->flush();
            socket->disconnectFromHost();
        }
        if (onAnswered)
            onAnswered(n);
    }
};
