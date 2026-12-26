// The real send loop (sendPhotoList) against a server on localhost: real sockets, real timeouts.
#include "aimodelcontroller.h"
#include "cloudconfig.h"
#include "dataobject.h"
#include "sharedstructs.h"
#include "sqldatamanager.h"
#include "test_aimodelcontroller.h"
#include "uploadmanager.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QImage>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>

#include <cstdlib>
#include <functional>

namespace {

QByteArray tinyJpeg()
{
    QImage image(4, 3, QImage::Format_RGB32);
    image.fill(Qt::gray);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPG");
    return bytes;
}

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
            socket->write("HTTP/1.1 200 X\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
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

QString photoName(int i) { return QStringLiteral("h%1x").arg(i, 4, 10, QLatin1Char('0')); }

} // namespace

extern QSet<QString> changedFilesForTest; // of the stub

class TestSendLoop : public QObject
{
    Q_OBJECT

    static void queue(SqlDataManager &sql, const QString &folder, int photos, const QString &suffix = QString())
    {
        for (int i = 0; i < photos; ++i) {
            const QString hash = photoName(i) + suffix;
            const QString path = folder + QLatin1Char('/') + hash + QStringLiteral(".jpg");
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(tinyJpeg());
            file.close();
            FileRecord record;
            record.fileName = QUrl::fromLocalFile(path).toString();
            record.fileHash = hash;
            record.updateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 17));
            const int fileId = sql.addFile(record);
            QVERIFY(fileId > 0);
            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            send.sendFileName = record.fileName;
            send.sendFileStatus = -1;
            send.sendAnnotationStatus = -1;
            QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));
        }
    }

    static void configure(UploadManager &mgr, AiModelController &controller, const QString &url)
    {
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("SendLoop"));
        QSettings().clear();
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(url);
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/127.0.0.1"), true);
        controller.setUploadManager(&mgr);
    }

    static QList<QPair<QString, QString>> waiting(SqlDataManager &sql)
    {
        return sql.selectUnsentFullImages(QString(), -1, false);
    }

    // A photo that went is no longer waiting. (A row never sent reads back as status 0, the
    // value of "succeeded", so the status of one row cannot tell.)
    static int succeeded(SqlDataManager &sql, int photos)
    {
        return photos - int(waiting(sql).size());
    }

    // One press of Send: the run must end, and leave nothing locked
    static void press(LoopController &controller, const QList<QPair<QString, QString>> &images)
    {
        QTimer watchdog;
        watchdog.setSingleShot(true);
        QObject::connect(&watchdog, &QTimer::timeout, [] { qFatal("the send run did not end"); });
        watchdog.start(90'000);
        QVERIFY(controller.beginSendRun({}));
        QVERIFY(controller.sendRunActive());
        controller.driveSendPhotoListForTest(images);
        controller.endSendRun();
        QVERIFY(!controller.sendRunActive());
    }

    // "Sent: x, waiting: y" from the end of a run that did not end by itself
    static QPair<int, int> report(const QString &message)
    {
        const QRegularExpressionMatch match =
            QRegularExpression("Sent: (\\d+), waiting: (\\d+)").match(message);
        return match.hasMatch() ? qMakePair(match.captured(1).toInt(), match.captured(2).toInt())
                                : qMakePair(-1, -1);
    }

    // The loop asks for a photo once; a transient network error is retried once inside the
    // request (two asks), never more
    static void eachAskedAtMostOnce(const StandIn &server, int most = 1)
    {
        for (auto it = server.times.cbegin(); it != server.times.cend(); ++it)
            QVERIFY2(it.value() <= most, qPrintable(it.key() + QStringLiteral(" asked %1 times").arg(it.value())));
    }


    // The destination of a flavour, pointed at this stand-in only
    static void configureFlavour(UploadManager &mgr, LoopController &controller, StandIn &server, Flavour flavour)
    {
        server.flavour = flavour;
        controller.rewriteToPort = 0;
        if (flavour == Flavour::Http) {
            configure(mgr, controller, server.url());
            return;
        }
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("SendLoop"));
        QSettings().clear();
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        QSettings().setValue(QStringLiteral("upload/allowed/127.0.0.1"), true);
        controller.setUploadManager(&mgr);
        if (flavour == Flavour::Roboflow) {
            mgr.setDestinationId(QString::fromLatin1(UploadDestination::roboflowDatasetId));
            mgr.setRoboflowDataset(QStringLiteral("klamsy-test"));
            mgr.setRoboflowApiKey(QStringLiteral("k"));
            QSettings().setValue(QStringLiteral("upload/allowed/api.roboflow.com"), true);
            controller.rewriteToPort = server.serverPort(); // the address of Roboflow is fixed in the code
        } else {
            // The destination is on offer only once the cloud has its addresses
            const QString base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
            CloudConfig::setEndpointsForTests({{QStringLiteral("file"), QUrl(base + QStringLiteral("/file"))},
                                               {QStringLiteral("annotation"), QUrl(base + QStringLiteral("/annotation"))}});
            mgr.setDestinationId(QString::fromLatin1(UploadDestination::gcpId));
            Settings settings;
            settings.userName = QStringLiteral("tester");
            controller.updateSettings(settings);
        }
    }

    // The same four cases for each destination, 80 photos
    static void fourCases(Flavour flavour)
    {
        constexpr int photos = 80;
        for (const QString which : {QStringLiteral("accepted"), QStringLiteral("thirdRefused"),
                                    QStringLiteral("silent"), QStringLiteral("stop")}) {
            QTemporaryDir folder;
            SqlDataManager sql(QStringLiteral(":memory:"));
            QVERIFY(sql.initialize());
            // The cloud takes the photos of the built-in model only; the stub reads that from the hash
            queue(sql, folder.path(), photos, flavour == Flavour::Gcp ? QStringLiteral("ownclass") : QString());
            DataController data(&sql);
            LoopController controller(data, &sql);
            UploadManager mgr;
            StandIn server;
            if (which == QLatin1String("thirdRefused"))
                server.policy = [](int n) { return n % 3 == 0 ? Answer::Refuse : Answer::Accept; };
            if (which == QLatin1String("silent"))
                server.policy = [](int n) { return n >= 20 ? Answer::Silent : Answer::Accept; };
            if (which == QLatin1String("stop"))
                server.onRequest = [&controller](int n) { if (n == 10) controller.stopSendRun(); };
            QVERIFY(server.start());
            configureFlavour(mgr, controller, server, flavour);
            press(controller, waiting(sql));
            const QString message = controller.sendRunStopMessageForTest();
            qInfo() << int(flavour) << which << "asked" << server.requests << "sent" << succeeded(sql, photos)
                    << "annotation steps" << server.otherRequests << message.left(90);
            QVERIFY2(server.requests > 0, "nothing reached the stand-in");
            if (which == QLatin1String("accepted")) {
                QCOMPARE(server.requests, photos);
                eachAskedAtMostOnce(server);
                QCOMPARE(succeeded(sql, photos), photos);
                QCOMPARE(message, QString());
            } else if (which == QLatin1String("thirdRefused")) {
                QCOMPARE(server.requests, photos);
                eachAskedAtMostOnce(server);
                const int refused = photos / 3;
                QCOMPARE(succeeded(sql, photos), photos - refused);
                QCOMPARE(waiting(sql).size(), refused);
                StandIn again;
                QVERIFY(again.start());
                configureFlavour(mgr, controller, again, flavour);
                press(controller, waiting(sql));
                QCOMPARE(again.requests, refused);
                eachAskedAtMostOnce(again);
            } else if (which == QLatin1String("silent")) {
                eachAskedAtMostOnce(server, 2);
                QVERIFY2(server.requests < photos, "the run went on through a silent server");
                const auto numbers = report(message);
                QCOMPARE(numbers.first, succeeded(sql, photos));
                QCOMPARE(numbers.first + numbers.second, photos);
            } else {
                QVERIFY2(server.requests >= 10 && server.requests <= 10 + sendBatchSize, qPrintable(QString::number(server.requests)));
                eachAskedAtMostOnce(server);
                const auto numbers = report(message);
                QCOMPARE(numbers.first, succeeded(sql, photos));
                QCOMPARE(numbers.first + numbers.second, photos);
                QVERIFY(message.contains(QStringLiteral("stopped")));
            }
        }
    }

private slots:
    void roboflowFourCases() { fourCases(Flavour::Roboflow); }
    // Google Cloud takes the photos of the built-in model only, and the stubbed DataController has no
    // PackManager, so no pack is the built-in one: every photo is refused before it is asked.
    void googleCloudFourCases()
    {
        if (!qEnvironmentVariableIsSet("SENDLOOP_GCP"))
            QSKIP("needs a built-in pack in the stub (set SENDLOOP_GCP to see the refusal)");
        fourCases(Flavour::Gcp);
    }

    // A file replaced since its boxes were drawn stays on the phone, with the reason
    void aReplacedFileIsNotSent()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 40;
        queue(sql, folder.path(), photos);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        changedFilesForTest.clear();
        for (int i = 0; i < photos; i += 5)
            changedFilesForTest.insert(photoName(i));
        press(controller, waiting(sql));
        QCOMPARE(server.requests, photos - photos / 5); // a replaced file never reaches the server
        QCOMPARE(succeeded(sql, photos), photos - photos / 5);
        int failedWithReason = 0;
        for (int i = 0; i < photos; i += 5) {
            const auto row = sql.selectSendHistoryRecordByFileHash(photoName(i));
            if (row && row->sendFileStatus != sendStatus::succeeded
                && row->sendFileComment.contains(QLatin1String("changed")))
                ++failedWithReason;
        }
        QCOMPARE(failedWithReason, photos / 5);
        changedFilesForTest.clear();
    }

    void allAccepted()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 250;
        queue(sql, folder.path(), photos);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        QCOMPARE(server.requests, photos);
        eachAskedAtMostOnce(server);
        QCOMPARE(succeeded(sql, photos), photos);
        QCOMPARE(controller.sendRunStopMessageForTest(), QString());
        QCOMPARE(waiting(sql).size(), 0);
    }

    void everyThirdRefused()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 250;
        queue(sql, folder.path(), photos);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        server.policy = [](int n) { return n % 3 == 0 ? Answer::Refuse : Answer::Accept; };
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        QCOMPARE(server.requests, photos); // the refusals hold none back
        eachAskedAtMostOnce(server);
        const int refused = photos / 3;
        QCOMPARE(succeeded(sql, photos), photos - refused);
        QCOMPARE(controller.sendRunStopMessageForTest(), QString());
        // The next press asks the refused ones once each, and no other
        QCOMPARE(waiting(sql).size(), refused);
        StandIn again;
        QVERIFY(again.start());
        configure(mgr, controller, again.url());
        press(controller, waiting(sql));
        QCOMPARE(again.requests, refused);
        eachAskedAtMostOnce(again);
    }

    void silentFromPhoto50()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 250;
        queue(sql, folder.path(), photos);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        server.policy = [](int n) { return n >= 50 ? Answer::Silent : Answer::Accept; };
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        QElapsedTimer clock;
        clock.start();
        press(controller, waiting(sql));
        qInfo() << "silent from 50: asked" << server.requests << "in" << clock.elapsed() << "ms:"
                << controller.sendRunStopMessageForTest();
        eachAskedAtMostOnce(server, 2);
        // The run ends by itself soon after five photos got no answer (the batches in flight
        // finish, each photo may be asked a second time)
        QVERIFY2(server.requests <= 49 + 2 * (2 * sendBatchSize), qPrintable(QString::number(server.requests)));
        const auto numbers = report(controller.sendRunStopMessageForTest());
        QCOMPARE(numbers.first, succeeded(sql, photos));
        QCOMPARE(numbers.first + numbers.second, photos);
    }

    void networkGoneAndBack()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 250;
        queue(sql, folder.path(), photos);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        const quint16 port = server.serverPort();
        server.onAnswered = [&server](int n) {
            if (n == 60)
                server.close(); // from here on, nothing listens
        };
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        qInfo() << "network gone at 60:" << controller.sendRunStopMessageForTest();
        const int first = succeeded(sql, photos);
        QVERIFY2(first >= 60 && first <= 60 + sendBatchSize, qPrintable(QString::number(first)));
        // A fatal stop (no network, no access) ends the run with its own line; the counts are
        // told only for a stop by hand or by a server that does not answer
        const auto numbers = report(controller.sendRunStopMessageForTest());
        if (numbers.first < 0)
            QWARN("the end of a run stopped by 'no network' tells no sent/waiting numbers");
        else
            QCOMPARE(numbers.first, first);

        // The network is back
        StandIn back;
        QVERIFY(back.start(port));
        const auto rest = waiting(sql);
        QCOMPARE(rest.size(), photos - first);
        press(controller, rest);
        QCOMPARE(back.requests, photos - first);
        eachAskedAtMostOnce(back);
        QCOMPARE(succeeded(sql, photos), photos);
    }

    void stopAtPhoto30()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 250;
        queue(sql, folder.path(), photos);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        server.onRequest = [&controller](int n) {
            if (n == 30)
                controller.stopSendRun();
        };
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        QVERIFY2(server.requests >= 30 && server.requests <= 30 + sendBatchSize, qPrintable(QString::number(server.requests)));
        eachAskedAtMostOnce(server);
        const auto numbers = report(controller.sendRunStopMessageForTest());
        QCOMPARE(numbers.first, succeeded(sql, photos));
        QCOMPARE(numbers.first + numbers.second, photos);
        QVERIFY(controller.sendRunStopMessageForTest().contains(QStringLiteral("stopped")));
        // A stop is not a failure: the next press asks only those not yet sent
        StandIn again;
        QVERIFY(again.start());
        configure(mgr, controller, again.url());
        press(controller, waiting(sql));
        QCOMPARE(again.requests, photos - numbers.first);
        QCOMPARE(succeeded(sql, photos), photos);
    }

    // The Send window's choices, with photos without boxes or not: each sends exactly the photos
    // it counts, among sent, changed, failed, boxless, emptied and missing ones
    void everyChoiceSendsWhatItCounts()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 8;
        queue(sql, folder.path(), photos);
        const QDateTime before(QDate(2026, 12, 1), QTime(10, 0));
        const QDateTime sent = before.addDays(1);
        const QDateTime after = before.addDays(2);
        const QString withBox = QStringLiteral("<annotation><object><name>0</name></object></annotation>");
        const QString empty = QStringLiteral("<annotation></annotation>");
        const auto boxes = [&sql](int photo, const QString &xml, const QDateTime &when) {
            AnnotationRecord record;
            record.userID = 1;
            record.fileID = photo + 1;
            record.annotationXML = xml;
            record.updateDate = when;
            QVERIFY(sql.addAnnotation(record));
        };
        const auto history = [&sql](int photo, int status, const QDateTime &when) {
            SendHistoryRecord record;
            record.fileHash = photoName(photo);
            record.sendAnnotationDate = when;
            record.sendAnnotationStatus = status;
            QVERIFY(sql.updateAnnotationSendByHash(record.fileHash, record));
            QSqlQuery query(sql.database());
            QVERIFY(query.exec(QStringLiteral("UPDATE SendHistory SET SendFileStatus = %1 WHERE FileHash = '%2'")
                                   .arg(status).arg(record.fileHash)));
        };
        boxes(0, withBox, before); history(0, sendStatus::succeeded, sent); // sent, unchanged
        boxes(1, withBox, after);  history(1, sendStatus::succeeded, sent); // changed since
        boxes(2, withBox, before); history(2, sendStatus::failed, sent);    // failed
        boxes(3, empty, before);                                            // no boxes, never sent
        boxes(4, empty, after);    history(4, sendStatus::succeeded, sent); // emptied since sent
        boxes(5, withBox, before);                                          // file gone below
        boxes(6, withBox, before);                                          // new
        boxes(7, empty, before);   history(7, sendStatus::succeeded, sent); // sent without boxes
        QVERIFY(QFile::remove(folder.path() + QLatin1Char('/') + photoName(5) + QStringLiteral(".jpg")));

        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        QStringList chosen; // every photo of the folder, as a filter or a selection would list them
        for (int i = 0; i < photos; ++i) {
            const QString path = QUrl::fromLocalFile(folder.path() + QLatin1Char('/') + photoName(i)
                                                     + QStringLiteral(".jpg")).toString();
            chosen << path;
            data.processImageByPathHash(path, photoName(i));
        }
        controller.setSelectedPhotos(chosen);

        const auto named = [](std::initializer_list<int> numbers) {
            QStringList names;
            for (const int n : numbers)
                names << photoName(n);
            return names;
        };
        const struct { const char *mode; QStringList sends; } choices[] = {
            {"newChangedBoxed", named({1, 2, 4, 6})},
            {"newChanged", named({1, 2, 3, 4, 6})},
            {"project", named({0, 1, 2, 3, 4, 6, 7})},
            {"allAnnotated", named({0, 1, 2, 4, 6})},
            {"selectedBoxed", named({0, 1, 2, 4, 6})},
            {"selected", named({0, 1, 2, 3, 4, 6, 7})},
            {"filteredBoxed", named({0, 1, 2, 4, 6})},
            {"filtered", named({0, 1, 2, 3, 4, 6, 7})},
        };
        for (const auto &choice : choices) {
            const QString mode = QLatin1String(choice.mode);
            QStringList counted;
            const QVariantList listed = controller.sendSheetPhotos(mode);
            for (const QVariant &photo : listed)
                counted << photo.toMap().value(QStringLiteral("fileHash")).toString();
            counted.sort();
            QVERIFY2(counted == choice.sends, qPrintable(mode + QStringLiteral(": ") + counted.join(QLatin1Char(' '))));
            QCOMPARE(controller.sendSheetPhotoCount(mode), int(choice.sends.size()));
        }
    }

    // K-57: photos of a model the project's destination does not take are "Not sent: N"; the rest is
    // the button's number, and the server gets exactly that
    void notSentPlusTheButtonIsEveryPhotoOfTheChoice_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("newChanged") << QStringLiteral("newChanged");
        QTest::newRow("newChangedBoxed") << QStringLiteral("newChangedBoxed");
    }
    void notSentPlusTheButtonIsEveryPhotoOfTheChoice()
    {
        QFETCH(QString, mode);
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        queue(sql, folder.path(), 6);                           // photos of test-pack: own server, takes them
        queue(sql, folder.path(), 4, QStringLiteral("other"));  // photos of other-pack: cloud destination, refuses them
        const QDateTime when(QDate(2026, 12, 1), QTime(10, 0));
        for (int fileId = 1; fileId <= 10; ++fileId) {
            AnnotationRecord record;
            record.userID = 1;
            record.fileID = fileId;
            record.annotationXML = QStringLiteral("<annotation><object><name>0</name></object></annotation>");
            record.updateDate = when;
            QVERIFY(sql.addAnnotation(record));
        }
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        mgr.migrateInstalledPacks({QStringLiteral("test-pack"), QStringLiteral("other-pack")});
        mgr.setEditingPackId(QStringLiteral("other-pack"));
        {
            const QString base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
            CloudConfig::setEndpointsForTests({{QStringLiteral("file"), QUrl(base + QStringLiteral("/file"))},
                                               {QStringLiteral("annotation"), QUrl(base + QStringLiteral("/annotation"))}});
            mgr.setDestinationId(QString::fromLatin1(UploadDestination::gcpId));
            Settings settings;
            settings.userName = QStringLiteral("tester");
            controller.updateSettings(settings);
        }

        const int everyPhoto = controller.sendSheetPhotoCount(mode);
        const QVariantList rows = controller.sendSheetPackRows(mode);
        QStringList checked;
        QVariantMap owners;
        int button = 0, refused = 0;
        for (const QVariant &item : rows) {
            const QVariantMap row = item.toMap();
            const QString owner = row.value(QStringLiteral("defaultOwnerPackId")).toString();
            if (!owner.isEmpty()) {
                checked << row.value(QStringLiteral("packId")).toString();
                button += row.value(QStringLiteral("photoCount")).toInt();
            } else if (row.value(QStringLiteral("setUp")).toBool()) {
                refused += row.value(QStringLiteral("photoCount")).toInt();
            }
            owners.insert(row.value(QStringLiteral("packId")).toString(),
                          QVariantMap{{QStringLiteral("ownerPackId"), owner},
                                      {QStringLiteral("photoSize"), QStringLiteral("original")},
                                      {QStringLiteral("imageQuality"), 100}});
        }
        qInfo().noquote() << "K57" << mode << "every photo" << everyPhoto << "button" << button
                          << "not sent" << refused << "rows" << rows.size();
        const QVariantList kept = mgr.filterPhotosForCheckedPacks(controller.sendSheetPhotos(mode), checked, owners);
        QList<QPair<QString, QString>> images;
        for (const QVariant &photo : kept)
            images.append(qMakePair(photo.toMap().value(QStringLiteral("fileName")).toString(),
                                    photo.toMap().value(QStringLiteral("fileHash")).toString()));
        press(controller, images);
        qInfo().noquote() << "K57" << mode << "server asked" << server.requests;
        QCOMPARE(button + refused, everyPhoto);
        QCOMPARE(server.requests, button);
        QVERIFY(button > 0 && refused > 0);
    }

    // A deleted class keeps its name in what is sent, as it does in an export
    void aDeletedClassKeepsItsNameInAnUpload()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        queue(sql, folder.path(), 1);
        DataController data(&sql);
        // The stubbed annotation of a photo with boxes is of class 1
        data.setImagesPredictionsByFileNameHash(photoName(0), {QVariantMap{{QStringLiteral("classId"), 1}}});
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        mgr.setHttpAnnotationUrl(server.url());
        press(controller, waiting(sql));
        QVERIFY2(server.received.contains("kept-name"), server.received.right(600).constData());
    }

    // A photo sent without a box is not one with boxes, though it has to be sent again
    void aPhotoThatNeverHadBoxesIsNotQueuedAsBoxed()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        queue(sql, folder.path(), 1);
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        QSqlQuery again(sql.database());
        QVERIFY(again.exec(QStringLiteral("UPDATE SendHistory SET SendFileStatus = %1").arg(sendStatus::rescheduled)));
        QCOMPARE(sql.selectUnsentFullImages(QString(), -1, false, false).size(), 1);
        QCOMPARE(sql.selectUnsentFullImages(QString(), -1, false, true).size(), 0);
    }

    void aFileIsGone()
    {
        QTemporaryDir folder;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int photos = 250;
        queue(sql, folder.path(), photos);
        QVERIFY(QFile::remove(folder.path() + QLatin1Char('/') + photoName(100) + QStringLiteral(".jpg")));
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        QCOMPARE(server.requests, photos - 1);
        eachAskedAtMostOnce(server);
        QCOMPARE(succeeded(sql, photos), photos - 1);
        const auto gone = sql.selectSendHistoryRecordByFileHash(photoName(100));
        QVERIFY(gone.has_value());
        QCOMPARE(gone->sendFileStatus, sendStatus::failed);
        QCOMPARE(gone->sendFileComment, QStringLiteral("The photo file is gone"));
        QCOMPARE(controller.sendRunStopMessageForTest(), QString());
    }

    // The app dies in the middle of a run (the child process leaves without cleaning up) and is
    // started again on the same database
    void theAppEndsInTheMiddleAndStartsAgain()
    {
        QTemporaryDir folder;
        const QString dbPath = folder.filePath(QStringLiteral("klamsy.db"));
        constexpr int photos = 250;
        {
            SqlDataManager sql(dbPath);
            QVERIFY(sql.initialize());
            queue(sql, folder.path(), photos);
        }
        QProcess child;
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        child.setEnvironment(QProcess::systemEnvironment() << QStringLiteral("SENDLOOP_CHILD=") + folder.path());
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("childRun")});
        QVERIFY(child.waitForFinished(120'000));
        QCOMPARE(child.exitCode(), 9);

        QStringList acceptedByTheFirst;
        QFile file(folder.filePath(QStringLiteral("asked.txt")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        acceptedByTheFirst = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);

        SqlDataManager sql(dbPath);
        QVERIFY(sql.initialize());
        const int done = succeeded(sql, photos);
        qInfo() << "child asked" << acceptedByTheFirst.size() << "recorded as sent" << done;
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        const auto rest = waiting(sql);
        QCOMPARE(rest.size(), photos - done);
        press(controller, rest);
        QCOMPARE(server.requests, photos - done);
        eachAskedAtMostOnce(server);
        QCOMPARE(succeeded(sql, photos), photos);
        int twice = 0;
        for (auto it = server.times.cbegin(); it != server.times.cend(); ++it)
            twice += acceptedByTheFirst.contains(it.key());
        qInfo() << "photos sent twice (in flight when the app ended):" << twice;
        QVERIFY(twice <= sendBatchSize);
    }

    void childRun()
    {
        const QString dir = qEnvironmentVariable("SENDLOOP_CHILD");
        if (dir.isEmpty())
            QSKIP("only as the child of theAppEndsInTheMiddleAndStartsAgain");
        SqlDataManager sql(dir + QStringLiteral("/klamsy.db"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        LoopController controller(data, &sql);
        UploadManager mgr;
        StandIn server;
        server.appendTo = dir + QStringLiteral("/asked.txt");
        server.onAnswered = [](int n) {
            if (n == 100)
                std::_Exit(9);
        };
        QVERIFY(server.start());
        configure(mgr, controller, server.url());
        press(controller, waiting(sql));
        QFAIL("the run was to be cut off");
    }
};

QTEST_GUILESS_MAIN(TestSendLoop)
#include "tst_sendloop.moc"
