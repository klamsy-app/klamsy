#include "uploaddestination.h"
#include "aimodelcontroller.h"
#include "brand.h"
#include "dataobject.h"
#include "fileutils.h"
#include "sharedstructs.h"
#include "sqldatamanager.h"
#include "test_aimodelcontroller.h"
#include "uploadmanager.h"

#include <QDomDocument>
#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlFile>
#include <QSet>
#include <QSignalSpy>
#include <QSettings>
#include <QSharedPointer>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTcpServer>
#include "fake_hub.h"
#include "huggingfaceupload.h"
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QTimer>
#include <QTime>
#include <QTranslator>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

namespace {
// Maps the UploadManager consent source string to Ukrainian so English substring matching fails.
class ConsentUkrainianTranslator final : public QTranslator
{
public:
    using QTranslator::QTranslator;
    bool isEmpty() const override { return false; }
    QString translate(const char *context, const char *sourceText, const char *disambiguation,
                      int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        if (context && qstrcmp(context, "UploadManager") == 0 && sourceText
            && QByteArray(sourceText).startsWith("Agree in Settings to send photos to")) {
            return QStringLiteral("У Налаштуваннях погодьтеся надсилати фото на %1.");
        }
        return {};
    }
};
// A decodable JPEG: original-size sends re-encode the photo, so plain bytes would be refused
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

// Landscape pixels (storedW x storedH) + EXIF Orientation=6 (rotate 90 CW) so upright is
// storedH x storedW. Left half red / right half blue → upright: red on top, blue on bottom.
QByteArray jpegWithOrientation6(int storedW, int storedH)
{
    QImage img(storedW, storedH, QImage::Format_RGB32);
    for (int y = 0; y < storedH; ++y) {
        for (int x = 0; x < storedW; ++x)
            img.setPixelColor(x, y, x < storedW / 2 ? QColor(220, 20, 20) : QColor(20, 20, 220));
    }
    QByteArray bareJpeg;
    {
        QBuffer buffer(&bareJpeg);
        buffer.open(QIODevice::WriteOnly);
        img.save(&buffer, "JPG", 95);
    }
    // Minimal big-endian TIFF APP1: one IFD entry, tag Orientation (0x0112) = 6.
    static const uchar app1[] = {
        0xff, 0xe1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0x00, 0x00, 0x4d, 0x4d, 0x00, 0x2a, 0x00, 0x00,
        0x00, 0x08, 0x00, 0x01, 0x01, 0x12, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x06, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00};
    return bareJpeg.left(2) + QByteArray(reinterpret_cast<const char *>(app1), int(sizeof(app1)))
           + bareJpeg.mid(2);
}
} // namespace

class TestUploadDestination : public QObject
{
    Q_OBJECT

public:
    static QString settingsIsolationPath()
    {
        return m_settingsIsolationDir.path();
    }

    static void initMain()
    {
        QStandardPaths::setTestModeEnabled(true);
        if (!m_settingsIsolationDir.isValid())
            qFatal("QTemporaryDir for QSettings isolation failed");
        const QString root = m_settingsIsolationDir.path();
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root);
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, root);
        QSettings::setPath(QSettings::NativeFormat, QSettings::SystemScope, root);
    }

private:
    static QTemporaryDir m_settingsIsolationDir;

private slots:
    void aClassWithoutANameIsNotSentAsABareNumber()
    {
        const QByteArray voc = "<annotation><object><name>5</name></object></annotation>";
        QString error;
        const auto body = UploadDestination::httpAnnotationBodyFromVoc(voc, {}, QStringLiteral("coco"), &error);
        QVERIFY2(body, qPrintable(error));
        QVERIFY(body->contains("<name>class_5</name>"));
    }

    void theCloudGetsItsOwnClassNumbersOrNothing()
    {
        const QByteArray voc = "<annotation><object><name>0</name></object><object><name>3</name></object>"
                               "<object><name>2</name></object></annotation>";
        QDomDocument doc;
        QVERIFY(UploadDestination::withServerClassNumbers(voc, {{0, 62}, {2, 1}}).isEmpty());
        QCOMPARE(UploadDestination::withServerClassNumbers(voc, {{0, 0}, {2, 2}, {3, 3}}), voc);
        QVERIFY(doc.setContent(UploadDestination::withServerClassNumbers(voc, {{0, 62}, {2, 1}, {3, 73}})));
        const QDomNodeList names = doc.elementsByTagName(QStringLiteral("name"));
        QCOMPARE(names.count(), 3);
        QCOMPARE(names.at(0).toElement().text(), QStringLiteral("62"));
        QCOMPARE(names.at(1).toElement().text(), QStringLiteral("73"));
        QCOMPARE(names.at(2).toElement().text(), QStringLiteral("1"));
    }

    void roboflowProjectsAreAskedForWithTheKeyInAHeader()
    {
        const QNetworkRequest first = UploadDestination::roboflowListRequest(QString(), " secret ");
        QCOMPARE(first.url(), QUrl("https://api.roboflow.com/"));
        QCOMPARE(first.rawHeader("Authorization"), QByteArray("Bearer secret"));
        QCOMPARE(UploadDestination::roboflowListRequest("my-ws", "secret").url(),
                 QUrl("https://api.roboflow.com/my-ws"));
        // An answer that names no plain path segment is not put into an address
        QCOMPARE(UploadDestination::roboflowWorkspaceFrom(R"({"workspace":"my-ws"})"), QString("my-ws"));
        QCOMPARE(UploadDestination::roboflowWorkspaceFrom(R"({"workspace":"a/../b"})"), QString());
        QCOMPARE(UploadDestination::roboflowWorkspaceFrom("not json"), QString());
    }

    void onlyObjectDetectionProjectsAreOffered()
    {
        const QVariantList projects = UploadDestination::roboflowProjectsFrom(
            R"({"workspace":{"projects":[
                {"id":"ws/garden","name":"Garden","type":"object-detection","images":12},
                {"id":"ws/kinds","name":"Kinds","type":"single-label-classification","images":3},
                {"id":"ws/no name?","type":"object-detection"},
                {"id":"ws/sheds","type":"object-detection"}]}})");
        QCOMPARE(projects.size(), 2);
        QCOMPARE(projects.at(0).toMap().value("dataset").toString(), QString("garden"));
        QCOMPARE(projects.at(0).toMap().value("images").toInt(), 12);
        QCOMPARE(projects.at(1).toMap().value("name").toString(), QString("sheds"));
        QVERIFY(UploadDestination::roboflowProjectsFrom("{}").isEmpty());
    }

    void fileUrlForms()
    {
        QCOMPARE(FileUtils::localFileUrl(QStringLiteral("/storage/emulated/0/Pictures/x.jpg")),
                 QStringLiteral("file:///storage/emulated/0/Pictures/x.jpg"));
        QCOMPARE(FileUtils::localFileUrl(QStringLiteral("C:/Users/u/Pictures/x.jpg")),
                 QStringLiteral("file:///C:/Users/u/Pictures/x.jpg"));
        QCOMPARE(FileUtils::localFileUrl(QStringLiteral("/p/кіт #1 %2.jpg")),
                 QStringLiteral("file:///p/кіт %231 %252.jpg"));

        QCOMPARE(FileUtils::ensureFileUrl(QStringLiteral("C:/Users/u/x.jpg")),
                 QStringLiteral("file:///C:/Users/u/x.jpg"));
        QCOMPARE(FileUtils::ensureFileUrl(QStringLiteral("/home/u/x.jpg")),
                 QStringLiteral("file:///home/u/x.jpg"));
        const QStringList passThrough = {
            QStringLiteral("file:///C:/Users/u/x.jpg"),
            QStringLiteral("file:///storage/emulated/0/x.jpg"),
            QStringLiteral("content://media/external/images/media/42"),
            QStringLiteral("qrc:/images/x.png"),
        };
        for (const QString &url : passThrough)
            QCOMPARE(FileUtils::ensureFileUrl(url), url);

        QCOMPARE(FileUtils::localPathOf(QStringLiteral("file:///home/u/x.jpg")),
                 QStringLiteral("/home/u/x.jpg"));
        QCOMPARE(FileUtils::localPathOf(QStringLiteral("/home/u/x.jpg")),
                 QStringLiteral("/home/u/x.jpg"));
        QCOMPARE(FileUtils::localPathOf(QStringLiteral("content://media/42")),
                 QStringLiteral("content://media/42"));
        const QString hashName = QStringLiteral("/p/кіт #1 %2.jpg");
        QCOMPARE(FileUtils::localPathOf(FileUtils::localFileUrl(hashName)), hashName);
    }

    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_uploaddestination"));
        QSettings::setDefaultFormat(QSettings::IniFormat);

        QVERIFY2(QStandardPaths::isTestModeEnabled(),
                 "QStandardPaths test mode must be enabled before touching QSettings/config.ini");
        const QString isolation = settingsIsolationPath();
        QVERIFY2(!isolation.isEmpty() && QDir(isolation).exists(),
                 "QSettings isolation temp dir must exist");
        QSettings probe;
        probe.setValue(QStringLiteral("isolationProbe"), 1);
        probe.sync();
        const QString settingsFile = probe.fileName();
        QVERIFY2(settingsFile.startsWith(isolation),
                 qPrintable(QStringLiteral(
                     "QSettings file '%1' must be under isolation dir '%2'")
                                .arg(settingsFile, isolation)));
        const QString homeOrg = QDir::homePath() + QStringLiteral("/.config/KlamsyTestOrg");
        const QString homeIni = homeOrg + QStringLiteral("/tst_uploaddestination.ini");
        QVERIFY2(!QFileInfo::exists(homeIni),
                 qPrintable(QStringLiteral(
                     "QSettings must not write under $HOME: found '%1'").arg(homeIni)));
        const QString realPrefs = QDir::homePath() + QStringLiteral("/Library/Preferences");
        QVERIFY2(!settingsFile.startsWith(realPrefs),
                 qPrintable(QStringLiteral(
                     "QSettings file '%1' must not use native Preferences").arg(settingsFile)));
    }

    void noneRefusesToBuildRequests()
    {
        const auto dest = UploadDestination::create(QString::fromLatin1(UploadDestination::noneId));
        QCOMPARE(dest->id(), QString::fromLatin1(UploadDestination::noneId));
        QVERIFY(dest->host().isEmpty());
        QString error;
        UploadDestination::FileSend file;
        file.imageBody = "abc";
        file.fileName = QStringLiteral("a.jpg");
        file.userName = QStringLiteral("u");
        QVERIFY(!dest->fileRequest(file, &error));
        QVERIFY(error.contains(QStringLiteral("no upload destination")));
        UploadDestination::AnnotationSend anno;
        anno.annotationBody = "<a/>";
        anno.annotationFileName = QStringLiteral("a.xml");
        anno.userName = QStringLiteral("u");
        QVERIFY(!dest->annotationRequest(anno, &error));
    }

    void availableIdsAlwaysIncludeNone()
    {
        const QStringList ids = UploadDestination::availableIds();
        QVERIFY(ids.contains(QString::fromLatin1(UploadDestination::noneId)));
        QCOMPARE(ids.first(), QString::fromLatin1(UploadDestination::noneId));
    }

    // Differential check: the gcp builders must keep the wire format the previous
    // AiModelController hard-coded (username/filename[/resize], application/octet-stream for
    // files; username/name/overwrite[/resize], text/plain for annotations).
    void gcpFileRequestMatchesPreviousWireFormat_data()
    {
        QTest::addColumn<bool>("resized");
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<QString>("expectedQuery");

        QTest::newRow("full") << false << 0 << 0
                              << QStringLiteral("username=tester&filename=photo.jpg");
        QTest::newRow("resized") << true << 640 << 480
                                 << QStringLiteral("username=tester&filename=photo.jpg&resize=640x480");
        QTest::newRow("resized but zero size ignored") << true << 0 << 0
                                                       << QStringLiteral("username=tester&filename=photo.jpg");
    }

    void gcpFileRequestMatchesPreviousWireFormat()
    {
        QFETCH(bool, resized);
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(QString, expectedQuery);

        UploadDestination::FileSend send;
        send.imageBody = QByteArrayLiteral("Ym9keQ==");
        send.fileName = QStringLiteral("photo.jpg");
        send.userName = QStringLiteral("tester");
        send.resized = resized;
        send.imageWidth = width;
        send.imageHeight = height;

        const auto req = UploadDestination::gcpFileRequestAt(
            QUrl(QStringLiteral("https://example.test/file")), send);
        QCOMPARE(req.contentType, QByteArrayLiteral("application/octet-stream"));
        QCOMPARE(req.body, send.imageBody);
        QCOMPARE(req.url.scheme(), QStringLiteral("https"));
        QCOMPARE(req.url.host(), QStringLiteral("example.test"));
        QCOMPARE(req.url.path(), QStringLiteral("/file"));
        // QUrlQuery order matches addQueryItem order used before the refactor
        QCOMPARE(QUrlQuery(req.url).toString(QUrl::FullyEncoded), expectedQuery);
    }

    void gcpAnnotationRequestMatchesPreviousWireFormat_data()
    {
        QTest::addColumn<bool>("overwrite");
        QTest::addColumn<bool>("resized");
        QTest::addColumn<QString>("expectedQuery");

        QTest::newRow("overwrite") << true << false
                                   << QStringLiteral("username=tester&name=photo.xml&overwrite=true");
        QTest::newRow("no overwrite") << false << false
                                      << QStringLiteral("username=tester&name=photo.xml");
        QTest::newRow("resized overwrite") << true << true
                                           << QStringLiteral("username=tester&name=photo.xml&overwrite=true&resize=640x480");
    }

    void gcpAnnotationRequestMatchesPreviousWireFormat()
    {
        QFETCH(bool, overwrite);
        QFETCH(bool, resized);
        QFETCH(QString, expectedQuery);

        UploadDestination::AnnotationSend send;
        send.annotationBody = QByteArrayLiteral("<annotation/>");
        send.annotationFileName = QStringLiteral("photo.xml");
        send.userName = QStringLiteral("tester");
        send.overwrite = overwrite;
        send.resized = resized;
        send.imageWidth = 640;
        send.imageHeight = 480;

        const auto req = UploadDestination::gcpAnnotationRequestAt(
            QUrl(QStringLiteral("https://example.test/annotation")), send);
        QCOMPARE(req.contentType, QByteArrayLiteral("text/plain"));
        QCOMPARE(req.body, send.annotationBody);
        QCOMPARE(req.url.path(), QStringLiteral("/annotation"));
        QCOMPARE(QUrlQuery(req.url).toString(QUrl::FullyEncoded), expectedQuery);
    }

    void httpIsAlwaysListedAndNeedsAUrl()
    {
        const QStringList ids = UploadDestination::availableIds();
        QVERIFY(ids.contains(QString::fromLatin1(UploadDestination::httpId)));
        const auto bare = UploadDestination::create(QString::fromLatin1(UploadDestination::httpId));
        QVERIFY(!bare->isConfigured());
        UploadDestination::HttpSettings settings;
        settings.fileUrl = QStringLiteral("https://example.org/upload");
        const auto ready = UploadDestination::createHttp(settings, QStringLiteral("secret"));
        QVERIFY(ready->isConfigured());
        QCOMPARE(ready->host(), QStringLiteral("example.org"));
    }

    void httpFileRequestJpegPutsDecodedBytesAndKey()
    {
        UploadDestination::HttpSettings settings;
        settings.fileUrl = QStringLiteral("https://example.org/upload");
        settings.body = QString::fromLatin1(UploadDestination::Body::jpeg);
        settings.keyHeader = QStringLiteral("Authorization");
        settings.keyPrefix = QStringLiteral("Bearer ");
        UploadDestination::FileSend send;
        send.imageBody = QByteArray("hello").toBase64();
        send.fileName = QStringLiteral("a.jpg");
        QString error;
        const auto req = UploadDestination::httpFileRequest(settings, send, QStringLiteral("tok"), &error);
        QVERIFY2(req, qPrintable(error));
        QCOMPARE(req->contentType, QByteArrayLiteral("image/jpeg"));
        QCOMPARE(req->body, QByteArray("hello"));
        QCOMPARE(req->headers.size(), 1);
        QCOMPARE(req->headers.at(0).first, QByteArrayLiteral("Authorization"));
        QCOMPARE(req->headers.at(0).second, QByteArrayLiteral("Bearer tok"));
        QVERIFY(req->url.toString().contains(QStringLiteral("name=a.jpg")));
    }

    void httpRefusesRemotePlainHttp()
    {
        UploadDestination::HttpSettings settings;
        settings.fileUrl = QStringLiteral("http://example.org/upload");
        UploadDestination::FileSend send;
        send.imageBody = QByteArray("x").toBase64();
        QString error;
        QVERIFY(!UploadDestination::httpFileRequest(settings, send, {}, &error));
        QVERIFY(error.contains(QStringLiteral("https")));
        settings.fileUrl = QStringLiteral("http://localhost:8080/upload");
        QVERIFY2(UploadDestination::httpFileRequest(settings, send, {}, &error), qPrintable(error));
    }

    void httpAnnotationOptional()
    {
        UploadDestination::HttpSettings settings;
        settings.fileUrl = QStringLiteral("https://example.org/upload");
        UploadDestination::AnnotationSend send;
        send.annotationBody = QByteArrayLiteral("<a/>");
        QString error;
        QVERIFY(!UploadDestination::httpAnnotationRequest(settings, send, {}, &error));
        QVERIFY(error.contains(QStringLiteral("no annotation address")));
    }

    void roboflowIsAlwaysListedAndNeedsDatasetAndKey()
    {
        const QStringList ids = UploadDestination::availableIds();
        QVERIFY(ids.contains(QString::fromLatin1(UploadDestination::roboflowDatasetId)));
        const auto bare = UploadDestination::create(
            QString::fromLatin1(UploadDestination::roboflowDatasetId));
        QVERIFY(!bare->isConfigured());
        QCOMPARE(bare->host(), QString::fromLatin1(UploadDestination::roboflowHost));
        UploadDestination::RoboflowSettings settings;
        settings.dataset = QStringLiteral("wbirds");
        const auto ready = UploadDestination::createRoboflow(settings, QStringLiteral("secret"));
        QVERIFY(ready->isConfigured());
    }

    void roboflowFileRequestMatchesUploadApi()
    {
        UploadDestination::RoboflowSettings settings;
        settings.dataset = QStringLiteral("wbirds");
        settings.split = QStringLiteral("train");
        UploadDestination::FileSend send;
        send.imageBody = QByteArray("hello").toBase64();
        send.fileName = QStringLiteral("photo.jpg");
        QString error;
        const auto req = UploadDestination::roboflowFileRequest(settings, send, QStringLiteral("tok"), &error);
        QVERIFY2(req, qPrintable(error));
        QCOMPARE(req->url.host(), QString::fromLatin1(UploadDestination::roboflowHost));
        QCOMPARE(req->url.path(), QStringLiteral("/dataset/wbirds/upload"));
        QCOMPARE(QUrlQuery(req->url).queryItemValue(QStringLiteral("name")), QStringLiteral("photo.jpg"));
        QCOMPARE(QUrlQuery(req->url).queryItemValue(QStringLiteral("split")), QStringLiteral("train"));
        QCOMPARE(req->body, send.imageBody);
        QCOMPARE(req->headers.size(), 1);
        QCOMPARE(req->headers.at(0).first, QByteArrayLiteral("Authorization"));
        QCOMPARE(req->headers.at(0).second, QByteArrayLiteral("Bearer tok"));
    }

    void roboflowAnnotationNeedsImageId()
    {
        UploadDestination::RoboflowSettings settings;
        settings.dataset = QStringLiteral("wbirds");
        UploadDestination::AnnotationSend send;
        send.annotationBody = QByteArrayLiteral("{\"annotationFile\":\"0 0.5 0.5 0.1 0.1\\n\"}");
        send.annotationFileName = QStringLiteral("photo.txt");
        QString error;
        QVERIFY(!UploadDestination::roboflowAnnotationRequest(settings, send, QStringLiteral("tok"), &error));
        QVERIFY(error.contains(QStringLiteral("image id")));
        send.remoteImageId = QStringLiteral("abc123");
        const auto req = UploadDestination::roboflowAnnotationRequest(settings, send, QStringLiteral("tok"),
                                                                      &error);
        QVERIFY2(req, qPrintable(error));
        QCOMPARE(req->url.path(), QStringLiteral("/dataset/wbirds/annotate/abc123"));
        QCOMPARE(QUrlQuery(req->url).queryItemValue(QStringLiteral("name")), QStringLiteral("photo.txt"));
        QCOMPARE(req->contentType, QByteArrayLiteral("application/json"));
        QCOMPARE(req->body, send.annotationBody);
    }

    void roboflowYoloBodyFromVoc()
    {
        const QByteArray voc = R"(<?xml version="1.0"?>
<annotation>
  <size><width>200</width><height>100</height></size>
  <object><name>16</name><bndbox>
    <xmin>50</xmin><ymin>20</ymin><xmax>150</xmax><ymax>80</ymax>
  </bndbox></object>
</annotation>)";
        QMap<int, QString> labels{{16, QStringLiteral("helmet")}};
        QString error;
        const auto body = UploadDestination::roboflowAnnotationBodyFromVoc(voc, labels, &error);
        QVERIFY2(body, qPrintable(error));
        const QJsonObject json = QJsonDocument::fromJson(*body).object();
        QCOMPARE(json.value(QStringLiteral("labelmap")).toObject().value(QStringLiteral("16")).toString(),
                 QStringLiteral("helmet"));
        const QString yolo = json.value(QStringLiteral("annotationFile")).toString().trimmed();
        // centre 100,50 → 0.5,0.5; size 100x60 → 0.5,0.6
        QCOMPARE(yolo, QStringLiteral("16 0.500000 0.500000 0.500000 0.600000"));
    }

    void roboflowRefusesBadDatasetSlug()
    {
        QVERIFY(!UploadDestination::isRoboflowDatasetSlug(QString()));
        QVERIFY(!UploadDestination::isRoboflowDatasetSlug(QStringLiteral("a/b")));
        QVERIFY(UploadDestination::isRoboflowDatasetSlug(QStringLiteral("wbirds")));
        QVERIFY(UploadDestination::isRoboflowDatasetSlug(QStringLiteral("my-project_1")));
    }

    void publishableRoboflowKeyStartsWithRf()
    {
        QVERIFY(UploadDestination::isPublishableRoboflowKey(QStringLiteral("rf_abc")));
        QVERIFY(UploadDestination::isPublishableRoboflowKey(QStringLiteral("  rf_x")));
        QVERIFY(!UploadDestination::isPublishableRoboflowKey(QStringLiteral("private_key")));
        QVERIFY(!UploadDestination::isPublishableRoboflowKey(QString()));
    }

    void sendRowStatusNeverUpgradesFail()
    {
        using namespace UploadDestination;
        QCOMPARE(nextSendRowStatus(QString::fromLatin1(rowStart), true, true),
                 QString::fromLatin1(rowPhotoOk));
        QCOMPARE(nextSendRowStatus(QString::fromLatin1(rowPhotoOk), false, true),
                 QString::fromLatin1(rowDone));
        QCOMPARE(nextSendRowStatus(QString::fromLatin1(rowStart), true, false),
                 QString::fromLatin1(rowFail));
        QCOMPARE(nextSendRowStatus(QString::fromLatin1(rowFail), false, true),
                 QString::fromLatin1(rowFail));
        QCOMPARE(nextSendRowStatus(QString::fromLatin1(rowPhotoOk), false, false),
                 QString::fromLatin1(rowFail));
        // Legitimate “done without annotation POST” stays green when success=true
        QCOMPARE(nextSendRowStatus(QString::fromLatin1(rowPhotoOk), false, true),
                 QString::fromLatin1(rowDone));
    }

    void fileNameWithoutUserStripsAccountSegment()
    {
        const QString withUser =
            QStringLiteral("20261124_144044_user@example.com_2160_895f10.jpg");
        const QString stripped =
            UploadDestination::fileNameWithoutUser(withUser, QStringLiteral("user@example.com"));
        QCOMPARE(stripped, QStringLiteral("20261124_144044_2160_895f10.jpg"));
        // GCP path keeps the original when the caller does not strip
        QCOMPARE(UploadDestination::fileNameWithoutUser(withUser, QString()), withUser);
        QCOMPARE(UploadDestination::fileNameWithoutUser(withUser, QStringLiteral("other")), withUser);
    }

    void fileNameWithResizedSideUsesScaledSmallerSide()
    {
        using UploadDestination::fileNameWithResizedSide;
        const QSize box(1024, 1024);
        // Camera photo name (date_time_id) with an account segment before the side.
        QCOMPARE(fileNameWithResizedSide(
                     QStringLiteral("20261128_212428_7bb4189f_user@example.com_2160_кіт_2db8ef.jpg"),
                     QSize(2160, 2160), box),
                 QStringLiteral("20261128_212428_7bb4189f_user@example.com_1024_кіт_2db8ef.jpg"));
        // No account segment, no classes: the side sits right before the hash.
        QCOMPARE(fileNameWithResizedSide(QStringLiteral("20261128_212428_7bb4189f_2160_2db8ef.jpg"),
                                         QSize(2160, 2160), box),
                 QStringLiteral("20261128_212428_7bb4189f_1024_2db8ef.jpg"));
        // Landscape 4000x3000 scales to 1024x768.
        QCOMPARE(fileNameWithResizedSide(QStringLiteral("20261128_212428_ab12cd34_3000_2db8ef.jpg"),
                                         QSize(4000, 3000), box),
                 QStringLiteral("20261128_212428_ab12cd34_768_2db8ef.jpg"));
        // Camera base name already contains _<side> (IMG_3024); replace only the dimension
        // segment generateFileNameWithAnnotations wrote (the last _3024 before classes/hash).
        QCOMPARE(fileNameWithResizedSide(
                     QStringLiteral("IMG_3024_user_3024_M-21_abc123.jpg"), QSize(4032, 3024),
                     QSize(1024, 1024)),
                 QStringLiteral("IMG_3024_user_768_M-21_abc123.jpg"));
        // Unknown size or no matching segment: unchanged.
        const QString name = QStringLiteral("20261128_212428_7bb4189f_2160_2db8ef.jpg");
        QCOMPARE(fileNameWithResizedSide(name, QSize(), box), name);
        QCOMPARE(fileNameWithResizedSide(name, QSize(3000, 4000), box), name);
    }

    // Opening the send sheet must not rebuild destination choices for every radio bind:
    // at most two sendSheetPhotos calls (current mode rows + other mode count).
    void sendSheetOpenCallsPhotosAtMostTwice()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        controller.setUploadManager(&mgr);

        controller.resetSendSheetPhotosCallCountForTest();
        // Same sequence SendSheet.openSheet/refresh uses: rows for the active mode, count-only
        // for the other mode's radio label.
        const QVariantList rows = controller.sendSheetPackRows(QStringLiteral("newChanged"));
        Q_UNUSED(rows);
        QCOMPARE(controller.sendSheetPhotoCount(QStringLiteral("project")), 0);
        QVERIFY2(controller.sendSheetPhotosCallCountForTest() <= 2,
                 qPrintable(QStringLiteral("sendSheetPhotos called %1 times")
                                .arg(controller.sendSheetPhotosCallCountForTest())));
    }

    // A build that cannot send must not start a run from the sheet, even if QML is bypassed.
    void sendFromSheetRefusedWhenSendingDisabled()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        controller.setSendingAllowed(false);
        // A run that starts and ends inside the call also leaves sendRunActive false, so
        // count the start signal: a refused send never begins a run.
        QSignalSpy runSpy(&controller, &AiModelController::sendRunActiveChanged);
        controller.startSendFromSheet(QStringLiteral("project"), {QStringLiteral("pack")});
        controller.sendUpdatedFullImages(true);
        QCOMPARE(runSpy.count(), 0);
        QVERIFY(!controller.sendRunActive());
    }

    void uploadRequestDisablesHttp2()
    {
        QNetworkRequest request(QUrl(QStringLiteral("https://api.roboflow.com/dataset/x/upload")));
        UploadDestination::configureUploadNetworkRequest(&request);
        QCOMPARE(request.attribute(QNetworkRequest::Http2AllowedAttribute).toBool(), false);
        QCOMPARE(request.transferTimeout(), UploadDestination::uploadTransferTimeoutMs);
        const QVariant redirectPolicy =
            request.attribute(QNetworkRequest::RedirectPolicyAttribute);
        QVERIFY2(redirectPolicy.isValid(),
                 "configureUploadNetworkRequest must set RedirectPolicyAttribute");
        QCOMPARE(redirectPolicy.toInt(), int(QNetworkRequest::ManualRedirectPolicy));
    }

    // A 307 to another host must not be followed: the key header stays on the first hop.
    // Photo and annotation hosts each need consent; the annotation request omits the key
    // until that host is allowed.
    void httpSeparateAnnotationHostNeedsOwnConsentAndKey()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("HttpDualHostConsent"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("dual-host")});
        mgr.setEditingPackId(QStringLiteral("dual-host"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://127.0.0.1:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("dual-host-secret"));
        mgr.setHttpKeyHeader(QStringLiteral("Authorization"));

        const QVariantMap active = mgr.active();
        const QStringList hosts = active.value(QStringLiteral("hosts")).toStringList();
        QCOMPARE(hosts.size(), 2);
        QVERIFY(hosts.contains(QStringLiteral("localhost")));
        QVERIFY(hosts.contains(QStringLiteral("127.0.0.1")));

        // Consent only for the photo host → still NoConsent (annotation host missing).
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        QVERIFY(!QSettings().value(QStringLiteral("upload/allowed/127.0.0.1"), false).toBool());
        QCOMPARE(mgr.cannotSendPackStatus(QStringLiteral("dual-host"), QStringLiteral("u@example.com"))
                     .value(QStringLiteral("code"))
                     .toString(),
                 QStringLiteral("NoConsent"));
        QVERIFY(!mgr.allowed());

        // Annotation request must not carry the key while 127.0.0.1 is not consented.
        auto dest = mgr.sharedDestinationFromSettings(mgr.packSettingsSnapshot(QStringLiteral("dual-host")));
        QVERIFY(dest);
        UploadDestination::AnnotationSend send;
        send.annotationBody = QByteArrayLiteral("anno");
        send.annotationFileName = QStringLiteral("a.txt");
        QString error;
        const auto req = dest->annotationRequest(send, &error);
        QVERIFY2(req.has_value(), qPrintable(error));
        for (const auto &header : req->headers)
            QVERIFY2(!header.second.contains(QByteArrayLiteral("dual-host-secret")),
                     qPrintable(QString::fromUtf8(header.second)));

        // Consent for both hosts → send allowed; annotation request includes the key.
        QSettings().setValue(QStringLiteral("upload/allowed/127.0.0.1"), true);
        QVERIFY(mgr.allowed());
        QCOMPARE(mgr.cannotSendPackStatus(QStringLiteral("dual-host"), QStringLiteral("u@example.com"))
                     .value(QStringLiteral("code"))
                     .toString(),
                 QStringLiteral("Ok"));
        dest = mgr.sharedDestinationFromSettings(mgr.packSettingsSnapshot(QStringLiteral("dual-host")));
        const auto keyed = dest->annotationRequest(send, &error);
        QVERIFY2(keyed.has_value(), qPrintable(error));
        bool sawKey = false;
        for (const auto &header : keyed->headers) {
            if (header.second.contains(QByteArrayLiteral("dual-host-secret")))
                sawKey = true;
        }
        QVERIFY(sawKey);

        // setAllowed toggles every host the destination names.
        mgr.setAllowed(false);
        QVERIFY(!QSettings().value(QStringLiteral("upload/allowed/localhost"), false).toBool());
        QVERIFY(!QSettings().value(QStringLiteral("upload/allowed/127.0.0.1"), false).toBool());
        mgr.setAllowed(true);
        QVERIFY(QSettings().value(QStringLiteral("upload/allowed/localhost"), false).toBool());
        QVERIFY(QSettings().value(QStringLiteral("upload/allowed/127.0.0.1"), false).toBool());

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void uploadRedirectIsNotFollowedAndKeyStaysOffSecondHost()
    {
        QTcpServer target;
        QVERIFY(target.listen(QHostAddress::LocalHost));
        int targetHits = 0;
        QByteArray targetAuth;
        QObject::connect(&target, &QTcpServer::newConnection, &target, [&]() {
            QTcpSocket *sock = target.nextPendingConnection();
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, &targetHits, &targetAuth]() {
                const QByteArray req = sock->readAll();
                ++targetHits;
                for (const QByteArray &line : req.split('\n')) {
                    if (line.toLower().startsWith("authorization:"))
                        targetAuth = line.trimmed();
                }
                sock->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                sock->disconnectFromHost();
            });
        });

        QTcpServer redirector;
        QVERIFY(redirector.listen(QHostAddress::LocalHost));
        int redirectHits = 0;
        const QByteArray location =
            QByteArrayLiteral("http://127.0.0.1:") + QByteArray::number(target.serverPort())
            + QByteArrayLiteral("/elsewhere");
        QObject::connect(&redirector, &QTcpServer::newConnection, &redirector, [&]() {
            QTcpSocket *sock = redirector.nextPendingConnection();
            QObject::connect(sock, &QTcpSocket::readyRead, sock,
                             [sock, &redirectHits, location]() {
                                 Q_UNUSED(sock->readAll());
                                 ++redirectHits;
                                 sock->write("HTTP/1.1 307 Temporary Redirect\r\nLocation: "
                                             + location + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                                 sock->disconnectFromHost();
                             });
        });

        const QUrl uploadUrl(QStringLiteral("http://127.0.0.1:%1/upload")
                                 .arg(redirector.serverPort()));
        QNetworkRequest request(uploadUrl);
        UploadDestination::configureUploadNetworkRequest(&request);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("image/jpeg"));
        const QByteArray secretKey = QByteArrayLiteral("secret-upload-key-never-redirect");
        request.setRawHeader(QByteArrayLiteral("Authorization"),
                             QByteArrayLiteral("Bearer ") + secretKey);

        QNetworkAccessManager manager;
        QNetworkReply *reply = manager.post(request, QByteArrayLiteral("jpeg-bytes"));
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QCOMPARE(redirectHits, 1);
        QCOMPARE(targetHits, 0);
        QVERIFY2(targetAuth.isEmpty() || !targetAuth.contains(secretKey),
                 qPrintable(QString::fromUtf8(targetAuth)));
        QCOMPARE(status, 307);
        QVERIFY(UploadDestination::isUploadRedirectStatus(status));
        QCOMPARE(UploadDestination::uploadFailureComment(reply->error(), reply->errorString(), false,
                                                         status),
                 QStringLiteral("the server redirected the upload — not followed"));
        reply->deleteLater();
    }

    void retryableUploadNetworkErrorsMatchPhoneFailures()
    {
        QVERIFY(UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::RemoteHostClosedError, QStringLiteral("Connection closed")));
        QVERIFY(UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::ProtocolFailure,
            QStringLiteral("Error transferring … - server replied: Protocol failure")));
        QVERIFY(UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::UnknownNetworkError,
            QStringLiteral("unable to maintain the header compression context")));
        QVERIFY(UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::TimeoutError, QStringLiteral("Operation canceled")));
        // Qt 6.7.3 transfer timeout: OperationCanceledError only when our marker says so.
        QVERIFY(UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::OperationCanceledError, QStringLiteral("Operation canceled"), true));
        QVERIFY(!UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::OperationCanceledError, QStringLiteral("Operation canceled"), false));
        QCOMPARE(UploadDestination::uploadFailureComment(
                     QNetworkReply::OperationCanceledError, QStringLiteral("Operation canceled"),
                     true),
                 QStringLiteral("Timed out — try again"));
        QVERIFY(!UploadDestination::isRetryableUploadNetworkError(QNetworkReply::NoError, {}));
        // A finished reply with NoError is success even if a stale timeout marker was set.
        QVERIFY(!UploadDestination::isRetryableUploadNetworkError(QNetworkReply::NoError, {}, true));
        QVERIFY(!UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::AuthenticationRequiredError, QStringLiteral("Unauthorized")));
        QVERIFY(!UploadDestination::isRetryableUploadNetworkError(
            QNetworkReply::ContentNotFoundError, QStringLiteral("Not Found")));
    }

    // Transfer timeout is retried once like other transient errors, then the photo is a failed
    // row with a fixed message — not fatal for the rest of the run.
    void uploadTimeoutRetriesThenFailsPhotoNotRun()
    {
        QVERIFY(!UploadDestination::isFatalUploadFailure(
            QNetworkReply::TimeoutError, 0, QStringLiteral("Operation canceled")));
        QCOMPARE(UploadDestination::uploadFailureComment(QNetworkReply::TimeoutError,
                                                         QStringLiteral("Operation canceled")),
                 QStringLiteral("Timed out — try again"));

        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadTimeoutRow"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        FileRecord seed;
        seed.fileName = QStringLiteral("timeout.jpg");
        seed.fileHash = QStringLiteral("timeouthash");
        seed.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(seed);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = QStringLiteral("timeouthash");
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/timeout.jpg"),
                                                   QStringLiteral("timeouthash"), false);
        // Fake final reply after the post path would have retried once.
        controller.driveImageUploadReplyForTest(QStringLiteral("timeouthash"), false,
                                                QNetworkReply::TimeoutError, 0, {},
                                                QStringLiteral("Operation canceled"));

        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("timeouthash"));
        QVERIFY(after.has_value());
        QCOMPARE(after->sendFileComment, QStringLiteral("Timed out — try again"));
        QCOMPARE(controller.sendRunStopMessageForTest(), QString()); // not fatal for the run

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Qt 6.7.3 setTransferTimeout finishes as OperationCanceledError: marked timeout retries once
    // through postUploadRequest, then the photo gets "Timed out — try again".
    void operationCanceledTransferTimeoutRetriesOnceViaPost()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadOpCanceledTimeout"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        FileRecord seed;
        seed.fileName = QStringLiteral("opcancel.jpg");
        seed.fileHash = QStringLiteral("opcancelhash");
        seed.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(seed);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = QStringLiteral("opcancelhash");
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        QTemporaryFile photo;
        QVERIFY(photo.open());
        photo.write(tinyJpeg());
        photo.flush();

        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photo.fileName()).toString(),
                                                   QStringLiteral("opcancelhash"), false);
        QCOMPARE(controller.pendingUploads.size(), 1);

        // First attempt: marked transfer timeout → OperationCanceledError → retry.
        controller.pendingUploads.first()->setProperty(
            UploadDestination::uploadTransferTimedOutProperty, true);
        controller.pendingUploads.first()->finishWith(
            QNetworkReply::OperationCanceledError, 0, {}, QStringLiteral("Operation canceled"));
        QCoreApplication::processEvents();
        QCOMPARE(controller.postedUploads.size(), 2);
        QCOMPARE(controller.pendingUploads.size(), 2);
        QVERIFY(!controller.pendingUploads.last().isNull());

        // Second attempt: same timeout → final failure comment, not a run stop.
        controller.pendingUploads.last()->setProperty(
            UploadDestination::uploadTransferTimedOutProperty, true);
        controller.pendingUploads.last()->finishWith(
            QNetworkReply::OperationCanceledError, 0, {}, QStringLiteral("Operation canceled"));
        QCoreApplication::processEvents();

        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("opcancelhash"));
        QVERIFY(after.has_value());
        QCOMPARE(after->sendFileComment, QStringLiteral("Timed out — try again"));
        QCOMPARE(controller.sendRunStopMessageForTest(), QString());

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // A photo already in the resized folder is the user's photo: it is sent without EXIF and is
    // still there after the send
    void resizedSendOfPhotoInResizedFolderKeepsItAndStripsExif()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadResizedFolder"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setPhotoSize(QString::fromLatin1(UploadDestination::photoSize1024));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        const QString hash = QStringLiteral("resizedfolderhash");
        FileRecord seed;
        seed.fileName = QStringLiteral("in-resized.jpg");
        seed.fileHash = hash;
        seed.updateDate = QDateTime(QDate(2026, 11, 30), QTime(12, 0));
        const int fileId = sql.addFile(seed);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = hash;
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        QVERIFY(controller.beginSendRun({}));
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString dir = tmpDir.filePath(QStringLiteral("in-resized-folder"));
        QVERIFY(QDir().mkpath(dir));
        const QString photoPath = QDir(dir).filePath(QStringLiteral("user-photo.jpg"));
        {
            QFile file(photoPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(jpegWithOrientation6(40, 20));
        }

        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photoPath).toString(), hash,
                                                   true);
        QCOMPARE(controller.postedUploads.size(), 1);
        QVERIFY2(!controller.postedUploads.first().body.contains(QByteArrayLiteral("Exif")),
                 "photo body must not carry EXIF");
        controller.pendingUploads.first()->finishWith(QNetworkReply::NoError, 200,
                                                      QByteArrayLiteral("{\"ok\":true}"));
        QCoreApplication::processEvents();
        while (!controller.pendingUploads.isEmpty() && !controller.pendingUploads.last().isNull()
               && controller.postedUploads.size() > 1) {
            controller.pendingUploads.last()->finishWith(QNetworkReply::NoError, 200,
                                                         QByteArrayLiteral("{\"ok\":true}"));
            QCoreApplication::processEvents();
            break;
        }
        controller.endSendRun();
        QCoreApplication::processEvents();
        QVERIFY2(QFile::exists(photoPath), "the user's photo must not be deleted after sending");

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // An original-size photo that cannot be decoded is not posted with an empty body
    void undecodableOriginalPhotoIsNotPosted()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadUndecodable"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        FileRecord seed;
        seed.fileName = QStringLiteral("broken.jpg");
        seed.fileHash = QStringLiteral("brokenhash");
        seed.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(seed);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = QStringLiteral("brokenhash");
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        QTemporaryFile photo;
        QVERIFY(photo.open());
        photo.write(QByteArrayLiteral("not a jpeg"));
        photo.flush();

        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photo.fileName()).toString(),
                                                   QStringLiteral("brokenhash"), false);
        QCOMPARE(controller.postedUploads.size(), 0);
        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("brokenhash"));
        QVERIFY(after.has_value());
        QCOMPARE(after->sendFileStatus, sendStatus::failed);
        QCOMPARE(after->sendFileComment, QStringLiteral("Could not prepare the photo for sending"));

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // A reply still in flight after the transfer-timeout elapsed must not be marked timed out
    // while progressing: success posts once; a late 4xx keeps the server message.
    void slowSuccessAndLate4xxAfterTransferTimeoutWindow()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadSlowSuccess4xx"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        auto seed = [&](const QString &hash, const QString &name) {
            FileRecord file;
            file.fileName = name;
            file.fileHash = hash;
            file.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
            const int fileId = sql.addFile(file);
            QVERIFY(fileId > 0);
            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            QVERIFY(sql.insertSendHistoryIfAbsent(send));
        };
        seed(QStringLiteral("slowokhash"), QStringLiteral("slowok.jpg"));
        seed(QStringLiteral("slow4xxhash"), QStringLiteral("slow4xx.jpg"));

        QTemporaryFile photoOk;
        QVERIFY(photoOk.open());
        photoOk.write(tinyJpeg());
        photoOk.flush();
        QTemporaryFile photoBad;
        QVERIFY(photoBad.open());
        photoBad.write(tinyJpeg());
        photoBad.flush();

        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photoOk.fileName()).toString(),
                                                   QStringLiteral("slowokhash"), false);
        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photoBad.fileName()).toString(),
                                                   QStringLiteral("slow4xxhash"), false);
        QCOMPARE(controller.pendingUploads.size(), 2);
        QCOMPARE(controller.postedUploads.size(), 2);

        QElapsedTimer wall;
        wall.start();
        // Inject elapsed past the transfer timeout without waiting on the wall clock.
        controller.setUploadTransferElapsedOverrideMsForTest(
            UploadDestination::uploadTransferTimeoutMs + 15'000);

        QVERIFY(!controller.pendingUploads.at(0).isNull());
        QVERIFY(!controller.pendingUploads.at(1).isNull());
        controller.pendingUploads.at(0)->finishWith(QNetworkReply::NoError, 200,
                                                    QByteArrayLiteral("{\"ok\":true}"));
        QCoreApplication::processEvents();

        auto photoPostCount = [&]() {
            int n = 0;
            for (const auto &posted : controller.postedUploads) {
                if (posted.url.toString().contains(QStringLiteral("/photo")))
                    ++n;
            }
            return n;
        };
        QCOMPARE(photoPostCount(), 2); // success must not re-POST the image

        const QByteArray badBody = QByteArrayLiteral(
            "{\"status\":\"Error\",\"message\":\"quota exceeded for project\"}");
        controller.pendingUploads.at(1)->finishWith(
            QNetworkReply::UnknownContentError, 400, badBody,
            QStringLiteral("Error transferring ... - server replied: Bad Request"));
        QCoreApplication::processEvents();
        QCOMPARE(photoPostCount(), 2); // late 4xx must not re-POST either

        const auto bad = sql.selectSendHistoryRecordByFileHash(QStringLiteral("slow4xxhash"));
        QVERIFY(bad.has_value());
        QVERIFY2(bad->sendFileComment.contains(QStringLiteral("quota exceeded"))
                     || bad->sendFileComment.contains(QStringLiteral("Bad Request")),
                 qPrintable(bad->sendFileComment));
        QVERIFY2(!bad->sendFileComment.contains(QStringLiteral("Timed out")),
                 qPrintable(bad->sendFileComment));
        QVERIFY2(wall.elapsed() < 2000,
                 qPrintable(QStringLiteral("test took %1 ms; expected injected clock (< 2 s)")
                                .arg(wall.elapsed())));

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void uploadRetryRunClearsSelfCaptureSoPayloadFrees()
    {
        struct Probe {
            int *alive = nullptr;
            explicit Probe(int *counter) : alive(counter) { ++(*alive); }
            ~Probe() { --(*alive); }
        };
        int alive = 0;
        QSharedPointer<std::function<void()>> external;
        {
            const auto payload = QSharedPointer<Probe>::create(&alive);
            QCOMPARE(alive, 1);
            // Same cycle as postUploadRequest: std::function captures the SharedPointer that
            // holds it. Dropping the local handle alone must not free the payload.
            external = UploadDestination::makeUploadRetryRun(
                [payload](const QSharedPointer<std::function<void()>> &run) {
                    Q_UNUSED(payload);
                    Q_UNUSED(run);
                });
            (*external)();
        }
        QCOMPARE(alive, 1); // leaked via self-capture until clear
        UploadDestination::clearUploadRetryRun(external);
        external.clear();
        QCOMPARE(alive, 0);
    }

    void sanitizeClassNameForFileReplacesPathSeparators()
    {
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("МОН/ПВП-50")),
                 QStringLiteral("МОН-ПВП-50"));
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("Хаттабка/ВОГ-17М")),
                 QStringLiteral("Хаттабка-ВОГ-17М"));
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("helmet")),
                 QStringLiteral("helmet"));
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("a\\b:c*d")),
                 QStringLiteral("a-b-c-d"));
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("  /x/  ")),
                 QStringLiteral("x"));
        // Spaces and parentheses stay ("без каски", "Каска (Т2)")
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("без каски")),
                 QStringLiteral("без каски"));
        QCOMPARE(UploadDestination::sanitizeClassNameForFile(QStringLiteral("Каска (Т2)")),
                 QStringLiteral("Каска (Т2)"));
    }

    void sanitizeUploadFileNameKeepsExtensionAndRemovesSlash()
    {
        // Phone log 2026-11-27: class "МОН/ПВП-50" and content:// with no suffix → trailing "."
        QCOMPARE(UploadDestination::sanitizeUploadFileName(
                     QStringLiteral("20261127_004317_320_МОН/ПВП-50_f90453.")),
                 QStringLiteral("20261127_004317_320_МОН-ПВП-50_f90453.jpg"));
        QCOMPARE(UploadDestination::sanitizeUploadFileName(QStringLiteral("photo.jpg")),
                 QStringLiteral("photo.jpg"));
        QCOMPARE(UploadDestination::sanitizeUploadFileName(QStringLiteral("a/b.png")),
                 QStringLiteral("a-b.png"));
        QCOMPARE(UploadDestination::sanitizeUploadFileName(QStringLiteral("noext")),
                 QStringLiteral("noext.jpg"));
        QCOMPARE(UploadDestination::sanitizeUploadFileName(
                     QStringLiteral("20261127_x_без каски_abc.")),
                 QStringLiteral("20261127_x_без каски_abc.jpg"));
    }

    void onlyGcpRestrictsUploadToBundledPack()
    {
        QVERIFY(UploadDestination::restrictsUploadToBundledPack(QString()));
        QVERIFY(UploadDestination::restrictsUploadToBundledPack(
            QString::fromLatin1(UploadDestination::gcpId)));
        QVERIFY(!UploadDestination::restrictsUploadToBundledPack(
            QString::fromLatin1(UploadDestination::httpId)));
        QVERIFY(!UploadDestination::restrictsUploadToBundledPack(
            QString::fromLatin1(UploadDestination::roboflowDatasetId)));
        QVERIFY(!UploadDestination::restrictsUploadToBundledPack(
            QString::fromLatin1(UploadDestination::noneId)));
    }

    // Reopening a photo must not rewrite Files.UpdateDate; list order follows FileID.
    void reopenDoesNotRewriteUpdateDateAndOrdersByFileId()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("files-order.db"));
        SqlDataManager sql(dbPath);
        QVERIFY(sql.initialize());

        const QDateTime t1 = QDateTime(QDate(2026, 3, 4), QTime(10, 0, 0));
        const QDateTime t2 = QDateTime(QDate(2026, 3, 4), QTime(10, 1, 0));
        const QDateTime t3 = QDateTime(QDate(2026, 3, 4), QTime(10, 2, 0));

        FileRecord a;
        a.fileName = QStringLiteral("/tmp/old.jpg");
        a.fileHash = QStringLiteral("hash-old");
        a.updateDate = t1;
        const int idA = sql.addFile(a);
        QVERIFY(idA > 0);

        FileRecord b;
        b.fileName = QStringLiteral("/tmp/mid.jpg");
        b.fileHash = QStringLiteral("hash-mid");
        b.updateDate = t2;
        const int idB = sql.addFile(b);
        QVERIFY(idB > idA);

        FileRecord c;
        c.fileName = QStringLiteral("/tmp/new.jpg");
        c.fileHash = QStringLiteral("hash-new");
        c.updateDate = t3;
        const int idC = sql.addFile(c);
        QVERIFY(idC > idB);

        DataController data(&sql);

        const QDateTime before = sql.fileUpdateDateForHash(QStringLiteral("hash-old"));
        QCOMPARE(before, t1);
        QVERIFY(data.addOpenedImage(QStringLiteral("file:///tmp/old.jpg"), 640, 480,
                                    QStringLiteral("hash-old")).has_value());
        QCOMPARE(sql.fileUpdateDateForHash(QStringLiteral("hash-old")), t1);

        QVERIFY(data.addOpenedImage(QStringLiteral("file:///tmp/mid.jpg"), 640, 480,
                                    QStringLiteral("hash-mid")).has_value());
        QVERIFY(data.addOpenedImage(QStringLiteral("file:///tmp/new.jpg"), 640, 480,
                                    QStringLiteral("hash-new")).has_value());
        QCOMPARE(sql.fileUpdateDateForHash(QStringLiteral("hash-mid")), t2);
        QCOMPARE(sql.fileUpdateDateForHash(QStringLiteral("hash-new")), t3);

        // Shuffled session paths → capture order by FileID, newest last.
        const QStringList shuffled = {
            QStringLiteral("/tmp/new.jpg"),
            QStringLiteral("/tmp/old.jpg"),
            QStringLiteral("/tmp/mid.jpg"),
        };
        QCOMPARE(sql.orderPathsByFileId(shuffled),
                 (QStringList{QStringLiteral("/tmp/old.jpg"), QStringLiteral("/tmp/mid.jpg"),
                              QStringLiteral("/tmp/new.jpg")}));
        QCOMPARE(data.orderImagePathsByCapture(shuffled).last(),
                 QStringLiteral("/tmp/new.jpg"));
    }

    // Session restore: never run the detector; keep a 0-box Annotations row as empty.
    void restoreSessionNeverRunsDetector()
    {
        extern int stubRecognizeInBackgroundCalls();
        extern void stubResetRecognizeInBackgroundCalls();

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("restore.db"));
        SqlDataManager sql(dbPath);
        QVERIFY(sql.initialize());

        auto writeJpeg = [](const QString &path) {
            QImage img(32, 32, QImage::Format_RGB32);
            img.fill(Qt::green);
            QVERIFY(img.save(path, "JPG"));
        };

        const QString pathEmpty = dir.filePath(QStringLiteral("empty-boxes.jpg"));
        const QString pathTwo = dir.filePath(QStringLiteral("two-boxes.jpg"));
        const QString pathMissing = dir.filePath(QStringLiteral("no-row.jpg"));
        writeJpeg(pathEmpty);
        writeJpeg(pathTwo);
        writeJpeg(pathMissing);

        auto hashFor = [](const QString &path) {
            return QString::fromUtf8(
                QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex());
        };
        const QString hashEmpty = hashFor(pathEmpty);
        const QString hashTwo = hashFor(pathTwo);
        const QString hashMissing = hashFor(pathMissing);

        FileRecord fEmpty;
        fEmpty.fileName = pathEmpty;
        fEmpty.fileHash = hashEmpty;
        fEmpty.updateDate = QDateTime::currentDateTime();
        const int idEmpty = sql.addFile(fEmpty);
        QVERIFY(idEmpty > 0);

        FileRecord fTwo;
        fTwo.fileName = pathTwo;
        fTwo.fileHash = hashTwo;
        fTwo.updateDate = QDateTime::currentDateTime();
        const int idTwo = sql.addFile(fTwo);
        QVERIFY(idTwo > 0);

        FileRecord fMissing;
        fMissing.fileName = pathMissing;
        fMissing.fileHash = hashMissing;
        fMissing.updateDate = QDateTime::currentDateTime();
        const int idMissing = sql.addFile(fMissing);
        QVERIFY(idMissing > 0);

        const QByteArray xmlEmpty =
            QByteArrayLiteral("<?xml version=\"1.0\"?><annotation>"
                              "<size><width>32</width><height>32</height></size>"
                              "</annotation>");
        const QByteArray xmlTwo =
            QByteArrayLiteral("<?xml version=\"1.0\"?><annotation>"
                              "<size><width>32</width><height>32</height></size>"
                              "<object><name>1</name><bndbox>"
                              "<xmin>1</xmin><ymin>1</ymin><xmax>10</xmax><ymax>10</ymax>"
                              "</bndbox></object>"
                              "<object><name>2</name><bndbox>"
                              "<xmin>12</xmin><ymin>12</ymin><xmax>20</xmax><ymax>20</ymax>"
                              "</bndbox></object>"
                              "</annotation>");

        AnnotationRecord aEmpty;
        aEmpty.fileID = idEmpty;
        aEmpty.annotationName = QStringLiteral("empty.xml");
        aEmpty.annotationXML = QString::fromUtf8(xmlEmpty);
        aEmpty.updateDate = QDateTime::currentDateTime();
        QVERIFY(sql.addAnnotation(aEmpty));

        AnnotationRecord aTwo;
        aTwo.fileID = idTwo;
        aTwo.annotationName = QStringLiteral("two.xml");
        aTwo.annotationXML = QString::fromUtf8(xmlTwo);
        aTwo.updateDate = QDateTime::currentDateTime();
        QVERIFY(sql.addAnnotation(aTwo));

        const QByteArray beforeEmpty = sql.getPredictionsByFileId(idEmpty);
        const QByteArray beforeTwo = sql.getPredictionsByFileId(idTwo);
        const QByteArray beforeMissing = sql.getPredictionsByFileId(idMissing);
        QVERIFY(beforeMissing.isEmpty());

        DataController data(&sql);
        stubResetRecognizeInBackgroundCalls();
        QVERIFY(data.processImageByPath(QUrl::fromLocalFile(pathEmpty).toString(), false));
        QVERIFY(data.processImageByPath(QUrl::fromLocalFile(pathTwo).toString(), false));
        QVERIFY(data.processImageByPath(QUrl::fromLocalFile(pathMissing).toString(), false));

        QCOMPARE(stubRecognizeInBackgroundCalls(), 0);
        QCOMPARE(data.getImagesPredictionsByFileNameHash(hashEmpty).size(), 0);
        QCOMPARE(data.getImagesPredictionsByFileNameHash(hashTwo).size(), 2);
        QCOMPARE(data.getImagesPredictionsByFileNameHash(hashMissing).size(), 0);

        QCOMPARE(sql.getPredictionsByFileId(idEmpty), beforeEmpty);
        QCOMPARE(sql.getPredictionsByFileId(idTwo), beforeTwo);
        QCOMPARE(sql.getPredictionsByFileId(idMissing), beforeMissing);

        // Contrast: opening a photo with no Annotations row and recognizeIfMissing runs detect.
        stubResetRecognizeInBackgroundCalls();
        DataController dataDetect(&sql);
        QVERIFY(dataDetect.processImageByPath(QUrl::fromLocalFile(pathMissing).toString(), true));
        QCOMPARE(stubRecognizeInBackgroundCalls(), 1);
    }

    // Capture → detect → shown must always write an Annotations row, including when the user
    // leaves or switches photos before boxes appear, and when detection finds nothing.
    void captureDetectAlwaysWritesAnnotationsRow()
    {
        extern int stubRecognizeInBackgroundCalls();
        extern void stubResetRecognizeInBackgroundCalls();
        extern bool stubFinishPendingRecognition(DataController &, const QList<QVariantMap> &);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("capture-annot.db"));
        SqlDataManager sql(dbPath);
        QVERIFY(sql.initialize());

        auto writeJpeg = [](const QString &path) {
            QImage img(64, 48, QImage::Format_RGB32);
            img.fill(Qt::blue);
            QVERIFY(img.save(path, "JPG"));
        };

        auto fileIdFor = [&sql](const QString &hash) {
            const auto found = sql.isFilesContainsFile(hash);
            return found.first ? found.second : -1;
        };

        // Path A: detect finishes while the photo is still open → row with two boxes.
        {
            stubResetRecognizeInBackgroundCalls();
            const QString path = dir.filePath(QStringLiteral("capture-open.jpg"));
            writeJpeg(path);
            DataController data(&sql);
            const QString url = QUrl::fromLocalFile(path).toString();
            QVERIFY(data.processImageByPath(url, true));
            QCOMPARE(stubRecognizeInBackgroundCalls(), 1);

            QList<QVariantMap> boxes;
            QVariantMap a;
            a.insert(QStringLiteral("x"), 10.0);
            a.insert(QStringLiteral("y"), 12.0);
            a.insert(QStringLiteral("width"), 20.0);
            a.insert(QStringLiteral("height"), 18.0);
            a.insert(QStringLiteral("confidence"), 0.9);
            a.insert(QStringLiteral("class"), QStringLiteral("1"));
            boxes.append(a);
            QVariantMap b = a;
            b.insert(QStringLiteral("x"), 30.0);
            b.insert(QStringLiteral("class"), QStringLiteral("2"));
            boxes.append(b);
            QVERIFY(stubFinishPendingRecognition(data, boxes));

            const QString hash = data.getImageHashByPath(url);
            QVERIFY(!hash.isEmpty());
            const int fileId = fileIdFor(hash);
            QVERIFY(fileId > 0);
            const QByteArray xml = sql.getPredictionsByFileId(fileId);
            QVERIFY2(!xml.isEmpty(), "expected Annotations row after detect while open");
            QCOMPARE(data.getImagesPredictionsByFileNameHash(hash).size(), 2);
        }

        // Path B: user leaves / switches away before boxes appear → still persist.
        {
            stubResetRecognizeInBackgroundCalls();
            const QString path = dir.filePath(QStringLiteral("capture-left.jpg"));
            writeJpeg(path);
            DataController data(&sql);
            const QString url = QUrl::fromLocalFile(path).toString();
            QVERIFY(data.processImageByPath(url, true));
            QCOMPARE(stubRecognizeInBackgroundCalls(), 1);
            data.removeOpenedFileName(url);

            QList<QVariantMap> boxes;
            QVariantMap one;
            one.insert(QStringLiteral("x"), 8.0);
            one.insert(QStringLiteral("y"), 9.0);
            one.insert(QStringLiteral("width"), 14.0);
            one.insert(QStringLiteral("height"), 16.0);
            one.insert(QStringLiteral("confidence"), 0.8);
            one.insert(QStringLiteral("class"), QStringLiteral("3"));
            boxes.append(one);
            QVERIFY(stubFinishPendingRecognition(data, boxes));

            const QString hash = QString::fromUtf8(
                QCryptographicHash::hash(QQmlFile::urlToLocalFileOrQrc(url).toUtf8(),
                                         QCryptographicHash::Sha1).toHex());
            const int fileId = fileIdFor(hash);
            QVERIFY(fileId > 0);
            QVERIFY2(!sql.getPredictionsByFileId(fileId).isEmpty(),
                     "expected Annotations row when detect finishes after leaving the photo");
        }

        // Path C: empty detection still writes a row (so restore does not re-detect forever).
        {
            stubResetRecognizeInBackgroundCalls();
            const QString path = dir.filePath(QStringLiteral("capture-empty.jpg"));
            writeJpeg(path);
            DataController data(&sql);
            const QString url = QUrl::fromLocalFile(path).toString();
            QVERIFY(data.processImageByPath(url, true));
            QCOMPARE(stubRecognizeInBackgroundCalls(), 1);
            QVERIFY(stubFinishPendingRecognition(data, {}));

            const QString hash = data.getImageHashByPath(url);
            QVERIFY(!hash.isEmpty());
            const int fileId = fileIdFor(hash);
            QVERIFY(fileId > 0);
            QVERIFY2(!sql.getPredictionsByFileId(fileId).isEmpty(),
                     "expected empty Annotations row when detect finds nothing");
        }
    }

    // C7/C10: status-based selection; Files.UpdateDate (open) must not qualify alone
    void photoNeedsSendNeverSent()
    {
        UploadDestination::SendSelectionState state;
        QVERIFY(UploadDestination::photoNeedsSend(state));
    }

    void photoNeedsSendFailedAttempt()
    {
        UploadDestination::SendSelectionState state;
        state.sendFileStatus = UploadDestination::statusSucceeded;
        state.sendAnnotationStatus = UploadDestination::statusFailed;
        state.sendFileDate = QDateTime::currentDateTime();
        state.sendAnnotationDate = QDateTime::currentDateTime();
        QVERIFY(UploadDestination::photoNeedsSend(state));

        state.sendAnnotationStatus = UploadDestination::statusRescheduled;
        QVERIFY(UploadDestination::photoNeedsSend(state));

        state.sendFileStatus = UploadDestination::statusRescheduled;
        state.sendAnnotationStatus = UploadDestination::statusUnset;
        QVERIFY(UploadDestination::photoNeedsSend(state));
    }

    void photoNeedsSendBoxesChangedAfterGoodSend()
    {
        UploadDestination::SendSelectionState state;
        state.sendFileStatus = UploadDestination::statusSucceeded;
        state.sendAnnotationStatus = UploadDestination::statusSucceeded;
        state.sendFileDate = QDateTime(QDate(2026, 11, 27), QTime(0, 40));
        state.sendAnnotationDate = QDateTime(QDate(2026, 11, 27), QTime(0, 41));
        state.boxesUpdateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 50));
        QVERIFY(UploadDestination::photoNeedsSend(state));

        state.boxesUpdateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 41));
        QVERIFY(!UploadDestination::photoNeedsSend(state));
    }

    void photoNeedsSendOpeningDoesNotCountAsChanged()
    {
        UploadDestination::SendSelectionState state;
        state.sendFileStatus = UploadDestination::statusSucceeded;
        state.sendAnnotationStatus = UploadDestination::statusSucceeded;
        state.sendFileDate = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 17));
        state.sendAnnotationDate = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 17));
        state.boxesUpdateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 13));
        // Opening bumps Files.UpdateDate after the send (phone DB 00:51 case)
        state.filesUpdateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 51));
        QVERIFY2(!UploadDestination::photoNeedsSend(state),
                 "Opening a photo must not make it 'changed'");
    }

    void photoNeedsSendIncompletePhotoOnlySuccess()
    {
        UploadDestination::SendSelectionState state;
        state.sendFileStatus = UploadDestination::statusSucceeded;
        state.sendAnnotationStatus = UploadDestination::statusUnset;
        state.sendFileDate = QDateTime::currentDateTime();
        QVERIFY(UploadDestination::photoNeedsSend(state));
    }

    void fatalUploadFailureStopsOnAuthAndConsentAndNetwork()
    {
        using namespace UploadDestination;
        QVERIFY(isFatalUploadFailure(QNetworkReply::NoError, httpUnauthorized, {}, false));
        QVERIFY(isFatalUploadFailure(QNetworkReply::NoError, httpForbidden, {}, false));
        QVERIFY(isFatalUploadFailure(QNetworkReply::AuthenticationRequiredError, 0,
                                     QStringLiteral("Unauthorized"), false));
        QVERIFY(isFatalUploadFailure(QNetworkReply::NoError, 0, {}, true)); // no consent
        QVERIFY(isFatalUploadFailure(QNetworkReply::HostNotFoundError, 0,
                                     QStringLiteral("Host not found"), false));
        QVERIFY(isFatalUploadFailure(QNetworkReply::ConnectionRefusedError, 0,
                                     QStringLiteral("Connection refused"), false));
        // Per-photo: connection closed / protocol failure are NOT fatal for the run
        QVERIFY(!isFatalUploadFailure(QNetworkReply::RemoteHostClosedError, 0,
                                      QStringLiteral("Connection closed"), false));
        QVERIFY(!isFatalUploadFailure(QNetworkReply::ProtocolFailure, 0,
                                      QStringLiteral("Protocol failure"), false));
        QVERIFY(!isFatalUploadFailure(QNetworkReply::ContentNotFoundError, 404,
                                      QStringLiteral("Not Found"), false));
    }

    void fatalUploadMessageNamesRoboflowKey()
    {
        const QString msg = UploadDestination::fatalUploadMessage(
            QNetworkReply::AuthenticationRequiredError, 401, QStringLiteral("Unauthorized"), false,
            QStringLiteral("api.roboflow.com"));
        QVERIFY(msg.contains(QStringLiteral("Roboflow")));
        QVERIFY(msg.contains(QStringLiteral("API key")));
        QVERIFY(!msg.contains(QStringLiteral("rf_")));

        // Kind + destination name: consent banner prefixes the destination label.
        QCOMPARE(UploadDestination::fatalUploadMessage(
                     UploadDestination::FatalStopKind::MissingConsent,
                     QStringLiteral("api.roboflow.com"), QStringLiteral("Roboflow: wbirds")),
                 QStringLiteral("Roboflow: wbirds: Agree in Settings to send photos to api.roboflow.com"));
        QCOMPARE(UploadDestination::fatalUploadMessage(
                     UploadDestination::FatalStopKind::Auth, QStringLiteral("api.roboflow.com"),
                     QStringLiteral("Roboflow: wbirds")),
                 QStringLiteral("Roboflow: wbirds rejected the key — check it in Settings"));
    }

    void packSendRowsKeepNotSetUpPacksAndCheckboxDefaults()
    {
        using namespace UploadDestination;
        QList<PackSendPhoto> photos{
            {QStringLiteral("a.jpg"), QStringLiteral("aaa"), QStringLiteral("birds")},
            {QStringLiteral("b.jpg"), QStringLiteral("bbb"), QStringLiteral("birds")},
            {QStringLiteral("c.jpg"), QStringLiteral("ccc"), QStringLiteral("coco")},
            {QStringLiteral("d.jpg"), QStringLiteral("ddd"), QStringLiteral("robo")},
        };
        const auto rows = buildPackSendRows(
            photos,
            [](const QString &id) {
                return id == QLatin1String("coco") ? QStringLiteral("none")
                                                    : QStringLiteral("roboflow-dataset");
            },
            [](const QString &id) {
                if (id == QLatin1String("birds"))
                    return QStringLiteral("Roboflow: wbirds");
                if (id == QLatin1String("robo"))
                    return QStringLiteral("Roboflow: model-robo");
                return QStringLiteral("not set up");
            },
            [](const QString &id) { return id != QLatin1String("coco"); },
            [](const QString &id) {
                if (id == QLatin1String("birds"))
                    return QStringLiteral("Sample pack");
                if (id == QLatin1String("robo"))
                    return QStringLiteral("Model robo");
                return QStringLiteral("COCO");
            },
            QStringLiteral("robo")); // set-up packs are ticked by default
        QCOMPARE(rows.size(), 3);
        // Active pack is listed first so the sheet shows it without scrolling.
        QCOMPARE(rows[0].packId, QStringLiteral("robo"));
        QVERIFY(rows[0].setUp);
        QVERIFY(rows[0].checked); // set up → ticked
        QCOMPARE(rows[1].packId, QStringLiteral("birds"));
        QCOMPARE(rows[1].photoCount, 2);
        QVERIFY(rows[1].setUp);
        QVERIFY(rows[1].checked); // set up → ticked (not only the active pack)
        QCOMPARE(rows[1].destinationLabel, QStringLiteral("Roboflow: wbirds"));
        QCOMPARE(rows[2].packId, QStringLiteral("coco"));
        QCOMPARE(rows[2].photoCount, 1);
        QVERIFY(!rows[2].setUp);
        QVERIFY(!rows[2].checked);
        QCOMPARE(rows[2].destinationLabel, QStringLiteral("not set up"));
    }

    void applyPhotoSizeWritesResizeSide()
    {
        int w = 640;
        int h = 480;
        UploadDestination::applyPhotoSizeToSettings(&w, &h, QStringLiteral("original"));
        QCOMPARE(w, 640);
        QCOMPARE(h, 480);
        UploadDestination::applyPhotoSizeToSettings(&w, &h, QStringLiteral("1024"));
        QCOMPARE(w, 1024);
        QCOMPARE(h, 1024);
        UploadDestination::applyPhotoSizeToSettings(&w, &h, QStringLiteral("2048"));
        QCOMPARE(w, 2048);
        QCOMPARE(h, 2048);
    }

    // VOC <size> after resize must match QImage::scaled(..., KeepAspectRatio) / resizeImage.
    void annotationSizeAfterResizeMatchesKeepAspectRatio()
    {
        using UploadDestination::annotationSizeAfterResize;
        // Portrait 3000x4000 into 2048 box → 1536x2048 (not 2048x2730 from width-first).
        QCOMPARE(annotationSizeAfterResize(QSize(3000, 4000), QSize(2048, 2048)),
                 QSize(1536, 2048));
        QCOMPARE(annotationSizeAfterResize(QSize(3000, 4000), QSize(2048, 2048)),
                 QSize(3000, 4000).scaled(QSize(2048, 2048), Qt::KeepAspectRatio));
        // Landscape 4000x3000 into 1024 → 1024x768.
        QCOMPARE(annotationSizeAfterResize(QSize(4000, 3000), QSize(1024, 1024)),
                 QSize(1024, 768));
        QCOMPARE(annotationSizeAfterResize(QSize(2000, 2000), QSize(1024, 1024)),
                 QSize(1024, 1024));
    }

    void filterPhotosForSendSkipsUncheckedAndNotSetUp()
    {
        using namespace UploadDestination;
        QList<PackSendPhoto> photos{
            {QStringLiteral("a.jpg"), QStringLiteral("aaa"), QStringLiteral("birds")},
            {QStringLiteral("b.jpg"), QStringLiteral("bbb"), QStringLiteral("coco")},
            {QStringLiteral("c.jpg"), QStringLiteral("ccc"), QStringLiteral("other")},
        };
        // birds checked+setUp, coco checked but not set up, other unchecked
        const QSet<QString> checked{QStringLiteral("birds"), QStringLiteral("coco")};
        const auto kept = filterPhotosForSend(
            photos, checked, [](const QString &id) { return id == QLatin1String("birds"); });
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept[0].fileHash, QStringLiteral("aaa"));
    }

    void photoSizeHelpers()
    {
        QVERIFY(UploadDestination::isKnownPhotoSize(QStringLiteral("original")));
        QVERIFY(UploadDestination::isKnownPhotoSize(QStringLiteral("2048")));
        QVERIFY(UploadDestination::isKnownPhotoSize(QStringLiteral("1024")));
        QVERIFY(!UploadDestination::isKnownPhotoSize(QStringLiteral("512")));
        QCOMPARE(UploadDestination::photoSizeSide(QStringLiteral("original")), 0);
        QCOMPARE(UploadDestination::photoSizeSide(QStringLiteral("2048")), 2048);
        QCOMPARE(UploadDestination::photoSizeSide(QStringLiteral("1024")), 1024);
    }

    void imageQualitySeedsFromLegacyAndPersists()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadQualitySeed"));
        QSettings().clear();

        const QString iniPath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                                + QStringLiteral("/config.ini");
        QSettings ini(iniPath, QSettings::IniFormat);
        ini.beginGroup(QString::fromUtf8(Brand::settingsGroup()));
        const QVariant previousLegacy = ini.value(QStringLiteral("imageQuality"));
        ini.setValue(QStringLiteral("imageQuality"), 72);
        ini.endGroup();
        ini.sync();

        {
            UploadManager mgr;
            mgr.migrateInstalledPacks({QStringLiteral("pack-a")});
            mgr.setEditingPackId(QStringLiteral("pack-a"));
            QCOMPARE(mgr.imageQuality(), 72); // migration seeds from config.ini Image settings
            mgr.setImageQuality(55);
            QCOMPARE(mgr.imageQuality(), 55);
            QCOMPARE(mgr.imageQualityForPack(QStringLiteral("pack-a")), 55);
        }
        {
            UploadManager mgr;
            mgr.setEditingPackId(QStringLiteral("pack-a"));
            QCOMPARE(mgr.imageQuality(), 55); // per-pack upload/imageQuality wins over legacy
            mgr.setImageQuality(200);
            QCOMPARE(mgr.imageQuality(), PhotoDefaults::maxJpegQuality);
            mgr.setImageQuality(-3);
            QCOMPARE(mgr.imageQuality(), PhotoDefaults::minJpegQuality);
        }

        QSettings().clear();
        ini.beginGroup(QString::fromUtf8(Brand::settingsGroup()));
        if (previousLegacy.isValid())
            ini.setValue(QStringLiteral("imageQuality"), previousLegacy);
        else
            ini.remove(QStringLiteral("imageQuality"));
        ini.endGroup();
        ini.sync();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Legacy global http settings migrate into packs; HTTP and Roboflow keys stay in separate slots.
    void httpDestinationSavedStartsAndKeepsKeysApart()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadHttpStartup"));
        QSettings().clear();
        QSettings().setValue(QStringLiteral("upload/destination"), QStringLiteral("http"));
        QSettings().setValue(QStringLiteral("upload/http/fileUrl"),
                             QStringLiteral("http://localhost:8099/photo"));
        QSettings().setValue(QStringLiteral("upload/apiKey/localhost"), QStringLiteral("k-http"));
        QSettings().setValue(QStringLiteral("upload/apiKey/api.roboflow.com"), QStringLiteral("k-rf"));

        {
            UploadManager mgr;
            mgr.migrateInstalledPacks({QStringLiteral("pack-http")});
            mgr.setEditingPackId(QStringLiteral("pack-http"));
            QCOMPARE(mgr.destinationId(), QStringLiteral("http"));
            QCOMPARE(mgr.httpApiKey(), QStringLiteral("k-http"));
            mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
            QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-rf")); // migrated even when http was selected
            mgr.setRoboflowApiKey(QStringLiteral("k-rf-pack"));
            QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-rf-pack"));
            mgr.setDestinationId(QStringLiteral("http"));
            QCOMPARE(mgr.httpApiKey(), QStringLiteral("k-http")); // never the Roboflow key
            mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
            QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-rf-pack")); // unchanged after HTTP edit
        }

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Switching a pack from Roboflow to HTTP must not put the Roboflow key in the HTTP Authorization header.
    void httpFileRequestNeverCarriesRoboflowKey()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadHttpNoRfKey"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("pack-keys")});
        mgr.setEditingPackId(QStringLiteral("pack-keys"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("k-rf-secret"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpApiKey(QStringLiteral("k-http-only"));

        UploadDestination::FileSend send;
        send.imageBody = QByteArrayLiteral("hi").toBase64();
        send.fileName = QStringLiteral("a.jpg");
        QString error;
        const auto dest =
            mgr.sharedDestinationFromSettings(mgr.packSettingsSnapshot(QStringLiteral("pack-keys")));
        QVERIFY(dest);
        const auto req = dest->fileRequest(send, &error);
        QVERIFY2(req.has_value(), qPrintable(error));
        QCOMPARE(req->headers.size(), 1);
        QCOMPARE(req->headers.at(0).second, QByteArrayLiteral("Bearer k-http-only"));
        for (const auto &header : req->headers) {
            QVERIFY(!QString::fromUtf8(header.second).contains(QStringLiteral("k-rf-secret")));
            QVERIFY(!QString::fromUtf8(header.first).contains(QStringLiteral("k-rf-secret")));
        }

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // With destination=http, both keys and Roboflow dataset/split still migrate; legacy secrets are removed.
    void migrateBothKeysWhenHttpSelectedClearsLegacySecrets()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadMigrateBothKeys"));
        QSettings().clear();
        QSettings().setValue(QStringLiteral("upload/destination"), QStringLiteral("http"));
        QSettings().setValue(QStringLiteral("upload/http/fileUrl"),
                             QStringLiteral("http://localhost:8099/photo"));
        QSettings().setValue(QStringLiteral("upload/roboflow/dataset"), QStringLiteral("wbirds"));
        QSettings().setValue(QStringLiteral("upload/roboflow/split"), QStringLiteral("valid"));
        QSettings().setValue(QStringLiteral("upload/apiKey/localhost"), QStringLiteral("k-http"));
        QSettings().setValue(QStringLiteral("upload/apiKey/api.roboflow.com"), QStringLiteral("k-rf"));

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("pack-both")});
        mgr.setEditingPackId(QStringLiteral("pack-both"));
        QCOMPARE(mgr.destinationId(), QStringLiteral("http"));
        QCOMPARE(mgr.httpApiKey(), QStringLiteral("k-http"));
        QCOMPARE(mgr.roboflowDataset(), QStringLiteral("wbirds"));
        QCOMPARE(mgr.roboflowSplit(), QStringLiteral("valid"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-rf"));
        QCOMPARE(mgr.roboflowDataset(), QStringLiteral("wbirds"));
        QCOMPARE(mgr.roboflowSplit(), QStringLiteral("valid"));

        QVERIFY(!QSettings().contains(QStringLiteral("upload/apiKey/localhost")));
        QVERIFY(!QSettings().contains(QStringLiteral("upload/apiKey/api.roboflow.com")));
        // Non-secret legacy keys remain.
        QCOMPARE(QSettings().value(QStringLiteral("upload/destination")).toString(),
                 QStringLiteral("http"));
        QCOMPARE(QSettings().value(QStringLiteral("upload/http/fileUrl")).toString(),
                 QStringLiteral("http://localhost:8099/photo"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void migrateGlobalSettingsToPacksIdempotent()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadMigrate"));
        QSettings().clear();
        QSettings().setValue(QStringLiteral("upload/destination"), QStringLiteral("roboflow-dataset"));
        QSettings().setValue(QStringLiteral("upload/roboflow/dataset"), QStringLiteral("wbirds"));
        QSettings().setValue(QStringLiteral("upload/roboflow/split"), QStringLiteral("valid"));
        QSettings().setValue(QStringLiteral("upload/apiKey/api.roboflow.com"), QStringLiteral("k-global"));
        QSettings().setValue(QStringLiteral("upload/photoSize"), QStringLiteral("1024"));
        QSettings().setValue(QStringLiteral("upload/imageQuality"), 80);

        UploadManager mgr;
        // Pack that already has settings before migrate is left alone.
        mgr.setEditingPackId(QStringLiteral("kept"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:9000/p"));
        mgr.setHttpApiKey(QStringLiteral("k-kept"));

        mgr.migrateInstalledPacks(
            {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("kept")});
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("a")),
                 QStringLiteral("roboflow-dataset"));
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("b")),
                 QStringLiteral("roboflow-dataset"));
        mgr.setEditingPackId(QStringLiteral("a"));
        QCOMPARE(mgr.roboflowDataset(), QStringLiteral("wbirds"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-global"));
        QCOMPARE(mgr.photoSize(), QStringLiteral("1024"));
        QCOMPARE(mgr.imageQuality(), 80);
        mgr.setEditingPackId(QStringLiteral("kept"));
        QCOMPARE(mgr.destinationId(), QStringLiteral("http"));
        QCOMPARE(mgr.httpApiKey(), QStringLiteral("k-kept"));
        QVERIFY(!QSettings().contains(QStringLiteral("upload/apiKey/api.roboflow.com")));

        // A second migrate is a no-op (flag set); later packs stay at nowhere.
        mgr.setEditingPackId(QStringLiteral("a"));
        mgr.setRoboflowApiKey(QStringLiteral("k-a-only"));
        mgr.migrateInstalledPacks({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
        mgr.setEditingPackId(QStringLiteral("a"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-a-only"));
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("c")), QStringLiteral("none"));
        QVERIFY(!mgr.packUploadSetUp(QStringLiteral("c")));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // With no packs loaded the legacy keys stay until a call that has packs.
    void migrateWithoutPacksKeepsLegacyKeys()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadMigrateEmpty"));
        QSettings().clear();
        QSettings().setValue(QStringLiteral("upload/destination"), QStringLiteral("roboflow-dataset"));
        QSettings().setValue(QStringLiteral("upload/roboflow/dataset"), QStringLiteral("wbirds"));
        QSettings().setValue(QStringLiteral("upload/apiKey/api.roboflow.com"), QStringLiteral("k-global"));

        UploadManager mgr;
        mgr.migrateInstalledPacks({});
        QCOMPARE(QSettings().value(QStringLiteral("upload/apiKey/api.roboflow.com")).toString(),
                 QStringLiteral("k-global"));
        mgr.migrateInstalledPacks({QStringLiteral("a")});
        mgr.setEditingPackId(QStringLiteral("a"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("k-global"));
        QVERIFY(!QSettings().contains(QStringLiteral("upload/apiKey/api.roboflow.com")));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void twoPacksDifferentRoboflowKeysOnSameHost()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadTwoKeys"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("birds"), QStringLiteral("robo")});
        mgr.setEditingPackId(QStringLiteral("birds"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-birds"));
        mgr.setEditingPackId(QStringLiteral("robo"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("model-robo"));
        mgr.setRoboflowApiKey(QStringLiteral("key-robo"));

        QCOMPARE(mgr.sharedDestinationFromSettings(mgr.packSettingsSnapshot(QStringLiteral("birds")))
                     ->host(),
                 QStringLiteral("api.roboflow.com"));
        QCOMPARE(mgr.sharedDestinationFromSettings(mgr.packSettingsSnapshot(QStringLiteral("robo")))
                     ->host(),
                 QStringLiteral("api.roboflow.com"));
        mgr.setEditingPackId(QStringLiteral("birds"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("key-birds"));
        mgr.setEditingPackId(QStringLiteral("robo"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("key-robo"));
        QCOMPARE(mgr.packDestinationLabel(QStringLiteral("birds")), QStringLiteral("Roboflow: wbirds"));
        QCOMPARE(mgr.packDestinationLabel(QStringLiteral("robo")),
                 QStringLiteral("Roboflow: model-robo"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void photoRoutedByPackIdAndUnsetReported()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadRoute"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("birds"), QStringLiteral("coco")});
        mgr.setEditingPackId(QStringLiteral("birds"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);

        QVERIFY(mgr.packUploadSetUp(QStringLiteral("birds")));
        QVERIFY(!mgr.packUploadSetUp(QStringLiteral("coco")));
        QCOMPARE(mgr.packDestinationLabel(QStringLiteral("coco")), QStringLiteral("not set up"));
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("birds")), QStringLiteral("http"));
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("coco")), QStringLiteral("none"));

        const QVariantList photos{
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("a.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("aaa")},
                        {QStringLiteral("packId"), QStringLiteral("birds")}},
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("b.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("bbb")},
                        {QStringLiteral("packId"), QStringLiteral("coco")}},
        };
        const QVariantMap names{{QStringLiteral("birds"), QStringLiteral("Birds")},
                                {QStringLiteral("coco"), QStringLiteral("COCO")}};
        const QVariantList rows = mgr.packSendRowsFromPhotos(photos, names, QStringLiteral("birds"));
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].toMap().value(QStringLiteral("destinationLabel")).toString(),
                 QStringLiteral("Own server: localhost"));
        QVERIFY(rows[0].toMap().value(QStringLiteral("setUp")).toBool());
        QCOMPARE(rows[1].toMap().value(QStringLiteral("destinationLabel")).toString(),
                 QStringLiteral("not set up"));
        QVERIFY(!rows[1].toMap().value(QStringLiteral("setUp")).toBool());

        const QVariantList kept =
            mgr.filterPhotosForCheckedPacks(photos, {QStringLiteral("birds"), QStringLiteral("coco")});
        QCOMPARE(kept.size(), 1); // coco not set up → skipped, never silently dropped from the sheet
        QCOMPARE(kept[0].toMap().value(QStringLiteral("packId")).toString(), QStringLiteral("birds"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void fatalOnOnePackDoesNotStopOther()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        QString msg;
        QObject::connect(&controller, &AiModelController::sendRunFatalStopped, &controller,
                         [&](const QString &m) { msg = m; });
        controller.drivePerPackFatalStopForTest(QStringLiteral("pack-a"),
                                                {QStringLiteral("pack-a"), QStringLiteral("pack-b")});
        QVERIFY(msg.contains(QStringLiteral("pack-a")));
        QVERIFY(msg.contains(QStringLiteral("continue:pack-b")));
        QVERIFY(!msg.contains(QStringLiteral("continue:pack-a")));
    }

    // Two photos resized in the same second must get distinct files with their own pixels
    // (timestamp-only names reused the first photo's copy for every later photo).
    void resizedCopiesUniquePerPhotoSameSecond()
    {
        const QDateTime when(QDate(2026, 11, 27), QTime(16, 30, 5));
        const QString nameA = DataController::imageCopyFileName(QStringLiteral("aaaaaaaaaaaa1111"), when);
        const QString nameB = DataController::imageCopyFileName(QStringLiteral("bbbbbbbbbbbb2222"), when);
        QCOMPARE(nameA, QStringLiteral("20261127_163005_aaaaaaaaaaaa.jpg"));
        QCOMPARE(nameB, QStringLiteral("20261127_163005_bbbbbbbbbbbb.jpg"));
        QVERIFY(nameA != nameB);
    }

    // Skipped/failed annotation paths must write SendAnnotationStatus so selectUnsentSendBreakdown
    // does not keep the photo in "boxes not sent" forever.
    void aPhotoHasItsOwnBoxesInEachProject()
    {
        QTemporaryDir dir;
        const QString database = dir.filePath(QStringLiteral("projects.db"));
        const QString hash = QStringLiteral("sharedphoto");
        const auto box = [](int x) {
            QDomDocument doc;
            doc.setContent(QStringLiteral("<annotation><object><name>0</name><bndbox><xmin>%1</xmin>"
                                          "</bndbox></object></annotation>").arg(x));
            return doc;
        };
        const auto left = [](DataController &data, const QString &photo) {
            return data.getXmlDocByHash(photo).elementsByTagName(QStringLiteral("xmin")).at(0)
                .toElement().text().toInt();
        };
        int first = 0;
        int second = 0;
        {
            SqlDataManager sql(database);
            QVERIFY(sql.initialize());
            DataController data(&sql);
            QString error;
            ProjectStore::Packs packs;
            packs.title = [](const QString &id) { return id; };
            packs.classNames = [](const QString &) { return QMap<int, QString>(); };
            QVERIFY2(ProjectStore::migrate(sql.database(), packs, dir.path(), &error),
                     qPrintable(error));
            first = ProjectStore::createProject(sql.database(), QStringLiteral("one"), std::nullopt, &error)
                        .value_or(0);
            second = ProjectStore::createProject(sql.database(), QStringLiteral("two"), std::nullopt, &error)
                         .value_or(0);
            QVERIFY(first > 0 && second > 0);
            FileRecord file;
            file.fileName = QStringLiteral("shared.jpg");
            file.fileHash = hash;
            QVERIFY(sql.addFile(file) > 0);

            SendHistoryRecord sent;
            sent.fileID = 1;
            sent.fileHash = hash;
            sent.sendFileName = QStringLiteral("shared.jpg");
            QVERIFY(sql.insertSendHistoryIfAbsent(sent));
            sql.setProject(first);
            QVERIFY(data.saveAnnotationToDatabase(box(10), QStringLiteral("shared.xml"), hash));
            sent.sendFileStatus = 1;
            sent.sendFileDate = QDateTime::currentDateTime();
            QVERIFY(sql.updateFileSendByHash(hash, sent));
            sql.setProject(second);
            QVERIFY(data.getXmlDocByHash(hash).documentElement().isNull());
            QVERIFY(data.saveAnnotationToDatabase(box(50), QStringLiteral("shared.xml"), hash));
            sql.setProject(first);
            QCOMPARE(left(data, hash), 10);
            QVERIFY(data.saveAnnotationToDatabase(box(30), QStringLiteral("shared.xml"), hash));
        }
        SqlDataManager sql(database);
        QVERIFY(sql.initialize());
        DataController data(&sql);
        sql.setProject(second);
        QCOMPARE(left(data, hash), 50);
        // Sent for the first project only
        const auto inSecond = sql.selectSendHistoryRecordByFileHash(hash);
        QVERIFY(inSecond && !inSecond->sendFileDate.isValid());
        sql.setProject(first);
        const auto inFirst = sql.selectSendHistoryRecordByFileHash(hash);
        QVERIFY(inFirst && inFirst->sendFileDate.isValid());
        sql.setProject(second);

        // Outside any chosen project, a pack without one yet gets it with its first boxes
        sql.setProject(std::nullopt);
        FileRecord other;
        other.fileName = QStringLiteral("other.jpg");
        other.fileHash = QStringLiteral("otherphoto");
        QVERIFY(sql.addFile(other) > 0);
        QVERIFY(data.saveAnnotationToDatabase(box(70), QStringLiteral("other.xml"), other.fileHash));
        QSqlQuery without(sql.database());
        QVERIFY(without.exec(QStringLiteral("SELECT COUNT(*) FROM Annotations WHERE ProjectID IS NULL")));
        QVERIFY(without.next());
        QCOMPARE(without.value(0).toInt(), 0);
        // Outside them, what is done with the photo's boxes leaves theirs alone
        sql.setProject(std::nullopt);
        QCOMPARE(left(data, hash), 0);
        QVERIFY(data.saveAnnotationToDatabase(box(90), QStringLiteral("shared.xml"), hash));
        QCOMPARE(left(data, hash), 90);
        // The export outside them has this photo once, and the other one
        int others = -1;
        QCOMPARE(sql.fetchAnnotationXmlOfPack(QString(), QString(), &others).size(), 2);
        sql.setProject(first);
        QCOMPARE(left(data, hash), 30);
        sql.setProject(second);
        QCOMPARE(left(data, hash), 50);
        sql.setProject(std::nullopt);
        QVERIFY(data.deleteAnnotationsByHash(hash));
        sql.setProject(second);
        QCOMPARE(left(data, hash), 50);
        // With its boxes deleted and no project chosen, the photo keeps its history
        sql.setProject(std::nullopt);
        SendHistoryRecord again;
        again.fileID = 1;
        again.fileHash = hash;
        QSqlQuery count(sql.database());
        const QString rowsOfPhoto = QStringLiteral("SELECT COUNT(*) FROM ProjectSendHistory WHERE FileHash = 'sharedphoto'");
        QVERIFY(count.exec(rowsOfPhoto) && count.next());
        const int before = count.value(0).toInt();
        QVERIFY(sql.insertSendHistoryIfAbsent(again));
        QVERIFY(count.exec(rowsOfPhoto) && count.next());
        QCOMPARE(count.value(0).toInt(), before);
        sql.setProject(first);
        QVERIFY(data.saveAnnotationToDatabase(box(30), QStringLiteral("shared.xml"), hash));
        sql.setProject(second);
        QVERIFY(data.saveAnnotationToDatabase(box(50), QStringLiteral("shared.xml"), hash));

        // A project made by a person: its own classes, whichever pack is in use
        QString error;
        const auto own = ProjectStore::createProject(sql.database(), QStringLiteral("Mine"), std::nullopt, &error,
                                                     {QStringLiteral("bolt")});
        QVERIFY2(own, qPrintable(error));
        sql.setProject(*own);
        QCOMPARE(left(data, hash), 0);
        QVERIFY(data.saveAnnotationToDatabase(box(70), QStringLiteral("shared.xml"), hash));
        QCOMPARE(left(data, hash), 70);
        // It is exported whole, whatever pack is asked for
        QCOMPARE(sql.fetchAnnotationXmlOfPack(QStringLiteral("unrelated"), {}, &others).size(), 1);
        QCOMPARE(others, 0);
        sql.setProject(second);

        // Removing the boxes of one project, as Undo and Clear do, leaves the other's
        QVERIFY(data.deleteAnnotationsByHash(hash));
        QVERIFY(data.getXmlDocByHash(hash).documentElement().isNull());
        sql.setProject(first);
        QCOMPARE(left(data, hash), 30);

        QSqlQuery query(sql.database());
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM Annotations WHERE ProjectID IS NULL")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 0);
    }

    void annotationSkipAndFailureRecordStatus()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadAnnoStatus"));
        QSettings().clear();

        auto seedPhoto = [](SqlDataManager &sql, const QString &hash, const QString &name) {
            FileRecord file;
            file.fileName = name;
            file.fileHash = hash;
            file.updateDate = QDateTime(QDate(2026, 11, 27), QTime(12, 0));
            const int fileId = sql.addFile(file);
            QVERIFY(fileId > 0);
            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            send.sendFileName = name;
            send.sendFileDate = QDateTime(QDate(2026, 11, 27), QTime(12, 1));
            send.sendFileStatus = sendStatus::succeeded;
            send.sendFileComment = QStringLiteral("Image sent successfully");
            QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));
            AnnotationRecord anno;
            anno.fileID = fileId;
            anno.annotationName = name + QStringLiteral(".xml");
            anno.annotationXML = QStringLiteral("<annotation/>");
            anno.updateDate = QDateTime(QDate(2026, 11, 27), QTime(12, 0));
            QVERIFY(sql.addAnnotation(anno));
        };

        // HTTP with no annotation URL: skip by design → succeeded annotation status.
        {
            SqlDataManager sql(QStringLiteral(":memory:"));
            QVERIFY(sql.initialize());
            DataController data(&sql);
            TestAiModelController controller(data, &sql);
            UploadManager mgr;
            mgr.setEditingPackId(QStringLiteral("test-pack"));
            mgr.setDestinationId(QStringLiteral("http"));
            mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
            mgr.setAllowed(true);
            controller.setUploadManager(&mgr);

            seedPhoto(sql, QStringLiteral("httpskip"), QStringLiteral("http.jpg"));
            data.setImagesPredictionsByFileNameHash(
                QStringLiteral("httpskip"),
                {QVariantMap{{QStringLiteral("class"), 1},
                             {QStringLiteral("x"), 10},
                             {QStringLiteral("y"), 10},
                             {QStringLiteral("width"), 20},
                             {QStringLiteral("height"), 20}}});

            QCOMPARE(sql.selectUnsentSendBreakdown(QString(), 100, false).boxesNotSent, 1);
            controller.driveSendAnnotationToSaveGoogleForTest(QStringLiteral("httpskip"));
            const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("httpskip"));
            QVERIFY(after.has_value());
            QCOMPARE(after->sendAnnotationStatus, sendStatus::succeeded);
            QVERIFY(after->sendAnnotationComment.contains(QStringLiteral("No annotation address")));
            QCOMPARE(sql.selectUnsentSendBreakdown(QString(), 100, false).boxesNotSent, 0);
            QCOMPARE(sql.selectUnsentSendBreakdown(QString(), 100, false).total(), 0);
        }

        // Roboflow YOLO conversion failure → failed (retried as failed earlier, not boxes not sent).
        {
            SqlDataManager sql(QStringLiteral(":memory:"));
            QVERIFY(sql.initialize());
            DataController data(&sql);
            TestAiModelController controller(data, &sql);
            UploadManager mgr;
            mgr.setEditingPackId(QStringLiteral("test-pack"));
            mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
            mgr.setRoboflowDataset(QStringLiteral("wbirds"));
            mgr.setRoboflowApiKey(QStringLiteral("k-rf"));
            mgr.setAllowed(true);
            controller.setUploadManager(&mgr);

            seedPhoto(sql, QStringLiteral("badyolo1"), QStringLiteral("yolo.jpg"));
            data.setImagesPredictionsByFileNameHash(
                QStringLiteral("badyolo1"),
                {QVariantMap{{QStringLiteral("class"), 1},
                             {QStringLiteral("x"), 10},
                             {QStringLiteral("y"), 10},
                             {QStringLiteral("width"), 20},
                             {QStringLiteral("height"), 20}}});

            QCOMPARE(sql.selectUnsentSendBreakdown(QString(), 100, false).boxesNotSent, 1);
            controller.driveSendAnnotationToSaveGoogleForTest(QStringLiteral("badyolo1"));
            const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("badyolo1"));
            QVERIFY(after.has_value());
            QCOMPARE(after->sendAnnotationStatus, sendStatus::failed);
            const auto breakdown = sql.selectUnsentSendBreakdown(QString(), 100, false);
            QCOMPARE(breakdown.boxesNotSent, 0);
            QCOMPARE(breakdown.failedEarlier, 1);
        }

        // annotationRequest error (plain http annotation URL) → failed.
        {
            SqlDataManager sql(QStringLiteral(":memory:"));
            QVERIFY(sql.initialize());
            DataController data(&sql);
            TestAiModelController controller(data, &sql);
            UploadManager mgr;
            mgr.setEditingPackId(QStringLiteral("test-pack"));
            mgr.setDestinationId(QStringLiteral("http"));
            mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
            mgr.setHttpAnnotationUrl(QStringLiteral("http://example.org/anno"));
            mgr.setAllowed(true);
            controller.setUploadManager(&mgr);

            seedPhoto(sql, QStringLiteral("badanno"), QStringLiteral("bad.jpg"));
            data.setImagesPredictionsByFileNameHash(
                QStringLiteral("badanno"),
                {QVariantMap{{QStringLiteral("class"), 1},
                             {QStringLiteral("x"), 10},
                             {QStringLiteral("y"), 10},
                             {QStringLiteral("width"), 20},
                             {QStringLiteral("height"), 20}}});

            controller.driveSendAnnotationToSaveGoogleForTest(QStringLiteral("badanno"));
            const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("badanno"));
            QVERIFY(after.has_value());
            QCOMPARE(after->sendAnnotationStatus, sendStatus::failed);
            QVERIFY(after->sendAnnotationComment.contains(QStringLiteral("https")));
            const auto breakdown = sql.selectUnsentSendBreakdown(QString(), 100, false);
            QCOMPARE(breakdown.boxesNotSent, 0);
            QCOMPARE(breakdown.failedEarlier, 1);
        }

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Fatal-stop banner names the pack when CannotSendReason is NotSetUp (none, HTTP without
    // photo URL, or Roboflow without dataset) — not the literal label "not set up".
    void stopBannerNamesPackWhenDestinationNotSetUp()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadBannerPackName"));

        const QString packId = QStringLiteral("test-pack");
        const QStringList notSetUpDestinations{
            QStringLiteral("none"),
            QStringLiteral("http"),
            QStringLiteral("roboflow-dataset"),
        };
        for (const QString &destinationId : notSetUpDestinations) {
            QSettings().clear();

            SqlDataManager sql(QStringLiteral(":memory:"));
            QVERIFY(sql.initialize());
            DataController data(&sql);
            TestAiModelController controller(data, &sql);
            UploadManager mgr;
            mgr.migrateInstalledPacks({packId});
            mgr.setEditingPackId(packId);
            mgr.setDestinationId(destinationId);
            controller.setUploadManager(&mgr);

            UploadManager::PackSettings settings = mgr.packSettingsSnapshot(packId);
            QCOMPARE(settings.destinationId, destinationId);
            QCOMPARE(mgr.cannotSendReasonForSettings(settings, QString()),
                     UploadDestination::CannotSendReason::NotSetUp);

            QVERIFY(controller.beginSendRun({}));
            controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/nosetup.jpg"),
                                                       QStringLiteral("nosetuphash"), false);
            const QString stop = controller.stopMessageForPackForTest(packId);
            QVERIFY2(!stop.isEmpty(),
                     qPrintable(QStringLiteral("expected a stop for destination %1").arg(destinationId)));
            QVERIFY2(!stop.startsWith(QStringLiteral("not set up")), qPrintable(stop));
            QVERIFY2(stop.startsWith(packId), qPrintable(stop));
            controller.endSendRun();
        }

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Annotation reply failures record uploadFailureComment (same as image replies), including
    // the fixed timeout string.
    void annotationFailureUsesUploadFailureComment()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadAnnoFailureComment"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        FileRecord seed;
        seed.fileName = QStringLiteral("anno-fail.jpg");
        seed.fileHash = QStringLiteral("annofailhash");
        seed.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(seed);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = QStringLiteral("annofailhash");
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/anno-fail.jpg"),
                                                   QStringLiteral("annofailhash"), false);
        controller.driveAnnotationUploadReplyForTest(
            QStringLiteral("annofailhash"), false, QNetworkReply::TimeoutError, 0, {},
            QStringLiteral("Operation canceled"));

        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("annofailhash"));
        QVERIFY(after.has_value());
        QCOMPARE(after->sendAnnotationComment, QStringLiteral("Timed out — try again"));

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Consent stop uses CannotSendReason::NoConsent, not English substring match on the
    // translated reason (uk_UA replaces "Agree in Settings…").
    void consentStopUsesEnumUnderUkrainianTranslator()
    {
        ConsentUkrainianTranslator translator;
        QVERIFY(QCoreApplication::installTranslator(&translator));

        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadConsentEnumUa"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key"));
        mgr.setPhotoSize(QStringLiteral("original"));

        QString reason;
        const auto code = mgr.cannotSendReasonForSettings(mgr.packSettingsSnapshot(QStringLiteral("test-pack")),
                                                          QString(), &reason);
        QCOMPARE(code, UploadDestination::CannotSendReason::NoConsent);
        QVERIFY2(reason.contains(QStringLiteral("У Налаштуваннях")), qPrintable(reason));
        QVERIFY2(!reason.contains(QStringLiteral("Agree in Settings")), qPrintable(reason));

        controller.setUploadManager(&mgr);
        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/ua-consent.jpg"),
                                                   QStringLiteral("uaconsenthash"), false);

        QVERIFY(controller.stoppedPackIdsForTest().contains(QStringLiteral("test-pack")));
        // MissingConsent banner is the English noteUploadFailure line, not Configuration+UA text.
        const QString stop = controller.stopMessageForPackForTest(QStringLiteral("test-pack"));
        QVERIFY2(stop.contains(QStringLiteral("Agree in Settings")), qPrintable(stop));

        controller.endSendRun();
        QCoreApplication::removeTranslator(&translator);
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Batch of 3 without consent: first photo stops the pack; the other two already shown as
    // 'start' must still get failed/stopped answers (not stay on start).
    void consentStopResolvesEveryPhotoInBatch()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadConsentBatchResolve"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key"));
        mgr.setPhotoSize(QStringLiteral("original"));
        // No upload/allowed/api.roboflow.com → NoConsent.
        QCOMPARE(mgr.cannotSendPackStatus(QStringLiteral("test-pack"), QStringLiteral("user@example.com"))
                     .value(QStringLiteral("code")),
                 QStringLiteral("NoConsent"));
        controller.setUploadManager(&mgr);

        QSet<QString> imageHashes;
        QSet<QString> annoHashes;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &hash, bool success) {
                             QVERIFY(!success);
                             imageHashes.insert(hash);
                         });
        QObject::connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &hash, bool success) {
                             QVERIFY(!success);
                             annoHashes.insert(hash);
                         });

        QVERIFY(controller.beginSendRun({}));
        controller.driveSendPhotoListForTest(
            {{QStringLiteral("file:///tmp/a.jpg"), QStringLiteral("h1")},
             {QStringLiteral("file:///tmp/b.jpg"), QStringLiteral("h2")},
             {QStringLiteral("file:///tmp/c.jpg"), QStringLiteral("h3")}});
        controller.endSendRun();

        QCOMPARE(imageHashes.size(), 3);
        QCOMPARE(annoHashes.size(), 3);
        QVERIFY(imageHashes.contains(QStringLiteral("h1")));
        QVERIFY(imageHashes.contains(QStringLiteral("h2")));
        QVERIFY(imageHashes.contains(QStringLiteral("h3")));
        QVERIFY(annoHashes.contains(QStringLiteral("h1")));
        QVERIFY(annoHashes.contains(QStringLiteral("h2")));
        QVERIFY(annoHashes.contains(QStringLiteral("h3")));
        QVERIFY(controller.stoppedPackIdsForTest().contains(QStringLiteral("test-pack")));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void huggingFaceNamesAndMetadata()
    {
        QVERIFY(HuggingFace::isDatasetRepoId(QStringLiteral("me/my-photos.v2")));
        for (const char *bad : {"", "photos", "a/b/c", "me/", "/x", "me/..", "me/a..b", "me/a b", "me/a?x"})
            QVERIFY2(!HuggingFace::isDatasetRepoId(QString::fromLatin1(bad)), bad);
        QCOMPARE(HuggingFace::photoDir(QStringLiteral("abc123")), QStringLiteral("train/ab/abc123/"));
        // A key that is not a plain name never reaches a path as it is
        QVERIFY(!HuggingFace::photoDir(QStringLiteral("../../x")).contains(QStringLiteral("..")));

        const QByteArray voc =
            "<annotation><size><width>100</width><height>50</height></size>"
            "<object><name>2</name><bndbox><xmin>10</xmin><ymin>5</ymin><xmax>130</xmax><ymax>25</ymax></bndbox></object>"
            "<object><name>x</name><bndbox><xmin>1</xmin><ymin>1</ymin><xmax>2</xmax><ymax>2</ymax></bndbox></object>"
            "</annotation>";
        QString error;
        const auto line = HuggingFace::metadataLineFromVoc(voc, {{2, QStringLiteral("cat")}},
                                                           QStringLiteral("a.jpg"), &error);
        QVERIFY(line);
        QVERIFY(line->endsWith('\n'));
        const QJsonObject object = QJsonDocument::fromJson(*line).object();
        QCOMPARE(object.value("file_name").toString(), QStringLiteral("a.jpg"));
        // Whole numbers keep their decimals, so every file gives the column one type
        QVERIFY2(line->contains("\"bbox\":[[10.00,5.00,90.00,20.00]]"), line->constData());
        const QJsonObject boxes = object.value("objects").toObject();
        // x, y, width, height in pixels, clamped to the photo
        QCOMPARE(boxes.value("bbox").toArray(), (QJsonArray{QJsonArray{10, 5, 90, 20}}));
        QCOMPARE(boxes.value("categories").toArray(), QJsonArray{2});
        QCOMPARE(boxes.value("category_names").toArray(), QJsonArray{"cat"});

        const auto none = HuggingFace::metadataLineFromVoc("<annotation/>", {}, QStringLiteral("b.jpg"), &error);
        QVERIFY(none);
        QVERIFY(QJsonDocument::fromJson(*none).object().value("objects").toObject().value("bbox").toArray().isEmpty());
        QVERIFY(!HuggingFace::metadataLineFromVoc("not xml", {}, QStringLiteral("c.jpg"), &error));
    }

    void huggingFacePhotosShareOneCommit()
    {
        FakeHub hub;
        hub.hasCard = true;
        QNetworkAccessManager network;
        HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                       QStringLiteral("hf_secret"));
        QList<HuggingFace::Result> results;
        const auto done = [&](const HuggingFace::Result &result) { results.append(result); };
        uploader.add({QStringLiteral("aaa"), "jpeg-one", "{\"file_name\":\"aaa.jpg\"}\n"}, done);
        uploader.add({QStringLiteral("bbb"), "jpeg-two", "{\"file_name\":\"bbb.jpg\"}\n"}, done);
        QTRY_COMPARE(results.size(), 2);
        QVERIFY2(results.at(0).ok && results.at(1).ok, qPrintable(results.at(0).message));

        QCOMPARE(hub.requestsTo("/api/repos/create").size(), 1);
        const QJsonObject create = QJsonDocument::fromJson(hub.requestsTo("/api/repos/create").first().body).object();
        QCOMPARE(create.value("visibility").toString(), QStringLiteral("private"));
        QCOMPARE(create.value("type").toString(), QStringLiteral("dataset"));
        QCOMPARE(hub.requestsTo("/preupload/").size(), 1);
        QCOMPARE(hub.requestsTo("/info/lfs/objects/batch").size(), 1);
        QCOMPARE(hub.requestsTo("/storage/").size(), 2);
        QCOMPARE(hub.requestsTo("/verify").size(), 2);
        QCOMPARE(hub.requestsTo("/commit/main").size(), 1);
        QCOMPARE(hub.requestsTo("/storage/").first().body, QByteArray("jpeg-one"));

        // The token goes to the Hub and nowhere else
        for (const FakeHub::Request &request : hub.requests) {
            const bool storage = request.path.startsWith("/storage/");
            QCOMPARE(request.headers.value("authorization"), storage ? QByteArray() : QByteArray("Bearer hf_secret"));
            QVERIFY(!request.body.contains("hf_secret"));
            QVERIFY(!request.path.contains("hf_secret"));
        }

        const QList<QByteArray> lines = hub.requestsTo("/commit/main").first().body.trimmed().split('\n');
        QCOMPARE(lines.size(), 5); // header, two photos, two metadata files
        QStringList keys;
        QStringList paths;
        for (const QByteArray &line : lines) {
            const QJsonObject object = QJsonDocument::fromJson(line).object();
            keys << object.value("key").toString();
            paths << object.value("value").toObject().value("path").toString();
        }
        QCOMPARE(keys, QStringList({"header", "lfsFile", "file", "lfsFile", "file"}));
        QCOMPARE(paths.at(1), QStringLiteral("train/aa/aaa/aaa.jpg"));
        QCOMPARE(paths.at(2), QStringLiteral("train/aa/aaa/metadata.jsonl"));
    }

    void huggingFaceExistingRepoAndStoredPhoto()
    {
        FakeHub hub;
        hub.createStatus = 409;
        hub.alreadyStored = true;
        QNetworkAccessManager network;
        HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                       QStringLiteral("hf_secret"));
        QList<HuggingFace::Result> results;
        uploader.add({QStringLiteral("aaa"), "jpeg", "{}\n"},
                     [&](const HuggingFace::Result &result) { results.append(result); });
        QTRY_COMPARE(results.size(), 1);
        QVERIFY2(results.first().ok, qPrintable(results.first().message));
        QVERIFY(hub.requestsTo("/storage/").isEmpty());
        QCOMPARE(hub.requestsTo("/commit/main").size(), 1);
    }

    // A new dataset gets a card declaring the column types; an existing README stays.
    void huggingFaceWritesTheCardOnlyWhenAbsent()
    {
        for (const bool hasCard : {false, true}) {
            FakeHub hub;
            hub.hasCard = hasCard;
            QNetworkAccessManager network;
            HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                           QStringLiteral("hf_secret"));
            std::optional<HuggingFace::Result> result;
            uploader.add({QStringLiteral("aaa"), "jpeg", "{}\n"},
                         [&](const HuggingFace::Result &answer) { result = answer; });
            QTRY_VERIFY(result.has_value());
            QVERIFY2(result->ok, qPrintable(result->message));
            const QByteArray commit = hub.requestsTo("/commit/main").value(0).body;
            QCOMPARE(commit.contains("README.md"), !hasCard);
        }
    }

    // A README without the column types stays, and photos without boxes are left out; with
    // the types declared they go up.
    void huggingFaceLeavesBoxlessPhotosOutOfAnUntypedDataset()
    {
        for (const bool typed : {false, true}) {
            FakeHub hub;
            hub.hasCard = true;
            hub.cardText = typed ? "---\nconfigs:\n- config_name: default\n  features:\n  - name: image\n"
                                   "    dtype: image\n  - name: objects\n    struct:\n    - name: bbox\n"
                                   "      sequence:\n        sequence: float64\n    - name: categories\n"
                                   "      sequence: int64\n    - name: category_names\n"
                                   "      sequence: string\n---\nMine\n"
                                 : "# Mine\n";
            QNetworkAccessManager network;
            HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                           QStringLiteral("hf_secret"));
            QList<HuggingFace::Result> results;
            const auto done = [&](const HuggingFace::Result &result) { results.append(result); };
            uploader.add({QStringLiteral("aaa"), "jpeg", "{\"objects\":{\"bbox\":[]}}\n"}, done);
            uploader.add({QStringLiteral("bbb"), "jpeg2", "{\"objects\":{\"bbox\":[[1,2,3,4]]}}\n"}, done);
            QTRY_COMPARE(results.size(), 2);
            const QByteArray commit = hub.requestsTo("/commit/main").value(0).body;
            QVERIFY(commit.contains("bbb.jpg"));
            QCOMPARE(commit.contains("aaa.jpg"), typed);
            QVERIFY(!commit.contains("README.md"));
            QCOMPARE(results.at(0).ok, typed);
            if (!typed)
                QVERIFY(results.at(0).message.contains(QStringLiteral("without boxes")));
        }
    }

    // The dataset is asked for once, not once per commit.
    void huggingFaceCreatesTheDatasetOnce()
    {
        FakeHub hub;
        QNetworkAccessManager network;
        HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                       QStringLiteral("hf_secret"));
        QList<HuggingFace::Result> results;
        const auto done = [&](const HuggingFace::Result &result) { results.append(result); };
        uploader.add({QStringLiteral("aaa"), "jpeg", "{}\n"}, done);
        QTRY_COMPARE(results.size(), 1);
        uploader.add({QStringLiteral("bbb"), "jpeg2", "{}\n"}, done);
        QTRY_COMPARE(results.size(), 2);
        QVERIFY(results.at(1).ok);
        QCOMPARE(hub.requestsTo("/api/repos/create").size(), 1);
        QCOMPARE(hub.requestsTo("/commit/main").size(), 2);
    }

    // A storage refusal is not a refused token and leaves the run going; answers that would
    // repeat for every photo stop it.
    void huggingFaceWhichFailuresStopTheRun()
    {
        const auto upload = [](FakeHub &hub) {
            QNetworkAccessManager network;
            HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                           QStringLiteral("hf_secret"));
            std::optional<HuggingFace::Result> result;
            uploader.add({QStringLiteral("aaa"), "jpeg", "{}\n"},
                         [&](const HuggingFace::Result &answer) { result = answer; });
            [&]() { QTRY_VERIFY(result.has_value()); }();
            return result.value_or(HuggingFace::Result{});
        };
        FakeHub storageRefuses;
        storageRefuses.storageStatus = 403;
        const HuggingFace::Result storage = upload(storageRefuses);
        QVERIFY(!storage.ok);
        QVERIFY(!storage.stopRun);
        QCOMPARE(storage.httpStatus, 0);
        QVERIFY2(storage.message.contains(QStringLiteral("storage")), qPrintable(storage.message));

        for (const int status : {404, 429}) {
            FakeHub hub;
            hub.commitStatus = status;
            const HuggingFace::Result result = upload(hub);
            QVERIFY(!result.ok);
            QVERIFY2(result.stopRun, qPrintable(result.message));
        }
    }

    void huggingFaceFailures_data()
    {
        QTest::addColumn<int>("createStatus");
        QTest::addColumn<int>("commitStatus");
        QTest::addColumn<QString>("storage");
        QTest::addColumn<QString>("says");
        QTest::newRow("bad token") << 401 << 200 << QString() << QStringLiteral("refused the token");
        QTest::newRow("server error") << 200 << 500 << QString() << QStringLiteral("500");
        QTest::newRow("slow down") << 200 << 429 << QString() << QStringLiteral("slow down");
        QTest::newRow("plain http storage") << 200 << 200 << QStringLiteral("http://example.com")
                                            << QStringLiteral("cannot do");
    }

    void huggingFaceFailures()
    {
        QFETCH(int, createStatus);
        QFETCH(int, commitStatus);
        QFETCH(QString, storage);
        QFETCH(QString, says);
        FakeHub hub;
        hub.createStatus = createStatus;
        hub.commitStatus = commitStatus;
        hub.commitError = "echo hf_secret";
        hub.uploadHrefBase = storage;
        QNetworkAccessManager network;
        HuggingFace::Uploader uploader(&network, hub.endpoint(), QStringLiteral("me/photos"),
                                       QStringLiteral("hf_secret"));
        QList<HuggingFace::Result> results;
        const auto done = [&](const HuggingFace::Result &result) { results.append(result); };
        uploader.add({QStringLiteral("aaa"), "jpeg", "{}\n"}, done);
        uploader.add({QStringLiteral("bbb"), "jpeg2", "{}\n"}, done);
        QTRY_COMPARE(results.size(), 2);
        for (const HuggingFace::Result &result : results) {
            QVERIFY(!result.ok);
            QVERIFY2(result.message.contains(says), qPrintable(result.message));
            QVERIFY(!result.message.contains(QStringLiteral("hf_secret")));
        }
        if (createStatus == 401)
            QCOMPARE(hub.requests.size(), 1);
        if (!storage.isEmpty())
            QVERIFY(hub.requestsTo("/commit/").isEmpty());
    }

    // Photos of one send run end up in one commit, and each gets both of its answers.
    void huggingFaceSendRunThroughController()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadHuggingFaceRun"));
        QSettings().clear();

        FakeHub hub;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        controller.setHuggingFaceEndpoint(hub.endpoint());
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("huggingface-dataset"));
        mgr.setHuggingFaceRepo(QStringLiteral("me/photos"));
        mgr.setHuggingFaceToken(QStringLiteral("hf_secret"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setHostAllowed(QStringLiteral("huggingface.co"), true);
        controller.setUploadManager(&mgr);

        QTemporaryDir dir;
        QList<QPair<QString, QString>> photos;
        for (const char *name : {"h1", "h2"}) {
            const QString path = dir.filePath(QString::fromLatin1(name) + QStringLiteral(".jpg"));
            QImage image(100, 100, QImage::Format_RGB32);
            image.fill(name[1] == '1' ? Qt::red : Qt::blue);
            QVERIFY(image.save(path, "JPG"));
            photos.append({QUrl::fromLocalFile(path).toString(), QString::fromLatin1(name)});
        }
        int imageOk = 0;
        int annotationOk = 0;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &, bool success) { imageOk += success; });
        QObject::connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &, bool success) { annotationOk += success; });

        QVERIFY(controller.beginSendRun({}));
        controller.driveSendPhotoListForTest(photos);
        QTRY_COMPARE(imageOk, 2);
        QCOMPARE(annotationOk, 2);
        controller.endSendRun();
        QCOMPARE(hub.requestsTo("/commit/main").size(), 1);
        QCOMPARE(hub.requestsTo("/storage/").size(), 2);
        QVERIFY(hub.requestsTo("/storage/").first().body.startsWith("\xff\xd8"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // One commit holds the whole batch, so its failure is one answer of the server, not one a photo
    void huggingFaceOneFailedCommitDoesNotStopTheRun()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadHuggingFaceCommit"));
        QSettings().clear();

        FakeHub hub;
        hub.commitStatus = 503;
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        controller.setHuggingFaceEndpoint(hub.endpoint());
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("huggingface-dataset"));
        mgr.setHuggingFaceRepo(QStringLiteral("me/photos"));
        mgr.setHuggingFaceToken(QStringLiteral("hf_secret"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setHostAllowed(QStringLiteral("huggingface.co"), true);
        controller.setUploadManager(&mgr);

        QTemporaryDir dir;
        QList<QPair<QString, QString>> photos;
        for (int i = 0; i < 6; ++i) {
            const QString name = QStringLiteral("h%1").arg(i);
            const QString path = dir.filePath(name + QStringLiteral(".jpg"));
            QImage image(100, 100, QImage::Format_RGB32);
            image.fill(QColor(40 * i, 0, 0));
            QVERIFY(image.save(path, "JPG"));
            photos.append({QUrl::fromLocalFile(path).toString(), name});
        }
        int answered = 0;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &, bool) { ++answered; });
        QSignalSpy stopped(&controller, &AiModelController::sendRunFatalStopped);

        QVERIFY(controller.beginSendRun({}));
        controller.driveSendPhotoListForTest(photos);
        QTRY_COMPARE(answered, 6);
        controller.endSendRun();
        QCOMPARE(hub.requestsTo("/commit/main").size(), 1);
        QCOMPARE(stopped.size(), 0);

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // A project takes the key of the pack it started from only to that pack's server; a key typed
    // for another server is the project's own, though it reads the same
    void aKeyTypedForAnotherServerStays()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadProjectKey"));
        QSettings().clear();

        UploadManager mgr;
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("https://one.example/photo"));
        mgr.setHttpApiKey(QStringLiteral("the-key"));
        mgr.ensureProjectSettings(QStringLiteral("project-1"), QStringLiteral("test-pack"));
        mgr.setEditingPackId(QStringLiteral("project-1"));
        QCOMPARE(mgr.httpApiKey(), QStringLiteral("the-key"));

        mgr.setHttpFileUrl(QStringLiteral("https://two.example/photo"));
        QCOMPARE(mgr.httpApiKey(), QString());
        mgr.setHttpApiKey(QStringLiteral("the-key"));
        QCOMPARE(mgr.httpApiKey(), QStringLiteral("the-key"));
        mgr.setHttpFileUrl(QStringLiteral("https://two.example/other"));
        QCOMPARE(mgr.httpApiKey(), QStringLiteral("the-key"));

        // Another server and back, with something else changed there: the pack's key still comes
        mgr.ensureProjectSettings(QStringLiteral("project-2"), QStringLiteral("test-pack"));
        mgr.setEditingPackId(QStringLiteral("project-2"));
        mgr.setHttpFileUrl(QStringLiteral("https://two.example/photo"));
        mgr.setHttpKeyHeader(QStringLiteral("X-Key"));
        mgr.setHttpFileUrl(QStringLiteral("https://one.example/photo"));
        QCOMPARE(mgr.httpApiKey(), QStringLiteral("the-key"));
        // Emptied by hand, it stays empty
        mgr.setHttpApiKey(QString());
        QCOMPARE(mgr.httpApiKey(), QString());

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // NoConsent refusal must resolve the row (image + annotation answers) and delete the
    // resized temp copy scheduled for this photo.
    void canSendPackRefusalResolvesRowAndDeletesTemp()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadCanSendRefuse"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        // No upload/allowed/api.roboflow.com consent → NoConsent.
        QCOMPARE(mgr.cannotSendPackStatus(QStringLiteral("test-pack"), QStringLiteral("user@example.com"))
                     .value(QStringLiteral("code")),
                 QStringLiteral("NoConsent"));
        controller.setUploadManager(&mgr);

        QTemporaryFile tmp(QDir::temp().filePath(QStringLiteral("upload-refuse-XXXXXX.jpg")));
        QVERIFY(tmp.open());
        tmp.write("jpeg");
        tmp.setAutoRemove(false);
        const QString localPath = tmp.fileName();
        tmp.close();
        QVERIFY(QFile::exists(localPath));
        const QString fileUrl = QUrl::fromLocalFile(localPath).toString();

        FileRecord file;
        file.fileName = QStringLiteral("refuse.jpg");
        file.fileHash = QStringLiteral("refusehash");
        file.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(file);
        QVERIFY(fileId > 0);
        SendHistoryRecord seed;
        seed.fileID = fileId;
        seed.fileHash = QStringLiteral("refusehash");
        QVERIFY(sql.insertSendHistoryIfAbsent(seed));

        int imageAnswers = 0;
        int annoAnswers = 0;
        bool imageOk = true;
        bool annoOk = true;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &hash, bool success) {
                             QCOMPARE(hash, QStringLiteral("refusehash"));
                             ++imageAnswers;
                             imageOk = success;
                         });
        QObject::connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &hash, bool success) {
                             QCOMPARE(hash, QStringLiteral("refusehash"));
                             ++annoAnswers;
                             annoOk = success;
                         });

        controller.driveProcessAndSendImageForTest(fileUrl, QStringLiteral("refusehash"), true);

        QCOMPARE(imageAnswers, 1);
        QVERIFY(!imageOk);
        QCOMPARE(annoAnswers, 1);
        QVERIFY(!annoOk);
        // Deletion runs on a worker; wait for the resized copy to go. The photo itself stays.
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(localPath + QStringLiteral(".copy.jpg")), 3000);
        QVERIFY(QFile::exists(localPath));
        QFile::remove(localPath);

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // saveCopyOfImage failure on the resized path must mark the photo failed and emit
    // imageProcessedSignal so the batch callback counter can finish.
    void resizeCopyFailureReportsFailedPhoto()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        FileRecord file;
        file.fileName = QStringLiteral("fail-copy.jpg");
        file.fileHash = QStringLiteral("failcopyhash");
        file.updateDate = QDateTime(QDate(2026, 11, 27), QTime(12, 0));
        const int fileId = sql.addFile(file);
        QVERIFY(fileId > 0);
        SendHistoryRecord seed;
        seed.fileID = fileId;
        seed.fileHash = QStringLiteral("failcopyhash");
        QVERIFY(sql.insertSendHistoryIfAbsent(seed));

        int processed = 0;
        QString answerMessage;
        bool answerSuccess = true;
        QObject::connect(&controller, &AiModelController::imageProcessedSignal, &controller,
                         [&](int, const QString &hash) {
                             QCOMPARE(hash, QStringLiteral("failcopyhash"));
                             ++processed;
                         });
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &answer, const QString &hash, bool success) {
                             QCOMPARE(hash, QStringLiteral("failcopyhash"));
                             answerSuccess = success;
                             answerMessage = answer.value(QStringLiteral("message")).toString();
                         });

        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/fail-copy.jpg"),
                                                   QStringLiteral("failcopyhash"), true);

        QCOMPARE(processed, 1);
        QVERIFY(!answerSuccess);
        QVERIFY(!answerMessage.isEmpty());

        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("failcopyhash"));
        QVERIFY(after.has_value());
        QCOMPARE(after->sendFileStatus, sendStatus::failed);
        QCOMPARE(after->sendFileComment, answerMessage);
    }

    // Opening a photo must not wipe SendHistory send columns (ON CONFLICT DO UPDATE with
    // empty fields reselects the photo as "never sent" and re-uploads to Roboflow).
    void openPhotoDoesNotResetSendHistory()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);

        FileRecord file;
        file.fileName = QStringLiteral("sent.jpg");
        file.fileHash = QStringLiteral("senthash");
        file.updateDate = QDateTime(QDate(2026, 11, 27), QTime(12, 0));
        const int fileId = sql.addFile(file);
        QVERIFY(fileId > 0);

        const QDateTime sentAt = QDateTime(QDate(2026, 11, 27), QTime(12, 5));
        SendHistoryRecord send;
        send.fileID = fileId;
        send.fileHash = QStringLiteral("senthash");
        send.sendFileName = QStringLiteral("sent.jpg");
        send.sendFileDate = sentAt;
        send.sendFileStatus = sendStatus::succeeded;
        send.sendFileComment = QStringLiteral("Image sent successfully");
        send.sendAnnotationDate = sentAt;
        send.sendAnnotationStatus = sendStatus::succeeded;
        send.sendAnnotationComment = QStringLiteral("Annotation sent successfully");
        QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));

        // Real open path: addOpenedImage → sqlAddImage
        QVERIFY(data.addOpenedImage(QStringLiteral("file:///sent.jpg"), 640, 480,
                                    QStringLiteral("senthash")).has_value());

        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("senthash"));
        QVERIFY(after.has_value());
        // Upsert-with-empty wipes name/comment to ""; statuses become SQL NULL (reselected as new).
        QCOMPARE(after->sendFileName, QStringLiteral("sent.jpg"));
        QCOMPARE(after->sendFileComment, QStringLiteral("Image sent successfully"));
        QCOMPARE(after->sendAnnotationComment, QStringLiteral("Annotation sent successfully"));

        const auto unsent = sql.selectUnsentFullImages(QStringLiteral("birds"), 100, false);
        for (const auto &row : unsent)
            QVERIFY2(row.second != QStringLiteral("senthash"),
                     "opened sent photo selected again by selectUnsentFullImages");

        const auto breakdown = sql.selectUnsentSendBreakdown(QStringLiteral("birds"), 100, false);
        QCOMPARE(breakdown.neverSent, 0);
        QCOMPARE(breakdown.total(), 0);
    }

    // Real SQL for selectUnsentFullImages (not only the C++ photoNeedsSend copy).
    void aPersonsProjectStoresItsOwnCopyOfAPhoto()
    {
        QCOMPARE(HuggingFace::photoKey(QStringLiteral("abc"), 0), QStringLiteral("abc"));
        QVERIFY(HuggingFace::photoKey(QStringLiteral("abc"), 1) != HuggingFace::photoKey(QStringLiteral("abc"), 2));
    }

    void selectUnsentFullImagesSqlFixtures()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());

        auto insertPhoto = [&sql](const QString &hash, const QString &name, const QDateTime &filesUpdate,
                                  int fileStatus, int annoStatus, const QDateTime &fileSend,
                                  const QDateTime &annoSend, const QDateTime &boxesUpdate, bool hasBoxes) {
            FileRecord file;
            file.fileName = name;
            file.fileHash = hash;
            file.updateDate = filesUpdate;
            const int fileId = sql.addFile(file);
            QVERIFY(fileId > 0);

            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            send.sendFileName = name;
            send.sendFileDate = fileSend;
            send.sendFileStatus = fileStatus;
            send.sendAnnotationDate = annoSend;
            send.sendAnnotationStatus = annoStatus;
            QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));

            if (hasBoxes) {
                AnnotationRecord anno;
                anno.fileID = fileId;
                anno.annotationName = name + QStringLiteral(".xml");
                anno.annotationXML = QStringLiteral("<annotation><object><name>0</name></object></annotation>");
                anno.updateDate = boxesUpdate;
                QVERIFY(sql.addAnnotation(anno));
            }
        };

        const QDateTime tOpen = QDateTime(QDate(2026, 11, 27), QTime(0, 51));
        const QDateTime tSend = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 17));
        const QDateTime tBoxesOld = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 13));
        const QDateTime tBoxesNew = QDateTime(QDate(2026, 11, 27), QTime(0, 50));

        // Opened only: Files.UpdateDate newer than send; boxes older — must NOT be selected (C7)
        insertPhoto(QStringLiteral("opened1"), QStringLiteral("opened.jpg"), tOpen,
                    sendStatus::succeeded, sendStatus::succeeded, tSend, tSend, tBoxesOld, true);
        // No boxes / incomplete annotation NULL after photo success — selected until marked sent
        insertPhoto(QStringLiteral("nobox1"), QStringLiteral("nobox.jpg"), tSend,
                    sendStatus::succeeded, -1, tSend, {}, {}, false);
        // Failed annotation — selected (C10)
        insertPhoto(QStringLiteral("fail1"), QStringLiteral("fail.jpg"), tSend,
                    sendStatus::succeeded, sendStatus::failed, tSend, tSend, tBoxesOld, true);
        // Boxes edited after good send — selected
        insertPhoto(QStringLiteral("edit1"), QStringLiteral("edit.jpg"), tOpen,
                    sendStatus::succeeded, sendStatus::succeeded, tSend, tSend, tBoxesNew, true);
        // Nothing-to-send marker (annotation succeeded, no boxes) — must NOT be selected
        insertPhoto(QStringLiteral("empty1"), QStringLiteral("empty.jpg"), tOpen,
                    sendStatus::succeeded, sendStatus::succeeded, tSend, tSend, {}, false);

        const auto rows = sql.selectUnsentFullImages(QStringLiteral("birds"), 100, false);
        QSet<QString> hashes;
        for (const auto &row : rows)
            hashes.insert(row.second);

        QVERIFY(!hashes.contains(QStringLiteral("opened1")));
        QVERIFY(hashes.contains(QStringLiteral("nobox1")));
        QVERIFY(hashes.contains(QStringLiteral("fail1")));
        QVERIFY(hashes.contains(QStringLiteral("edit1")));
        QVERIFY(!hashes.contains(QStringLiteral("empty1")));

        // A send takes a part of the queue: the photo that failed waits for the others
        const auto part = sql.selectUnsentFullImages(QStringLiteral("birds"), 2, false);
        QCOMPARE(part.size(), 2);
        for (const auto &row : part)
            QVERIFY(row.second != QStringLiteral("fail1"));

        // A photo left with an annotation that holds no box
        insertPhoto(QStringLiteral("bare1"), QStringLiteral("bare.jpg"), tOpen,
                    sendStatus::succeeded, sendStatus::succeeded, tSend, tSend, {}, false);
        QSqlQuery bare(sql.database());
        QVERIFY(bare.exec(QStringLiteral("INSERT INTO Annotations (FileID, AnnotationXML) "
                                         "SELECT FileID, '<annotation/>' FROM Files WHERE FileHash = 'bare1'")));

        // The whole dataset: every photo with a box, however its last send went
        QStringList annotated;
        for (const auto &row : sql.selectAnnotatedImages())
            annotated.append(row.second);
        QCOMPARE(annotated, QStringList({QStringLiteral("opened1"), QStringLiteral("fail1"),
                                         QStringLiteral("edit1")}));
        // Only photos whose file is still there are offered
        QTemporaryDir photos;
        QVERIFY(photos.isValid());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        QCOMPARE(controller.annotatedPhotoCount(), 0);
        for (const char *hash : {"opened1", "fail1", "edit1"}) {
            QFile photo(photos.filePath(QString::fromLatin1(hash)));
            QVERIFY(photo.open(QIODevice::WriteOnly));
            QSqlQuery rename(sql.database());
            rename.prepare(QStringLiteral("UPDATE Files SET FileName = ? WHERE FileHash = ?"));
            rename.addBindValue(QUrl::fromLocalFile(photo.fileName()).toString());
            rename.addBindValue(QString::fromLatin1(hash));
            QVERIFY(rename.exec());
        }
        QCOMPARE(controller.annotatedPhotoCount(), 3);
        QCOMPARE(controller.sendSheetPhotos(QStringLiteral("allAnnotated")).size(), 3);

        // Breakdown from the same SQL selection (reasons match C7/C10 classes)
        insertPhoto(QStringLiteral("new1"), QStringLiteral("new.jpg"), tSend, -1, -1, {}, {}, {},
                    false);
        const auto breakdown = sql.selectUnsentSendBreakdown(QStringLiteral("birds"), 100, false);
        QCOMPARE(breakdown.neverSent, 1); // new1
        QCOMPARE(breakdown.failedEarlier, 1); // fail1
        QCOMPARE(breakdown.boxesNotSent, 1); // nobox1
        QCOMPARE(breakdown.boxesChanged, 1); // edit1
        QCOMPARE(breakdown.total(), 4);
        QCOMPARE(UploadDestination::formatSendBreakdown(breakdown),
                 QStringLiteral("1 new · 1 failed earlier · 1 boxes not sent · 1 boxes changed"));

        // Photos without boxes stay behind, but not one whose boxes were removed after a send
        insertPhoto(QStringLiteral("cleared1"), QStringLiteral("cleared.jpg"), tOpen,
                    sendStatus::succeeded, sendStatus::succeeded, tSend, tSend, {}, false);
        QSqlQuery cleared(sql.database());
        cleared.prepare(QStringLiteral("INSERT INTO Annotations (FileID, AnnotationXML, UpdateDate) "
                                       "SELECT FileID, '<annotation/>', ? FROM Files WHERE FileHash = 'cleared1'"));
        cleared.addBindValue(tBoxesNew);
        QVERIFY(cleared.exec());
        QSet<QString> boxed;
        for (const auto &row : sql.selectUnsentFullImages(QStringLiteral("birds"), 100, false, true))
            boxed.insert(row.second);
        QCOMPARE(boxed, QSet<QString>({QStringLiteral("fail1"), QStringLiteral("edit1"),
                                       QStringLiteral("cleared1")}));
        QCOMPARE(sql.selectUnsentSendBreakdown(QStringLiteral("birds"), 100, false, true).total(), 3);
        // The photos left behind are counted past what one send takes
        const int waiting = sql.selectUnsentFullImages(QStringLiteral("birds"), -1, false).size();
        for (int i = 0; i < maxPhotosPerSync + 5; ++i)
            insertPhoto(QStringLiteral("many%1").arg(i), QStringLiteral("many%1.jpg").arg(i), tSend,
                        -1, -1, {}, {}, {}, false);
        QCOMPARE(controller.sendSheetUnboxedCount(), waiting - 3 + maxPhotosPerSync + 5);
    }

    // A photo is added to the queue with the rows a real send leaves
    static void addQueuedPhoto(SqlDataManager &sql, const QString &hash, int fileStatus, int annoStatus, bool hasBoxes)
    {
        const QDateTime sent = QDateTime(QDate(2026, 11, 27), QTime(0, 44, 17));
        FileRecord file;
        file.fileName = hash + QStringLiteral(".jpg");
        file.fileHash = hash;
        file.updateDate = sent;
        const int fileId = sql.addFile(file);
        QVERIFY(fileId > 0);
        SendHistoryRecord send;
        send.fileID = fileId;
        send.fileHash = hash;
        send.sendFileName = file.fileName;
        send.sendFileDate = fileStatus < 0 ? QDateTime() : sent;
        send.sendFileStatus = fileStatus;
        send.sendAnnotationDate = annoStatus < 0 ? QDateTime() : sent;
        send.sendAnnotationStatus = annoStatus;
        QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));
        if (hasBoxes) {
            AnnotationRecord anno;
            anno.fileID = fileId;
            anno.annotationName = file.fileName + QStringLiteral(".xml");
            anno.annotationXML = QStringLiteral("<annotation><object><name>0</name></object></annotation>");
            anno.updateDate = sent.addSecs(-10);
            QVERIFY(sql.addAnnotation(anno));
        }
    }

    // The cloud refuses a photo with a class it lacks; the photo stays in the queue as failed.
    // 100 of them must not keep every newer photo out of one send.
    void photosRefusedForTheirClassesDoNotKeepNewOnesOutOfASend()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        for (int i = 0; i < 150; ++i)
            addQueuedPhoto(sql, QStringLiteral("refused%1").arg(i), sendStatus::succeeded, sendStatus::failed, true);
        for (int i = 0; i < 10; ++i)
            addQueuedPhoto(sql, QStringLiteral("fresh%1").arg(i), -1, -1, false);
        int fresh = 0;
        for (const auto &row : sql.selectUnsentFullImages(QStringLiteral("birds"), maxPhotosPerSync, false))
            fresh += row.second.startsWith(QLatin1String("fresh"));
        QCOMPARE(fresh, 10);
    }

    // Both counts of one send stop at its size; the sheet's "without boxes stay behind" must not
    void theWaitingPhotosWithoutBoxesAreCountedPastOneSend_data()
    {
        QTest::addColumn<int>("unboxed");
        QTest::addColumn<int>("boxed");
        QTest::newRow("170 waiting, 20 with boxes") << 150 << 20;
        QTest::newRow("5 150 waiting, 150 with boxes") << 5000 << 150;
        QTest::newRow("70 waiting, 40 with boxes") << 30 << 40;
    }

    void theWaitingPhotosWithoutBoxesAreCountedPastOneSend()
    {
        QFETCH(int, unboxed);
        QFETCH(int, boxed);
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        for (int i = 0; i < unboxed; ++i)
            addQueuedPhoto(sql, QStringLiteral("plain%1").arg(i), -1, -1, false);
        for (int i = 0; i < boxed; ++i)
            addQueuedPhoto(sql, QStringLiteral("boxed%1").arg(i), -1, -1, true);
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        QCOMPARE(controller.sendSheetUnboxedCount(), unboxed);
    }

    // Both kinds of failed attempt (the image did not go, the boxes did not go) wait for the
    // photos that were never tried, however many of them there are
    void photosThatFailedEitherWayGoAfterTheNewOnes()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        for (int i = 0; i < 120; ++i)
            addQueuedPhoto(sql, QStringLiteral("imagefailed%1").arg(i), sendStatus::rescheduled, -1, false);
        for (int i = 0; i < 120; ++i)
            addQueuedPhoto(sql, QStringLiteral("boxesfailed%1").arg(i), sendStatus::succeeded, sendStatus::failed, true);
        for (int i = 0; i < 30; ++i)
            addQueuedPhoto(sql, QStringLiteral("fresh%1").arg(i), -1, -1, false);
        QStringList firstPress;
        for (const auto &row : sql.selectUnsentFullImages(QStringLiteral("birds"), maxPhotosPerSync, false))
            firstPress << row.second;
        QCOMPARE(firstPress.size(), maxPhotosPerSync);
        for (int i = 0; i < 30; ++i)
            QVERIFY2(firstPress.contains(QStringLiteral("fresh%1").arg(i)), qPrintable(QStringLiteral("fresh%1 left out").arg(i)));
    }

    // The held-back line is about the whole queue, not the part one send takes
    void theHeldBackLineCountsEveryPhotoTheCloudRefuses()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        for (int i = 0; i < 150; ++i)
            addQueuedPhoto(sql, QStringLiteral("ownclass%1").arg(i), sendStatus::succeeded, sendStatus::failed, true);
        for (int i = 0; i < 10; ++i)
            addQueuedPhoto(sql, QStringLiteral("fresh%1").arg(i), -1, -1, false);
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        const QVariantMap held = controller.sendSheetHeldBack(QStringLiteral("newChanged"));
        QCOMPARE(held.value(QStringLiteral("photos")).toInt(), 150);
        QCOMPARE(held.value(QStringLiteral("classes")).toStringList(), QStringList{QStringLiteral("палета")});
    }

    // A refusal of one photo says nothing of the server
    void onlyAServerThatDoesNotAnswerStopsTheSend()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        QSignalSpy stopped(&controller, &AiModelController::sendRunFatalStopped);
        const QString pack = controller.packOfForTest(QStringLiteral("unknown"));
        for (int i = 0; i < 4; ++i)
            QVERIFY(!controller.answerForTest(pack, 500));
        // One success starts the count again, as does an answer about one photo
        controller.successForTest(QStringLiteral("unknown"));
        for (int i = 0; i < 4; ++i)
            QVERIFY(!controller.answerForTest(pack, 429));
        for (int i = 0; i < 20; ++i)
            QVERIFY(!controller.answerForTest(pack, 422));
        for (int i = 0; i < 4; ++i)
            QVERIFY(!controller.answerForTest(pack, 503));
        QCOMPARE(stopped.size(), 0);
        QVERIFY(controller.answerForTest(pack, 0));
        QCOMPARE(stopped.size(), 1);
    }

    // The whole run against a server played by the test: what is asked for, and when it ends
    void aSendRunAsksForEveryPhotoOnceAndEnds_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<bool>("stop");
        QTest::addColumn<int>("asked");
        QTest::addColumn<QString>("report");
        QTest::newRow("all accepted") << 200 << false << 20 << QString();
        // The first 15 are refused one by one, the rest accepted: the refusals hold none back
        QTest::newRow("refusals then accepted") << 0 << false << 25 << QString();
        QTest::newRow("all refused") << 422 << false << 20 << QString();
        QTest::newRow("no answer") << 503 << false << 8 << QStringLiteral("Sent: 0, waiting: 20");
        QTest::newRow("stopped by hand") << 200 << true << 4 << QStringLiteral("Sent: 4, waiting: 16");
    }

    void aSendRunAsksForEveryPhotoOnceAndEnds()
    {
        QFETCH(int, status);
        QFETCH(bool, stop);
        QFETCH(int, asked);
        QFETCH(QString, report);
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadSendRun"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        QTemporaryDir folder;
        QList<QPair<QString, QString>> images;
        const bool mixed = status == 0;
        const int photos = mixed ? 25 : 20;
        for (int i = 0; i <= photos; ++i) {
            const QString hash = QStringLiteral("run%1").arg(i);
            const QString path = folder.filePath(hash + QStringLiteral(".jpg"));
            // The last one has lost its file
            if (i < photos) {
                QFile file(path);
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write(tinyJpeg());
            }
            const QString url = QUrl::fromLocalFile(path).toString();
            addQueuedPhoto(sql, hash, -1, -1, false);
            images.append(qMakePair(url, hash));
        }
        if (asked < 20 || mixed)
            images.removeLast();

        QTimer server;
        int answered = 0;
        connect(&server, &QTimer::timeout, this, [&]() {
            while (answered < controller.pendingUploads.size()) {
                if (stop)
                    controller.stopSendRun();
                const int answer = mixed ? (answered < 15 ? 422 : 200) : status;
                controller.pendingUploads.at(answered++)->finishWith(
                    answer == 200 ? QNetworkReply::NoError : QNetworkReply::UnknownContentError,
                    answer, {});
            }
        });
        server.start(1);
        QVERIFY(controller.beginSendRun({}));
        controller.driveSendPhotoListForTest(images);
        controller.endSendRun();

        QCOMPARE(controller.postedUploads.size(), asked);
        QVERIFY2(controller.sendRunStopMessageForTest().contains(report),
                 qPrintable(controller.sendRunStopMessageForTest()));
        if (mixed) {
            for (int i = 15; i < photos; ++i) {
                const auto row = sql.selectSendHistoryRecordByFileHash(QStringLiteral("run%1").arg(i));
                QVERIFY(row.has_value());
                QCOMPARE(row->sendFileStatus, sendStatus::succeeded);
            }
        } else if (report.isEmpty()) {
            QCOMPARE(controller.sendRunStopMessageForTest(), QString());
            const auto gone = sql.selectSendHistoryRecordByFileHash(QStringLiteral("run20"));
            QVERIFY(gone.has_value());
            QCOMPARE(gone->sendFileComment, QStringLiteral("The photo file is gone"));
        }

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // The list taken at a press holds everything that can go, past the size of a batch, and a
    // photo the cloud refuses once
    void theSendListHoldsEveryPhotoThatCanGo()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        constexpr int canGo = 130;
        constexpr int refused = 150;
        constexpr int failedOnTheNetwork = 5;
        for (int i = 0; i < refused; ++i)
            addQueuedPhoto(sql, QStringLiteral("ownclass%1").arg(i), sendStatus::succeeded, sendStatus::failed, true);
        for (int i = 0; i < failedOnTheNetwork; ++i)
            addQueuedPhoto(sql, QStringLiteral("netfailed%1").arg(i), sendStatus::succeeded, sendStatus::failed, true);
        for (int i = 0; i < canGo; ++i)
            addQueuedPhoto(sql, QStringLiteral("fresh%1").arg(i), -1, -1, false);

        QHash<QString, int> attempts;
        QSet<QString> sent;
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        for (const QVariant &photo : controller.sendSheetPhotos(QStringLiteral("newChanged"))) {
            const QString hash = photo.toMap().value(QStringLiteral("fileHash")).toString();
            ++attempts[hash];
            if (!hash.startsWith(QLatin1String("ownclass")))
                sent.insert(hash);
        }
        QCOMPARE(sent.size(), canGo + failedOnTheNetwork);
        QCOMPARE(attempts.size(), canGo + failedOnTheNetwork + refused);
        for (auto it = attempts.cbegin(); it != attempts.cend(); ++it)
            QVERIFY2(it.value() == 1, qPrintable(it.key() + QStringLiteral(" was tried %1 times").arg(it.value())));
    }

    // photoNeedsSend is the bool form of classifySendReason; both are production predicates.
    void classifySendReasonMatchesPhotoNeedsSend()
    {
        using namespace UploadDestination;
        const auto expect = [](const SendSelectionState &state, SendReason reason) {
            QCOMPARE(classifySendReason(state), reason);
            QCOMPARE(photoNeedsSend(state), reason != SendReason::None);
        };

        expect(SendSelectionState{}, SendReason::NeverSent);

        SendSelectionState failed;
        failed.sendFileStatus = statusSucceeded;
        failed.sendAnnotationStatus = statusFailed;
        expect(failed, SendReason::FailedEarlier);

        SendSelectionState boxesNotSent;
        boxesNotSent.sendFileStatus = statusSucceeded;
        boxesNotSent.sendAnnotationStatus = statusUnset;
        expect(boxesNotSent, SendReason::BoxesNotSent);

        SendSelectionState boxesChanged;
        boxesChanged.sendFileStatus = statusSucceeded;
        boxesChanged.sendAnnotationStatus = statusSucceeded;
        boxesChanged.sendAnnotationDate = QDateTime(QDate(2026, 11, 27), QTime(0, 40));
        boxesChanged.boxesUpdateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 50));
        expect(boxesChanged, SendReason::BoxesChanged);

        SendSelectionState done;
        done.sendFileStatus = statusSucceeded;
        done.sendAnnotationStatus = statusSucceeded;
        done.sendAnnotationDate = QDateTime(QDate(2026, 11, 27), QTime(0, 40));
        done.boxesUpdateDate = QDateTime(QDate(2026, 11, 27), QTime(0, 40));
        expect(done, SendReason::None);

        SendBreakdownCounts phoneStyle;
        phoneStyle.neverSent = 1;
        phoneStyle.failedEarlier = 27;
        phoneStyle.boxesNotSent = 8;
        QCOMPARE(formatSendBreakdown(phoneStyle),
                 QStringLiteral("1 new · 27 failed earlier · 8 boxes not sent"));
    }

    // Controller-level: a fatal answer must let the batch wait finish (no hang).
    void fatalStopEndsControllerRun()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        QElapsedTimer timer;
        timer.start();
        controller.driveFatalStopAndWaitForTest(2);
        QVERIFY2(timer.elapsed() < 2000,
                 "waitForAllCallbacks hung after fatal stop (callbackCounter zeroed?)");
    }

    // Send batch must not forget the user's opened photos (consent fail and success share this path).
    void sendBatchKeepsUserOpenedPhotos()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        QVERIFY(data.addOpenedImage(QStringLiteral("file:///user.jpg"), 640, 480,
                                    QStringLiteral("userhash")).has_value());
        QCOMPARE(data.getOpenedImagesNameHashes().size(), 1);

        controller.driveSendBatchPreserveOpenedForTest(
            {{QStringLiteral("file:///batch.jpg"), QStringLiteral("batchhash")}});
        QCOMPARE(data.getOpenedImagesNameHashes().size(), 1);
        QCOMPARE(data.getOpenedImagesNameHashes().first(), QStringLiteral("userhash"));

        // Batch that includes the already-opened photo still keeps it (success path).
        controller.driveSendBatchPreserveOpenedForTest(
            {{QStringLiteral("file:///user.jpg"), QStringLiteral("userhash")},
             {QStringLiteral("file:///other.jpg"), QStringLiteral("otherhash")}});
        QCOMPARE(data.getOpenedImagesNameHashes().size(), 1);
        QCOMPARE(data.getOpenedImagesNameHashes().first(), QStringLiteral("userhash"));
    }

    void httpVocUsesLabelsPackDropsPath_gcpBodyUntouched()
    {
        const QByteArray voc = R"(<?xml version="1.0"?>
<annotation>
  <filename>photo.jpg</filename>
  <path>file:///storage/emulated/0/Pictures/Klamsy/photo.jpg</path>
  <source><database>Klamsy</database></source>
  <size><width>200</width><height>100</height></size>
  <object><name>14</name><bndbox>
    <xmin>10</xmin><ymin>10</ymin><xmax>50</xmax><ymax>50</ymax>
  </bndbox></object>
</annotation>)";
        QMap<int, QString> labels{{14, QStringLiteral("helmet")}};
        QString error;
        const auto httpBody = UploadDestination::httpAnnotationBodyFromVoc(
            voc, labels, QStringLiteral("sample-pack"), &error);
        QVERIFY2(httpBody, qPrintable(error));
        const QString httpXml = QString::fromUtf8(*httpBody);
        QVERIFY(!httpXml.contains(QStringLiteral("<path>")));
        QVERIFY(httpXml.contains(QStringLiteral("<name>helmet</name>")));
        QVERIFY(!httpXml.contains(QStringLiteral("<name>14</name>")));
        QVERIFY(httpXml.contains(QStringLiteral("<pack>sample-pack</pack>")));
        QVERIFY(httpXml.contains(QStringLiteral("<database>Klamsy</database>")));

        // GCP keeps the raw VOC body (byte-identical to populateXmlDoc output).
        UploadDestination::AnnotationSend gcpSend;
        gcpSend.annotationBody = voc;
        gcpSend.annotationFileName = QStringLiteral("photo.xml");
        gcpSend.userName = QStringLiteral("tester");
        const auto gcpReq = UploadDestination::gcpAnnotationRequestAt(
            QUrl(QStringLiteral("https://example.test/annotation")), gcpSend);
        QCOMPARE(gcpReq.body, voc);
        QVERIFY(gcpReq.body != *httpBody);
    }

    // Photos already on a stopped pack when a batch starts never get a 'start' row; do not emit
    // stopped answers for them (only for hashes that entered the start loop this batch).
    void stoppedAnswersOnlyForPhotosWithStartRow()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        QVERIFY(controller.beginSendRun({}));
        controller.driveNoteUploadFailureForTest(AiModelController::UploadStopReason::Auth,
                                                 QStringLiteral("test-pack"),
                                                 QStringLiteral("localhost"));
        QVERIFY(controller.stoppedPackIdsForTest().contains(QStringLiteral("test-pack")));

        int imageAnswers = 0;
        int annoAnswers = 0;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &, bool) { ++imageAnswers; });
        QObject::connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &, bool) { ++annoAnswers; });

        controller.driveSendPhotoListForTest(
            {{QStringLiteral("file:///tmp/stopped1.jpg"), QStringLiteral("stopped1")},
             {QStringLiteral("file:///tmp/stopped2.jpg"), QStringLiteral("stopped2")}});
        QCOMPARE(imageAnswers, 0);
        QCOMPARE(annoAnswers, 0);
        controller.endSendRun();
    }

    // sendSheetPhotoCount("newChanged") matches sendSheetPhotos("newChanged").size() (same SQL rows).
    void sendSheetPhotoCountMatchesPhotoListForNewChanged()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("SendSheetCountAgree"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        auto seedUnsent = [&](const QString &hash, const QString &name) {
            FileRecord file;
            file.fileName = name;
            file.fileHash = hash;
            file.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
            const int fileId = sql.addFile(file);
            QVERIFY(fileId > 0);
            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            QVERIFY(sql.insertSendHistoryIfAbsent(send));
        };
        seedUnsent(QStringLiteral("sheet1"), QStringLiteral("a.jpg"));
        seedUnsent(QStringLiteral("sheet2"), QStringLiteral("b.jpg"));
        seedUnsent(QStringLiteral("sheet3"), QStringLiteral("c.jpg"));

        const QVariantList photos = controller.sendSheetPhotos(QStringLiteral("newChanged"));
        QCOMPARE(controller.sendSheetPhotoCount(QStringLiteral("newChanged")), photos.size());
        QCOMPARE(photos.size(), 3);

        QVERIFY(controller.beginSendRun({}));
        controller.endSendRun();
        // Cache cleared: count still agrees after a send run.
        QCOMPARE(controller.sendSheetPhotoCount(QStringLiteral("newChanged")),
                 controller.sendSheetPhotos(QStringLiteral("newChanged")).size());

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // cannotSendReasonForSettings requires userName (no default): empty on needsAccount is
    // NeedsRegistration; a real user reaches configuration/consent instead.
    void cannotSendReasonEmptyUserNameIsNeedsRegistrationOnGcp()
    {
        UploadManager mgr;
        UploadManager::PackSettings gcpSettings;
        gcpSettings.destinationId = QString::fromLatin1(UploadDestination::gcpId);

        QCOMPARE(mgr.cannotSendReasonForSettings(gcpSettings, QString()),
                 UploadDestination::CannotSendReason::NeedsRegistration);
        QCOMPARE(mgr.cannotSendReasonForSettings(gcpSettings, QStringLiteral("user@example.com")),
                 UploadDestination::CannotSendReason::Configuration);
    }

    // registerUser / fetchUserSettings echo the caller request id so a late reply from an
    // abandoned attempt is not accepted by the next dialog.
    void registrationSignalsCarryRequestId()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);

        int createId = -1;
        QObject::connect(&data, &DataController::userCreationFinished, &data,
                         [&](bool, const QString &, const QString &, int requestId) {
                             createId = requestId;
                         });
        data.registerUser(QStringLiteral("a@b.co"), QStringLiteral("invite"),
                          QStringLiteral("a@b.co"), 42);
        QCOMPARE(createId, 42);

        int fetchId = -1;
        QObject::connect(&data, &DataController::fetchSettingsFromMainFinished, &data,
                         [&](bool, const QString &, int requestId) { fetchId = requestId; });
        data.fetchUserSettings(QStringLiteral("a@b.co"), true, 77);
        QCOMPARE(fetchId, 77);

        int syncedId = -1;
        QObject::connect(&data, &DataController::settingsSynced, &data,
                         [&](bool, const QString &, int requestId) { syncedId = requestId; });
        data.fetchUserSettings(QStringLiteral("a@b.co"), false, 88);
        QCOMPARE(syncedId, 88);
    }

    // Predicate used with each pack's destinationIdForPack (#46 / 0051).
    void gcpSendNeedsRegistrationOnlyForGcpWithoutUser()
    {
        const QString gcp = QString::fromLatin1(UploadDestination::gcpId);
        const QString http = QString::fromLatin1(UploadDestination::httpId);
        const QString rf = QString::fromLatin1(UploadDestination::roboflowDatasetId);
        const QString none = QString::fromLatin1(UploadDestination::noneId);

        QVERIFY(UploadDestination::gcpSendNeedsRegistration(gcp, QString()));
        QVERIFY(UploadDestination::gcpSendNeedsRegistration(gcp, QStringLiteral("   ")));
        QVERIFY(!UploadDestination::gcpSendNeedsRegistration(gcp, QStringLiteral("user@example.com")));

        QVERIFY(!UploadDestination::gcpSendNeedsRegistration(http, QString()));
        QVERIFY(!UploadDestination::gcpSendNeedsRegistration(rf, QString()));
        QVERIFY(!UploadDestination::gcpSendNeedsRegistration(none, QString()));
        // Empty destinationId matches restrictsUploadToBundledPack (legacy unset = GCP-like).
        QVERIFY(UploadDestination::gcpSendNeedsRegistration(QString(), QString()));
        QCOMPARE(UploadDestination::restrictsUploadToBundledPack(QString()),
                 UploadDestination::gcpSendNeedsRegistration(QString(), QString()));
    }

    void needsAccountTrueOnlyForGcpDestination()
    {
        auto gcp = UploadDestination::create(QString::fromLatin1(UploadDestination::gcpId));
        auto http = UploadDestination::create(QString::fromLatin1(UploadDestination::httpId));
        auto none = UploadDestination::create(QString::fromLatin1(UploadDestination::noneId));
        QVERIFY(gcp);
        QVERIFY(http);
        QVERIFY(none);
        QVERIFY(gcp->needsAccount());
        QVERIFY(!http->needsAccount());
        QVERIFY(!none->needsAccount());
    }

    void gcpFileRequestRefusesEmptyUserName()
    {
        UploadDestination::FileSend send;
        send.imageBody = QByteArrayLiteral("abc");
        send.fileName = QStringLiteral("a.jpg");
        send.userName = QString();
        QString error;
        QVERIFY(!UploadDestination::gcpFileRequest(send, &error));
        QVERIFY(!error.isEmpty());

        UploadDestination::AnnotationSend ann;
        ann.annotationBody = QByteArrayLiteral("<a/>");
        ann.annotationFileName = QStringLiteral("a.xml");
        ann.userName = QStringLiteral("   ");
        error.clear();
        QVERIFY(!UploadDestination::gcpAnnotationRequest(ann, &error));
        QVERIFY(!error.isEmpty());
    }

    void destinationIdentityDedupsKindAndTarget()
    {
        using namespace UploadDestination;
        QCOMPARE(destinationIdentity(QString::fromLatin1(gcpId), QString()),
                 QString::fromLatin1(gcpId));
        // Roboflow identity includes split + key fingerprint; HTTP includes anno URL, body, key fp.
        QCOMPARE(destinationIdentity(QString::fromLatin1(roboflowDatasetId), QStringLiteral("WBirds"),
                                     QStringLiteral("train"), QString(), QStringLiteral("key-a")),
                 QStringLiteral("roboflow-dataset|wbirds|train|")
                     + apiKeyFingerprint(QStringLiteral("key-a")));
        QCOMPARE(destinationIdentity(QString::fromLatin1(httpId),
                                     QStringLiteral("http://localhost:8099/photo"),
                                     QStringLiteral("http://localhost:8099/anno"),
                                     QStringLiteral("jpeg"), QStringLiteral("k-http")),
                 QStringLiteral("http|http://localhost:8099/photo|http://localhost:8099/anno|jpeg|")
                     + apiKeyFingerprint(QStringLiteral("k-http")));
        // Same host, different URL path → different identity.
        QVERIFY(destinationIdentity(QString::fromLatin1(httpId),
                                    QStringLiteral("http://localhost:8099/a"),
                                    QStringLiteral("http://localhost:8099/anno"),
                                    QStringLiteral("jpeg"), QStringLiteral("k"))
                != destinationIdentity(QString::fromLatin1(httpId),
                                       QStringLiteral("http://localhost:8099/b"),
                                       QStringLiteral("http://localhost:8099/anno"),
                                       QStringLiteral("jpeg"), QStringLiteral("k")));
        // Same dataset, different key → different identity.
        QVERIFY(destinationIdentity(QString::fromLatin1(roboflowDatasetId), QStringLiteral("wbirds"),
                                    QStringLiteral("train"), QString(), QStringLiteral("key-a"))
                != destinationIdentity(QString::fromLatin1(roboflowDatasetId),
                                       QStringLiteral("wbirds"), QStringLiteral("train"), QString(),
                                       QStringLiteral("key-b")));
    }

    // Same Roboflow dataset with different API keys (or splits) stays as two dropdown entries;
    // identical settings collapse to one. Detail line names the split.
    void destinationChoicesKeepSameDatasetDifferentKeyOrSplit()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestKeySplitDedup"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks(
            {QStringLiteral("pack-a"), QStringLiteral("pack-b"), QStringLiteral("pack-c")});
        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-a"));
        mgr.setRoboflowSplit(QStringLiteral("train"));
        mgr.setPhotoSize(QStringLiteral("original"));

        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-b")); // different key
        mgr.setRoboflowSplit(QStringLiteral("train"));
        mgr.setPhotoSize(QStringLiteral("original"));

        mgr.setEditingPackId(QStringLiteral("pack-c"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-a")); // same as pack-a
        mgr.setRoboflowSplit(QStringLiteral("train"));
        mgr.setPhotoSize(QStringLiteral("original"));

        const QVariantMap names{{QStringLiteral("pack-a"), QStringLiteral("Pack A")},
                                {QStringLiteral("pack-b"), QStringLiteral("Pack B")},
                                {QStringLiteral("pack-c"), QStringLiteral("Pack C")}};
        const QStringList installed{QStringLiteral("pack-a"), QStringLiteral("pack-b"),
                                    QStringLiteral("pack-c")};

        const QVariantList forA =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 2, installed, names);
        QCOMPARE(forA.size(), 2); // own + pack-b (pack-c identical → collapsed)
        QCOMPARE(forA[0].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("pack-a"));
        QCOMPARE(forA[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));
        QCOMPARE(forA[1].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("pack-b"));
        QCOMPARE(forA[1].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        // Different split alone also keeps a second entry.
        mgr.setEditingPackId(QStringLiteral("pack-c"));
        mgr.setRoboflowSplit(QStringLiteral("test"));
        const QVariantList forASplit =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 2, installed, names);
        QCOMPARE(forASplit.size(), 3);
        QCOMPARE(forASplit[2].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("pack-c"));
        QCOMPARE(forASplit[2].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        // HTTP: same photo URL, different key → two entries; same key+body+anno → one.
        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpBody(QStringLiteral("jpeg"));
        mgr.setHttpApiKey(QStringLiteral("http-a"));
        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpBody(QStringLiteral("jpeg"));
        mgr.setHttpApiKey(QStringLiteral("http-b"));
        mgr.setEditingPackId(QStringLiteral("pack-c"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpBody(QStringLiteral("jpeg"));
        mgr.setHttpApiKey(QStringLiteral("http-a"));
        const QVariantList forHttp =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 1, installed, names);
        QCOMPARE(forHttp.size(), 2);

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    void buildSendDestinationChoicesOwnFirstThenOthersDeduped()
    {
        using namespace UploadDestination;
        DestinationChoice httpOwn;
        httpOwn.ownerPackId = QStringLiteral("server");
        httpOwn.destinationId = QString::fromLatin1(httpId);
        httpOwn.label = QStringLiteral("Own server: localhost");
        httpOwn.identity = destinationIdentity(httpOwn.destinationId,
                                               QStringLiteral("http://localhost:8099/photo"));
        DestinationChoice rfDup;
        rfDup.ownerPackId = QStringLiteral("birds-b");
        rfDup.destinationId = QString::fromLatin1(roboflowDatasetId);
        rfDup.label = QStringLiteral("Roboflow: wbirds");
        rfDup.identity = destinationIdentity(rfDup.destinationId, QStringLiteral("wbirds"));
        DestinationChoice rfOther;
        rfOther.ownerPackId = QStringLiteral("robo");
        rfOther.destinationId = QString::fromLatin1(roboflowDatasetId);
        rfOther.label = QStringLiteral("Roboflow: model-robo");
        rfOther.identity = destinationIdentity(rfOther.destinationId, QStringLiteral("model-robo"));

        const auto forBirds = buildSendDestinationChoices(
            QStringLiteral("birds"), 3, true, QString::fromLatin1(roboflowDatasetId),
            QStringLiteral("Roboflow: wbirds"),
            destinationIdentity(QString::fromLatin1(roboflowDatasetId), QStringLiteral("wbirds")),
            {httpOwn, rfDup, rfOther});
        QCOMPARE(forBirds.size(), 3); // own wbirds, http, model-robo (dup wbirds dropped)
        QCOMPARE(forBirds[0].ownerPackId, QStringLiteral("birds"));
        QCOMPARE(forBirds[0].shortText, QStringLiteral("Roboflow: wbirds"));
        QCOMPARE(forBirds[1].ownerPackId, QStringLiteral("server"));
        QCOMPARE(forBirds[2].ownerPackId, QStringLiteral("robo"));

        const auto forCoco = buildSendDestinationChoices(
            QStringLiteral("coco"), 2, false, QString::fromLatin1(noneId),
            QStringLiteral("not set up"), QString(), {httpOwn, rfOther});
        QCOMPARE(forCoco.size(), 3);
        QCOMPARE(forCoco[0].ownerPackId, QString());
        QCOMPARE(forCoco[0].shortText, QStringLiteral("None"));
        QCOMPARE(forCoco[1].ownerPackId, QStringLiteral("server"));
        QCOMPARE(forCoco[2].ownerPackId, QStringLiteral("robo"));
    }

    // Dropdown lists destination labels only (no "as in …" / size suffix).
    void destinationChoicesNameOtherPackInText()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestChoiceSuffix"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("model-robo"), QStringLiteral("coco")});
        mgr.setEditingPackId(QStringLiteral("model-robo"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-robo"));

        const QVariantList photos{
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("a.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("aaa")},
                        {QStringLiteral("packId"), QStringLiteral("coco")}},
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("b.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("bbb")},
                        {QStringLiteral("packId"), QStringLiteral("model-robo")}},
        };
        const QVariantMap names{{QStringLiteral("model-robo"), QStringLiteral("Model robo")},
                                {QStringLiteral("coco"), QStringLiteral("COCO")}};
        const QStringList installed{QStringLiteral("model-robo"), QStringLiteral("coco")};
        const QVariantList rows =
            mgr.packSendRowsFromPhotos(photos, names, QStringLiteral("model-robo"), installed);
        QCOMPARE(rows.size(), 2);

        QString cocoOtherText;
        QString roboOwnText;
        for (const QVariant &rowVar : rows) {
            const QVariantMap row = rowVar.toMap();
            const QVariantList choices = row.value(QStringLiteral("destinationChoices")).toList();
            if (row.value(QStringLiteral("packId")).toString() == QLatin1String("coco")) {
                QCOMPARE(choices.size(), 2);
                QCOMPARE(choices[0].toMap().value(QStringLiteral("shortText")).toString(),
                         QStringLiteral("None"));
                cocoOtherText = choices[1].toMap().value(QStringLiteral("shortText")).toString();
            }
            if (row.value(QStringLiteral("packId")).toString() == QLatin1String("model-robo")) {
                roboOwnText = choices[0].toMap().value(QStringLiteral("shortText")).toString();
            }
        }
        QCOMPARE(cocoOtherText, QStringLiteral("Roboflow: wbirds"));
        QCOMPARE(roboOwnText, QStringLiteral("Roboflow: wbirds"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // GCP (restrictsUploadToBundledPack) is offered only for the bundled pack; other packs skip it.
    void buildSendDestinationChoicesExcludesGcpForNonBundledPack()
    {
        using namespace UploadDestination;
        DestinationChoice gcp;
        gcp.ownerPackId = QStringLiteral("builtin");
        gcp.ownerPackName = QStringLiteral("Sample pack");
        gcp.destinationId = QString::fromLatin1(gcpId);
        gcp.label = QStringLiteral("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::appName()));
        gcp.identity = destinationIdentity(gcp.destinationId, QString());
        DestinationChoice rf;
        rf.ownerPackId = QStringLiteral("robo");
        rf.ownerPackName = QStringLiteral("Model robo");
        rf.destinationId = QString::fromLatin1(roboflowDatasetId);
        rf.label = QStringLiteral("Roboflow: model-robo");
        rf.identity = destinationIdentity(rf.destinationId, QStringLiteral("model-robo"));

        const auto forCoco = buildSendDestinationChoices(
            QStringLiteral("coco"), 4, false, QString::fromLatin1(noneId),
            QStringLiteral("not set up"), QString(), {gcp, rf}, QStringLiteral("builtin"));
        QCOMPARE(forCoco.size(), 2); // None + Roboflow; GCP excluded
        QCOMPARE(forCoco[1].destinationId, QString::fromLatin1(roboflowDatasetId));
        QCOMPARE(forCoco[1].shortText, QStringLiteral("Roboflow: model-robo"));
        for (const DestinationChoice &c : forCoco)
            QVERIFY(c.destinationId != QString::fromLatin1(gcpId));

        const auto forBuiltin = buildSendDestinationChoices(
            QStringLiteral("builtin"), 9, true, QString::fromLatin1(gcpId),
            QStringLiteral("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::appName())),
            destinationIdentity(QString::fromLatin1(gcpId), QString()), {rf},
            QStringLiteral("builtin"));
        QCOMPARE(forBuiltin.size(), 2); // own GCP kept + Roboflow
        QCOMPARE(forBuiltin[0].destinationId, QString::fromLatin1(gcpId));
        QCOMPARE(forBuiltin[0].shortText, QStringLiteral("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::appName())));
        QCOMPARE(forBuiltin[1].destinationId, QString::fromLatin1(roboflowDatasetId));
        QCOMPARE(forBuiltin[1].shortText, QStringLiteral("Roboflow: model-robo"));
    }

    // Destination dropdown text is the label only — size/quality live on the row controls.
    void destinationChoicesAppendPhotoSizeSuffix()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestSizeSuffix"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("model-robo"), QStringLiteral("coco")});
        mgr.setEditingPackId(QStringLiteral("model-robo"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-robo"));
        mgr.setPhotoSize(QStringLiteral("1024"));

        const QVariantMap names{{QStringLiteral("model-robo"), QStringLiteral("Model robo")},
                                {QStringLiteral("coco"), QStringLiteral("COCO")}};
        const QStringList installed{QStringLiteral("model-robo"), QStringLiteral("coco")};
        const QVariantList cocoChoices = mgr.destinationChoicesForPack(
            QStringLiteral("coco"), 9, installed, names);
        QCOMPARE(cocoChoices.size(), 2);
        QCOMPARE(cocoChoices[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("None"));
        QCOMPARE(cocoChoices[1].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        const QVariantList roboChoices = mgr.destinationChoicesForPack(
            QStringLiteral("model-robo"), 3, installed, names);
        QCOMPARE(roboChoices[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        mgr.setPhotoSize(QStringLiteral("original"));
        const QVariantList roboOriginal = mgr.destinationChoicesForPack(
            QStringLiteral("model-robo"), 3, installed, names);
        QCOMPARE(roboOriginal[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Same destination with different quality still collapses; shortText has no % or size.
    void destinationChoicesOmitQualityWhenOriginal()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestOriginalQuality"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("pack-a"), QStringLiteral("pack-b")});
        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("same-key"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(90);

        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("same-key"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(55);

        const QVariantMap names{{QStringLiteral("pack-a"), QStringLiteral("Pack A")},
                                {QStringLiteral("pack-b"), QStringLiteral("Pack B")}};
        const QStringList installed{QStringLiteral("pack-a"), QStringLiteral("pack-b")};

        const QVariantList forA =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 2, installed, names);
        QCOMPARE(forA.size(), 1);
        QCOMPARE(forA[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));
        QVERIFY(!forA[0].toMap().value(QStringLiteral("shortText")).toString().contains(
            QLatin1Char('%')));

        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(90);
        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(55);
        const QVariantList resized =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 2, installed, names);
        QCOMPARE(resized.size(), 1);
        QCOMPARE(resized[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Same destination (host/key) with different pack photo sizes collapses to one dropdown entry.
    // Size and quality are row controls, not destination variants.
    void destinationChoicesOneEntryPerDestinationIgnoresSize()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestSizeDedup"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks(
            {QStringLiteral("pack-a"), QStringLiteral("pack-b"), QStringLiteral("pack-c")});
        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("same-key"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(90);

        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("same-key"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(55);

        mgr.setEditingPackId(QStringLiteral("pack-c"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("same-key"));
        mgr.setPhotoSize(QStringLiteral("2048"));
        mgr.setImageQuality(70);

        const QVariantMap names{{QStringLiteral("pack-a"), QStringLiteral("Pack A")},
                                {QStringLiteral("pack-b"), QStringLiteral("Pack B")},
                                {QStringLiteral("pack-c"), QStringLiteral("Pack C")}};
        const QStringList installed{QStringLiteral("pack-a"), QStringLiteral("pack-b"),
                                    QStringLiteral("pack-c")};

        const QVariantList forA =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 2, installed, names);
        QCOMPARE(forA.size(), 1);
        QCOMPARE(forA[0].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("pack-a"));
        QCOMPARE(forA[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));
        QVERIFY(!forA[0].toMap().value(QStringLiteral("shortText")).toString().contains(
            QStringLiteral("settings from")));
        QVERIFY(!forA[0].toMap().value(QStringLiteral("detailText")).toString().contains(
            QStringLiteral("settings from")));

        // Different API key is a different destination and stays a second entry.
        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setRoboflowApiKey(QStringLiteral("other-key"));
        const QVariantList forAKeys =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 2, installed, names);
        QCOMPARE(forAKeys.size(), 2);
        QCOMPARE(forAKeys[1].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("pack-b"));
        QCOMPARE(forAKeys[1].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Pack send rows carry the source pack's photo size / quality as defaults for the sheet.
    void packSendRowDefaultsSizeQualityFromSourcePack()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestRowDefaults"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("pack-a"), QStringLiteral("pack-b")});
        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-a"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(80);

        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-a"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(100);

        const QVariantList photos{
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("a.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("aaa")},
                        {QStringLiteral("packId"), QStringLiteral("pack-a")}},
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("b.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("bbb")},
                        {QStringLiteral("packId"), QStringLiteral("pack-b")}},
        };
        const QVariantMap names{{QStringLiteral("pack-a"), QStringLiteral("Pack A")},
                                {QStringLiteral("pack-b"), QStringLiteral("Pack B")}};
        const QStringList installed{QStringLiteral("pack-a"), QStringLiteral("pack-b")};
        const QVariantList rows =
            mgr.packSendRowsFromPhotos(photos, names, QStringLiteral("pack-a"), installed);
        QCOMPARE(rows.size(), 2);

        QVariantMap rowA;
        QVariantMap rowB;
        for (const QVariant &rowVar : rows) {
            const QVariantMap row = rowVar.toMap();
            if (row.value(QStringLiteral("packId")).toString() == QLatin1String("pack-a"))
                rowA = row;
            if (row.value(QStringLiteral("packId")).toString() == QLatin1String("pack-b"))
                rowB = row;
        }
        QCOMPARE(rowA.value(QStringLiteral("defaultPhotoSize")).toString(),
                 QStringLiteral("1024"));
        QCOMPARE(rowA.value(QStringLiteral("defaultImageQuality")).toInt(), 80);
        QCOMPARE(rowB.value(QStringLiteral("defaultPhotoSize")).toString(),
                 QStringLiteral("original"));
        QCOMPARE(rowB.value(QStringLiteral("defaultImageQuality")).toInt(), 100);
        // One destination entry even though packs differ in size/quality.
        QCOMPARE(rowA.value(QStringLiteral("destinationChoices")).toList().size(), 1);
        QCOMPARE(rowB.value(QStringLiteral("destinationChoices")).toList().size(), 1);

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Freezing a different size/quality on the sheet must not rewrite pack Settings.
    void sheetSizeQualityDoesNotEditPackSettings()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestSheetSizeNoEdit"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(70);
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        const QVariantMap sheetChoice{
            {QStringLiteral("ownerPackId"), QStringLiteral("test-pack")},
            {QStringLiteral("photoSize"), QStringLiteral("2048")},
            {QStringLiteral("imageQuality"), 55}};
        QVERIFY(controller.beginSendRun(
            QVariantMap{{QStringLiteral("test-pack"), sheetChoice}}));
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/sheet-size.jpg"),
                                                   QStringLiteral("sheetszhash"), false);
        QVERIFY(controller.sendPlanHasHashForTest(QStringLiteral("sheetszhash")));
        QCOMPARE(controller.sendPlanPhotoSizeForTest(QStringLiteral("sheetszhash")),
                 QStringLiteral("2048"));
        QCOMPARE(mgr.photoSizeForPack(QStringLiteral("test-pack")), QStringLiteral("1024"));
        QCOMPARE(mgr.imageQualityForPack(QStringLiteral("test-pack")), 70);

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // PhotoSendPlan freezes destination/key/split: Settings changes before the reply must not
    // switch parsing or the annotation POST away from the snapshotted Roboflow destination.
    void sendPlanKeepsRoboflowAfterSettingsChangeToHttp()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadSendPlanRoboflow"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-original"));
        mgr.setRoboflowSplit(QStringLiteral("valid"));
        mgr.setPhotoSize(QStringLiteral("original"));
        QSettings().setValue(QStringLiteral("upload/allowed/api.roboflow.com"), true);
        controller.setUploadManager(&mgr);

        QVERIFY(controller.beginSendRun({}));
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/plan-rf.jpg"),
                                                   QStringLiteral("planrfhash"), false);
        QVERIFY(controller.sendPlanHasHashForTest(QStringLiteral("planrfhash")));
        QCOMPARE(controller.sendPlanDestinationIdForTest(QStringLiteral("planrfhash")),
                 QStringLiteral("roboflow-dataset"));
        QVERIFY(controller.sendPlanRoboflowApiKeyEqualsForTest(QStringLiteral("planrfhash"),
                                                   QStringLiteral("key-original")));
        QCOMPARE(controller.sendPlanRoboflowSplitForTest(QStringLiteral("planrfhash")),
                 QStringLiteral("valid"));

        // Settings change mid-flight: pack A now looks like HTTP.
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-http"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("test-pack")),
                 QStringLiteral("http"));

        data.setImagesPredictionsByFileNameHash(
            QStringLiteral("planrfhash"),
            {QVariantMap{{QStringLiteral("class"), 1},
                         {QStringLiteral("x"), 10},
                         {QStringLiteral("y"), 10},
                         {QStringLiteral("width"), 20},
                         {QStringLiteral("height"), 20}}});

        controller.clearCapturedUploadRequestsForTest();
        const QByteArray body = QByteArrayLiteral("{\"id\":\"rf-img-1\",\"success\":true}");
        controller.driveImageUploadReplyForTest(QStringLiteral("planrfhash"), false,
                                                QNetworkReply::NoError, 200, body);

        QCOMPARE(controller.sendPlanDestinationIdForTest(QStringLiteral("planrfhash")),
                 QStringLiteral("roboflow-dataset"));
        QVERIFY(controller.sendPlanRoboflowApiKeyEqualsForTest(QStringLiteral("planrfhash"),
                                                   QStringLiteral("key-original")));
        QCOMPARE(controller.sendPlanRoboflowSplitForTest(QStringLiteral("planrfhash")),
                 QStringLiteral("valid"));
        const auto captured = controller.capturedUploadRequestsForTest();
        QVERIFY2(!captured.isEmpty(), "expected annotation POST from Roboflow plan");
        const QString url = captured.last().url.toString();
        QVERIFY2(url.contains(QStringLiteral("roboflow")), qPrintable(url));
        QVERIFY2(url.contains(QStringLiteral("annotate")), qPrintable(url));
        QVERIFY2(!url.contains(QStringLiteral("localhost")), qPrintable(url));
        bool sawOriginalKey = false;
        for (const auto &header : captured.last().headers) {
            if (header.second.contains(QByteArrayLiteral("key-original")))
                sawOriginalKey = true;
        }
        QVERIFY2(sawOriginalKey, "annotation Authorization must use the snapshotted Roboflow key");
        // Boxes already at Roboflow are never replaced without being asked to
        QVERIFY2(!url.contains(QStringLiteral("overwrite")), qPrintable(url));

        SendHistoryRecord history;
        history.fileHash = QStringLiteral("planrfhash");
        QVERIFY(sql.insertOrUpdateSendHistoryRecord(history));
        const auto answer = [&](int status, const QByteArray &reply) {
            controller.driveAnnotationUploadReplyForTest(
                QStringLiteral("planrfhash"), false,
                status == 200 ? QNetworkReply::NoError : QNetworkReply::ContentConflictError, status,
                reply);
            return sql.selectSendHistoryRecordByFileHash(QStringLiteral("planrfhash"));
        };
        const auto kept = answer(409, QByteArrayLiteral(
            "{\"error\":{\"message\":\"This image was already annotated.\"}}"));
        QVERIFY(kept.has_value());
        QCOMPARE(kept->sendAnnotationStatus, sendStatus::succeeded);
        QVERIFY2(kept->sendAnnotationComment.startsWith(QStringLiteral("Already there")),
                 qPrintable(kept->sendAnnotationComment));
        // Any other conflict is not known to mean the boxes are there
        const auto other = answer(409, QByteArrayLiteral("{\"error\":{\"message\":\"busy\"}}"));
        QVERIFY(other.has_value());
        QCOMPARE(other->sendAnnotationStatus, sendStatus::failed);

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Close (endSendRun) before a pending Roboflow-override reply finishes: the captured plan
    // must still parse as Roboflow and POST the annotation with the override key.
    void planSurvivesEndSendRunForPendingRoboflowOverrideReply()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadPlanSurvivesEndSendRun"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack"), QStringLiteral("owner-pack")});
        mgr.setEditingPackId(QStringLiteral("owner-pack"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-override"));
        mgr.setRoboflowSplit(QStringLiteral("valid"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("none"));
        QSettings().setValue(QStringLiteral("upload/allowed/api.roboflow.com"), true);
        controller.setUploadManager(&mgr);

        QTemporaryFile photo;
        QVERIFY(photo.open());
        photo.write(tinyJpeg());
        photo.flush();
        const QString photoPath = photo.fileName();

        data.setImagesPredictionsByFileNameHash(
            QStringLiteral("freezehash"),
            {QVariantMap{{QStringLiteral("class"), 1},
                         {QStringLiteral("x"), 10},
                         {QStringLiteral("y"), 10},
                         {QStringLiteral("width"), 20},
                         {QStringLiteral("height"), 20}}});

        QVERIFY(controller.beginSendRun(
            QVariantMap{{QStringLiteral("test-pack"), QStringLiteral("owner-pack")}}));
        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photoPath).toString(),
                                                   QStringLiteral("freezehash"), false);
        QCOMPARE(controller.pendingUploads.size(), 1);
        QVERIFY(!controller.pendingUploads.first().isNull());
        QCOMPARE(controller.postedUploads.size(), 1);
        QVERIFY2(controller.postedUploads.first().url.toString().contains(
                     QStringLiteral("roboflow")),
                 qPrintable(controller.postedUploads.first().url.toString()));

        // Close ends the run and clears plans / override map before the reply arrives.
        controller.endSendRun();
        QVERIFY(!controller.sendPlanHasHashForTest(QStringLiteral("freezehash")));
        QVERIFY(controller.destinationOwnerByPackIdForTest().isEmpty());

        // Owner pack (and annotation pack) now look like HTTP — a rebuild would follow that.
        mgr.setEditingPackId(QStringLiteral("owner-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-http"));
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-http"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);

        controller.pendingUploads.first()->finishWith(
            QNetworkReply::NoError, 200,
            QByteArrayLiteral("{\"id\":\"rf-img-freeze\",\"success\":true}"));
        QCoreApplication::processEvents();

        QCOMPARE(controller.postedUploads.size(), 2);
        const QString annoUrl = controller.postedUploads.last().url.toString();
        QVERIFY2(annoUrl.contains(QStringLiteral("roboflow")), qPrintable(annoUrl));
        QVERIFY2(annoUrl.contains(QStringLiteral("annotate")), qPrintable(annoUrl));
        QVERIFY2(!annoUrl.contains(QStringLiteral("localhost")), qPrintable(annoUrl));
        bool sawOverrideKey = false;
        for (const auto &header : controller.postedUploads.last().headers) {
            if (header.second.contains(QByteArrayLiteral("key-override")))
                sawOverrideKey = true;
        }
        QVERIFY2(sawOverrideKey, "annotation must use the frozen Roboflow override key");

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // A run without a choice of destinations must not keep the previous one or its stopped packs.
    void aNewRunClearsOverrideAndStoppedPacksOfThePriorOne()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        QVERIFY(controller.beginSendRun(
            QVariantMap{{QStringLiteral("pack-a"), QStringLiteral("pack-b")}}));
        QVERIFY(controller.sendRunActive());
        QCOMPARE(controller.destinationOwnerByPackIdForTest().value(QStringLiteral("pack-a")).toString(),
                 QStringLiteral("pack-b"));
        controller.drivePerPackFatalStopForTest(QStringLiteral("pack-b"),
                                                {QStringLiteral("pack-a"), QStringLiteral("pack-b")});
        QVERIFY(controller.stoppedPackIdsForTest().contains(QStringLiteral("pack-b")));
        controller.endSendRun();
        QVERIFY(!controller.sendRunActive());

        // Empty override, fresh stopped set.
        QVERIFY(controller.beginSendRun({}));
        QVERIFY(controller.destinationOwnerByPackIdForTest().isEmpty());
        QVERIFY(controller.stoppedPackIdsForTest().isEmpty());
        controller.endSendRun();
    }

    // GCP image HostNotFoundError must stop that destination; later photos stay unsent.
    void gcpImageHostNotFoundStopsRemainingPhotos()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadGcpHostNotFound"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("gcp"));
        controller.setUploadManager(&mgr);

        auto seed = [&](const QString &hash, const QString &name) {
            FileRecord file;
            file.fileName = name;
            file.fileHash = hash;
            file.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
            const int fileId = sql.addFile(file);
            QVERIFY(fileId > 0);
            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            QVERIFY(sql.insertSendHistoryIfAbsent(send));
        };
        seed(QStringLiteral("gcphash1"), QStringLiteral("a.jpg"));
        seed(QStringLiteral("gcphash2"), QStringLiteral("b.jpg"));

        QVERIFY(controller.beginSendRun({}));
        QString stopMsg;
        QObject::connect(&controller, &AiModelController::sendRunFatalStopped, &controller,
                         [&](const QString &m) { stopMsg = m; });

        controller.driveImageUploadReplyForTest(
            QStringLiteral("gcphash1"), false, QNetworkReply::HostNotFoundError, 0, {},
            QStringLiteral("Host not found"));
        QVERIFY(controller.stoppedPackIdsForTest().contains(QStringLiteral("test-pack")));
        QVERIFY(!stopMsg.isEmpty());

        const int capturedBefore = controller.capturedUploadRequestsForTest().size();
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/gcp-b.jpg"),
                                                   QStringLiteral("gcphash2"), false);
        QCOMPARE(controller.capturedUploadRequestsForTest().size(), capturedBefore);

        const auto second = sql.selectSendHistoryRecordByFileHash(QStringLiteral("gcphash2"));
        QVERIFY(second.has_value());
        // Untouched seed row: no send date/comment written (NULL status reads as 0 via toInt).
        QVERIFY(!second->sendFileDate.isValid());
        QCOMPARE(second->sendFileComment, QString());

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // GCP HTTP 409 with the real file.py duplicate body is success (duplicate branch), not a
    // classify-before-parse failure. Annotation 409 "already exists" is success; other 4xx keep
    // the server's message from the body.
    void gcp409DuplicateImageAndExistingAnnotationSucceed()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadGcp409"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("gcp"));
        controller.setUploadManager(&mgr);

        auto seed = [&](const QString &hash, const QString &name) {
            FileRecord file;
            file.fileName = name;
            file.fileHash = hash;
            file.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
            const int fileId = sql.addFile(file);
            QVERIFY(fileId > 0);
            SendHistoryRecord send;
            send.fileID = fileId;
            send.fileHash = hash;
            QVERIFY(sql.insertSendHistoryIfAbsent(send));
        };
        seed(QStringLiteral("dupimghash"), QStringLiteral("dup.jpg"));
        seed(QStringLiteral("dupannohash"), QStringLiteral("anno.jpg"));
        seed(QStringLiteral("bad4xxhash"), QStringLiteral("bad.jpg"));

        QVERIFY(controller.beginSendRun({}));

        // Real gcp/file.py 409 body for a duplicate photo.
        const QByteArray dupImageBody = QByteArrayLiteral(
            "{\"status\":\"Warning\",\"type\":\"ImageAlreadyExists\","
            "\"duplicate_duplicate\":\"1\","
            "\"message\":\"File with the same hash already exists\","
            "\"file_hash\":\"dupimgha\"}");
        bool imageOk = false;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &hash, bool success) {
                             if (hash == QLatin1String("dupimghash"))
                                 imageOk = success;
                         });
        controller.driveImageUploadReplyForTest(
            QStringLiteral("dupimghash"), false, QNetworkReply::ContentConflictError, UploadDestination::httpConflict,
            dupImageBody, QStringLiteral("Error transferring ... - server replied: Conflict"));
        QVERIFY2(imageOk, "409 duplicate_duplicate must count as image success");
        const auto dupImage = sql.selectSendHistoryRecordByFileHash(QStringLiteral("dupimghash"));
        QVERIFY(dupImage.has_value());
        QCOMPARE(dupImage->sendFileStatus, sendStatus::succeeded);
        QCOMPARE(dupImage->sendFileComment, QStringLiteral("Duplicate image"));

        // Real gcp/annotation.py 409 body for an existing annotation.
        SendHistoryRecord annoSeed;
        annoSeed.fileHash = QStringLiteral("dupannohash");
        annoSeed.sendFileStatus = sendStatus::succeeded;
        annoSeed.sendFileComment = QStringLiteral("Image sent successfully");
        QVERIFY(sql.insertOrUpdateSendHistoryRecord(annoSeed));
        const QByteArray dupAnnoBody = QByteArrayLiteral(
            "{\"status\":\"Error\","
            "\"message\":\"Annotation with the same hash already exists\","
            "\"file_hash\":\"dupannoha\"}");
        bool annoOk = false;
        QObject::connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                         [&](const QVariantMap &, const QString &hash, bool success) {
                             if (hash == QLatin1String("dupannohash"))
                                 annoOk = success;
                         });
        controller.driveAnnotationUploadReplyForTest(
            QStringLiteral("dupannohash"), false, QNetworkReply::ContentConflictError, UploadDestination::httpConflict,
            dupAnnoBody, QStringLiteral("Error transferring ... - server replied: Conflict"));
        QVERIFY2(annoOk, "409 existing annotation must count as annotation success");
        const auto dupAnno = sql.selectSendHistoryRecordByFileHash(QStringLiteral("dupannohash"));
        QVERIFY(dupAnno.has_value());
        QCOMPARE(dupAnno->sendAnnotationStatus, sendStatus::succeeded);

        // Other 4xx with a body: keep the server's message (not only the Qt error string).
        const QByteArray badBody = QByteArrayLiteral(
            "{\"status\":\"Error\",\"message\":\"quota exceeded for project\"}");
        QString badMessage;
        QObject::connect(&controller, &AiModelController::sendImageToSaveAnswerReady, &controller,
                         [&](const QVariantMap &answer, const QString &hash, bool success) {
                             if (hash == QLatin1String("bad4xxhash")) {
                                 QVERIFY(!success);
                                 badMessage = answer.value(QStringLiteral("message")).toString();
                             }
                         });
        controller.driveImageUploadReplyForTest(
            QStringLiteral("bad4xxhash"), false, QNetworkReply::UnknownContentError, 400, badBody,
            QStringLiteral("Error transferring ... - server replied: Bad Request"));
        // 400 is not auth-fatal (401/403); body message must surface.
        QCOMPARE(badMessage, QStringLiteral("quota exceeded for project"));

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // GCP annotation network error must record failed (status-based queue retries), not succeeded.
    void gcpAnnotationNetworkErrorRecordsFailed()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadGcpAnnoNetErr"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("gcp"));
        controller.setUploadManager(&mgr);

        FileRecord file;
        file.fileName = QStringLiteral("anno.jpg");
        file.fileHash = QStringLiteral("gcpannohash");
        file.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(file);
        QVERIFY(fileId > 0);
        SendHistoryRecord send;
        send.fileID = fileId;
        send.fileHash = QStringLiteral("gcpannohash");
        send.sendFileStatus = sendStatus::succeeded;
        send.sendFileComment = QStringLiteral("Image sent successfully");
        QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));

        QVERIFY(controller.beginSendRun({}));
        controller.driveAnnotationUploadReplyForTest(
            QStringLiteral("gcpannohash"), false, QNetworkReply::HostNotFoundError, 0, {},
            QStringLiteral("Host not found"));

        const auto after = sql.selectSendHistoryRecordByFileHash(QStringLiteral("gcpannohash"));
        QVERIFY(after.has_value());
        QCOMPARE(after->sendAnnotationStatus, sendStatus::failed);
        QVERIFY(!after->sendAnnotationComment.isEmpty());

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // A class the server does not know: neither the photo nor its boxes leave, and the row says why.
    void gcpRefusesAPhotoWithAClassTheServerDoesNotKnow()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadGcpOwnClass"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("gcp"));
        controller.setUploadManager(&mgr);

        const QString hash = QStringLiteral("gcpownclasshash");
        FileRecord file;
        file.fileName = QStringLiteral("own.jpg");
        file.fileHash = hash;
        file.updateDate = QDateTime(QDate(2026, 12, 24), QTime(12, 0));
        SendHistoryRecord send;
        send.fileID = sql.addFile(file);
        send.fileHash = hash;
        QVERIFY(sql.insertOrUpdateSendHistoryRecord(send));
        data.setImagesPredictionsByFileNameHash(hash, {QVariantMap{{QStringLiteral("class"), 91}}});

        QStringList reasons;
        QObject::connect(&controller, &AiModelController::sendAnnotationToSaveAnswerReady, &controller,
                         [&](const QVariantMap &answer, const QString &, bool ok) {
                             if (!ok)
                                 reasons << answer.value(QStringLiteral("message")).toString();
                         });

        QVERIFY(controller.beginSendRun({}));
        controller.driveSendImageToGoogleCloudForTest(QByteArrayLiteral("aGk="), hash);
        controller.driveSendBoxesToGoogleCloudForTest(hash);
        controller.endSendRun();

        QVERIFY(controller.capturedUploadRequestsForTest().isEmpty());
        QCOMPARE(reasons.size(), 2);
        QVERIFY2(reasons.first().contains(QStringLiteral("палета")), qPrintable(reasons.first()));
        const auto after = sql.selectSendHistoryRecordByFileHash(hash);
        QVERIFY(after.has_value());
        QCOMPARE(after->sendFileStatus, sendStatus::failed);
        QCOMPARE(after->sendAnnotationStatus, sendStatus::failed);
        QVERIFY(after->sendAnnotationComment.contains(QStringLiteral("палета")));

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Two packs stopped for different reasons: banner lists both lines.
    void stopReasonsShowBothPackLinesInBanner()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        QString banner;
        QObject::connect(&controller, &AiModelController::sendRunFatalStopped, &controller,
                         [&](const QString &m) { banner = m; });

        QVERIFY(controller.beginSendRun({}));
        controller.driveNoteUploadFailureForTest(AiModelController::UploadStopReason::Network,
                                                 QStringLiteral("pack-net"),
                                                 QStringLiteral("api.roboflow.com"));
        controller.driveNoteUploadFailureForTest(
            AiModelController::UploadStopReason::MissingConsent, QStringLiteral("pack-consent"),
            QStringLiteral("localhost"));

        QVERIFY(banner.contains(QLatin1Char('\n')));
        QVERIFY(banner.contains(QStringLiteral("No network — check the connection and try again")));
        QVERIFY(banner.contains(
            QStringLiteral("Agree in Settings to send photos to localhost")));
        QVERIFY(controller.stopMessageForPackForTest(QStringLiteral("pack-net"))
                    .contains(QStringLiteral("No network")));
        QVERIFY(controller.stopMessageForPackForTest(QStringLiteral("pack-consent"))
                    .contains(QStringLiteral("Agree in Settings")));
        // Per-pack message must not be the multi-line banner.
        QVERIFY(!controller.stopMessageForPackForTest(QStringLiteral("pack-net"))
                     .contains(QLatin1Char('\n')));
        controller.endSendRun();
    }

    // GCP missing cloud config is a configuration stop, not a consent banner.
    void gcpMissingConfigStopShowsConfigurationNotConsent()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;

        UploadManager::PackSettings gcpSettings;
        gcpSettings.destinationId = QString::fromLatin1(UploadDestination::gcpId);
        QString configReason;
        // Registered user so NeedsRegistration does not mask the missing cloud-config reason.
        QCOMPARE(mgr.cannotSendReasonForSettings(gcpSettings, QStringLiteral("user@example.com"),
                                                 &configReason),
                 UploadDestination::CannotSendReason::Configuration);
        QVERIFY2(configReason.contains(QStringLiteral("not configured")), qPrintable(configReason));
        QVERIFY(!configReason.contains(QStringLiteral("Agree in Settings")));

        QString banner;
        QObject::connect(&controller, &AiModelController::sendRunFatalStopped, &controller,
                         [&](const QString &m) { banner = m; });

        QVERIFY(controller.beginSendRun({}));
        controller.driveNoteUploadFailureForTest(AiModelController::UploadStopReason::Configuration,
                                                 QStringLiteral("gcp-pack"), QString(), configReason);

        QVERIFY2(banner.contains(configReason), qPrintable(banner));
        QVERIFY2(!banner.contains(QStringLiteral("Agree in Settings")), qPrintable(banner));
        controller.endSendRun();
    }

    // Starting a second send run while one is active is refused.
    void secondSendRunWhileActiveIsRefused()
    {
        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        QVERIFY(controller.beginSendRun({}));
        QVERIFY(controller.sendRunActive());
        QVERIFY(!controller.beginSendRun(
            QVariantMap{{QStringLiteral("a"), QStringLiteral("b")}}));
        QVERIFY(controller.sendRunActive());
        QVERIFY(controller.destinationOwnerByPackIdForTest().isEmpty());
        controller.endSendRun();
        QVERIFY(!controller.sendRunActive());
        QVERIFY(controller.beginSendRun(
            QVariantMap{{QStringLiteral("a"), QStringLiteral("b")}}));
        QCOMPARE(controller.destinationOwnerByPackIdForTest().value(QStringLiteral("a")).toString(),
                 QStringLiteral("b"));
        controller.endSendRun();
    }

    // Sheet choice photoSize must stay frozen on the plan even if pack settings change before
    // processAndSendImage (owner chose "original"; live pack later says "1024").
    void originalPhotoSizeFrozenFromSheetChoice()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadOriginalFrozenFromSheet"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);
        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(90);
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        // Legacy Image settings widths must not become the original-size encoding.
        Settings legacy;
        legacy.imageWidth = 1024;
        legacy.imageHeight = 1024;
        legacy.imageQuality = 85;
        controller.updateSettings(legacy);
        data.updateSettings(legacy);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString photoPath = dir.filePath(QStringLiteral("large-original.jpg"));
        {
            QImage image(1600, 900, QImage::Format_RGB32);
            image.fill(QColor(40, 120, 200));
            QVERIFY(image.save(photoPath, "JPG", 95));
        }

        FileRecord seed;
        seed.fileName = QStringLiteral("large-original.jpg");
        seed.fileHash = QStringLiteral("origfreezehash");
        seed.updateDate = QDateTime(QDate(2026, 11, 28), QTime(12, 0));
        const int fileId = sql.addFile(seed);
        QVERIFY(fileId > 0);
        SendHistoryRecord history;
        history.fileID = fileId;
        history.fileHash = QStringLiteral("origfreezehash");
        QVERIFY(sql.insertSendHistoryIfAbsent(history));

        const QVariantMap sheetChoice{
            {QStringLiteral("ownerPackId"), QStringLiteral("test-pack")},
            {QStringLiteral("photoSize"), QStringLiteral("original")},
            {QStringLiteral("imageQuality"), 90}};
        QVERIFY(controller.beginSendRun(
            QVariantMap{{QStringLiteral("test-pack"), sheetChoice}}));

        // Pack settings change after the sheet choice was captured (same race as mid-send edits).
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        QCOMPARE(mgr.photoSizeForPack(QStringLiteral("test-pack")), QStringLiteral("1024"));

        controller.driveProcessAndSendImageForTest(QUrl::fromLocalFile(photoPath).toString(),
                                                   QStringLiteral("origfreezehash"), false);

        QVERIFY(controller.sendPlanHasHashForTest(QStringLiteral("origfreezehash")));
        QCOMPARE(controller.sendPlanPhotoSizeForTest(QStringLiteral("origfreezehash")),
                 QStringLiteral("original"));
        QVERIFY2(!controller.sendPlanResizedForTest(QStringLiteral("origfreezehash")),
                 "sheet chose original — plan must not resize from a later pack photoSize");
        QCOMPARE(controller.sendPlanEncodingWidthForTest(QStringLiteral("origfreezehash")), 0);
        QCOMPARE(controller.sendPlanEncodingHeightForTest(QStringLiteral("origfreezehash")), 0);

        QCOMPARE(controller.postedUploads.size(), 1);
        QImage posted;
        QVERIFY2(posted.loadFromData(controller.postedUploads.first().body, "JPG"),
                 "HTTP jpeg body must be a decodable JPEG");
        QCOMPARE(posted.size(), QSize(1600, 900));

        controller.endSendRun();
        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Per-pack size/quality must be fixed per photo and must not overwrite the shared settings
    // that later photos / annotation steps in the same batch read.
    void uploadEncodingPinnedPerPhotoLeavesGlobalSettings()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadEncodingPin"));
        QSettings().clear();

        SqlDataManager sql(QStringLiteral(":memory:"));
        QVERIFY(sql.initialize());
        DataController data(&sql);
        TestAiModelController controller(data, &sql);

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("test-pack")});
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k1"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(55);
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        controller.setUploadManager(&mgr);

        Settings s;
        s.imageWidth = 640;
        s.imageHeight = 480;
        s.imageQuality = 100;
        s.userName = QStringLiteral("tester");
        controller.updateSettings(s);
        data.updateSettings(s);

        // Stub photoPackIdByHash is "test-pack"; applies that pack's 1024 encoding at post time.
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/pin-a.jpg"),
                                                   QStringLiteral("hashA"), false);
        // Shared Image settings must stay at the pre-send values (not the pack's 1024).
        QCOMPARE(controller.settingsImageWidthForTest(), 640);
        QCOMPARE(controller.settingsImageHeightForTest(), 480);
        QCOMPARE(controller.settingsImageQualityForTest(), 100.f);
        QCOMPARE(data.uploadEncodingForHash(QStringLiteral("hashA")).imageWidth, 1024);
        QCOMPARE(data.uploadEncodingForHash(QStringLiteral("hashA")).imageQuality, 55.f);

        // Change the pack's size mid-batch; the first photo's pinned encoding must stay 1024.
        mgr.setEditingPackId(QStringLiteral("test-pack"));
        mgr.setPhotoSize(QStringLiteral("2048"));
        mgr.setImageQuality(90);
        controller.driveProcessAndSendImageForTest(QStringLiteral("file:///tmp/pin-b.jpg"),
                                                   QStringLiteral("hashB"), false);
        QCOMPARE(controller.settingsImageWidthForTest(), 640);
        QCOMPARE(controller.settingsImageHeightForTest(), 480);
        QCOMPARE(controller.settingsImageQualityForTest(), 100.f);
        QCOMPARE(data.uploadEncodingForHash(QStringLiteral("hashA")).imageWidth, 1024);
        QCOMPARE(data.uploadEncodingForHash(QStringLiteral("hashA")).imageQuality, 55.f);
        QCOMPARE(data.uploadEncodingForHash(QStringLiteral("hashB")).imageWidth, 2048);
        QCOMPARE(data.uploadEncodingForHash(QStringLiteral("hashB")).imageQuality, 90.f);

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Empty override owner means skip — never fall back to the annotation pack when it is set up
    // (GCP-refused defaultOwnerPackId "" must not resolve to that pack and re-send as failed).
    void resolveUploadPackIdEmptyOwnerSkipsEvenWhenAnnotationSetUp()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadEmptyOwnerSkip"));
        QSettings().clear();

        using namespace UploadDestination;
        const auto allSetUp = [](const QString &) { return true; };
        QCOMPARE(resolveUploadPackId(QStringLiteral("coco"), QString(), allSetUp), QString());
        QCOMPARE(resolveUploadPackId(QStringLiteral("coco"), QStringLiteral("robo"), allSetUp),
                 QStringLiteral("robo"));
        // Override not set up → skip.
        QCOMPARE(resolveUploadPackId(QStringLiteral("coco"), QStringLiteral("robo"),
                                     [](const QString &id) { return id != QLatin1String("robo"); }),
                 QString());

        UploadManager mgr;
        mgr.migrateInstalledPacks({QStringLiteral("coco"), QStringLiteral("own")});
        mgr.setEditingPackId(QStringLiteral("coco"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k-coco"));
        mgr.setEditingPackId(QStringLiteral("own"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("k-own"));
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        QVERIFY(mgr.packUploadSetUp(QStringLiteral("coco")));

        QCOMPARE(mgr.resolveUploadPackId(QStringLiteral("coco"), QString()), QString());
        QCOMPARE(mgr.resolveUploadPackId(QStringLiteral("coco"), QStringLiteral("own")),
                 QStringLiteral("own"));

        const QVariantList photos{
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("a.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("aaa")},
                        {QStringLiteral("packId"), QStringLiteral("coco")}},
        };
        // Sheet map with explicit empty owner → skip (not "use coco because it is set up").
        const QVariantMap emptyOwner{{QStringLiteral("coco"), QString()}};
        QCOMPARE(mgr.filterPhotosForCheckedPacks(photos, {QStringLiteral("coco")}, emptyOwner).size(),
                 0);
        // No owner map → set-up-only filtering keeps a set-up pack.
        QCOMPARE(mgr.filterPhotosForCheckedPacks(photos, {QStringLiteral("coco")}).size(), 1);

        // GCP-refused own destination: defaultOwner empty and row starts unticked even if active.
        // (buildSendDestinationChoices already covers the skip label; here packSendRows wiring.)
        DestinationChoice rf;
        rf.ownerPackId = QStringLiteral("own");
        rf.ownerPackName = QStringLiteral("Own");
        rf.destinationId = QString::fromLatin1(httpId);
        rf.label = QStringLiteral("Own server: localhost");
        rf.identity = destinationIdentity(rf.destinationId, QStringLiteral("http://localhost:8099/photo"));
        const auto gcpSkipChoices = buildSendDestinationChoices(
            QStringLiteral("coco"), 4, true, QString::fromLatin1(gcpId),
            QStringLiteral("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::appName())),
            destinationIdentity(QString::fromLatin1(gcpId), QString()), {rf},
            QStringLiteral("builtin"));
        QCOMPARE(gcpSkipChoices[0].ownerPackId, QString());
        // ownOffered is false when GCP refuses this pack → packSendRows leaves defaultOwner empty
        // and unchecked (same rule as the sheet's empty-owner skip).
        mgr.setEditingPackId(QStringLiteral("coco"));
        mgr.setDestinationId(QStringLiteral("gcp"));
        const QVariantMap names{{QStringLiteral("coco"), QStringLiteral("COCO")},
                                {QStringLiteral("own"), QStringLiteral("Own")}};
        // Without a bundled cloud config GCP is not "set up"; still defaultOwner stays empty and
        // the row is not checked when active.
        const QVariantList rows = mgr.packSendRowsFromPhotos(
            photos, names, QStringLiteral("coco"),
            {QStringLiteral("coco"), QStringLiteral("own")}, QStringLiteral("builtin"));
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows[0].toMap().value(QStringLiteral("defaultOwnerPackId")).toString(), QString());
        QVERIFY(!rows[0].toMap().value(QStringLiteral("checked")).toBool());

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Own GCP that refuses this pack's photos: first choice names GCP, owner stays empty.
    void destinationChoicesGcpRefusedPackMessage()
    {
        using namespace UploadDestination;
        DestinationChoice rf;
        rf.ownerPackId = QStringLiteral("robo");
        rf.ownerPackName = QStringLiteral("Model robo");
        rf.destinationId = QString::fromLatin1(roboflowDatasetId);
        rf.label = QStringLiteral("Roboflow: model-robo");
        rf.identity = destinationIdentity(rf.destinationId, QStringLiteral("model-robo"));

        const auto forCoco = buildSendDestinationChoices(
            QStringLiteral("coco"), 4, true, QString::fromLatin1(gcpId),
            QStringLiteral("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::appName())),
            destinationIdentity(QString::fromLatin1(gcpId), QString()), {rf},
            QStringLiteral("builtin"));
        QCOMPARE(forCoco.size(), 2);
        QCOMPARE(forCoco[0].ownerPackId, QString());
        QCOMPARE(forCoco[0].destinationId, QString::fromLatin1(noneId));
        QCOMPARE(forCoco[0].shortText,
                 QStringLiteral("%1 cloud (GCP) does not accept this pack")
                 .arg(QString::fromUtf8(Brand::appName())));
        QVERIFY(!forCoco[0].shortText.contains(QStringLiteral("None")));
        QCOMPARE(forCoco[1].ownerPackId, QStringLiteral("robo"));
    }

    // ComboBox uses shortText = destination label only (no settings-from / size detail).
    void destinationChoicesShortAndDetailText()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestShortDetail"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks(
            {QStringLiteral("pack-a"), QStringLiteral("pack-b"), QStringLiteral("coco")});
        mgr.setEditingPackId(QStringLiteral("pack-a"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-a"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(100);

        mgr.setEditingPackId(QStringLiteral("pack-b"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-b"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(90);

        const QVariantMap names{{QStringLiteral("pack-a"), QStringLiteral("Own flow")},
                                {QStringLiteral("pack-b"), QStringLiteral("Model robo")},
                                {QStringLiteral("coco"), QStringLiteral("COCO")}};
        const QStringList installed{QStringLiteral("pack-a"), QStringLiteral("pack-b"),
                                    QStringLiteral("coco")};

        const QVariantList forA =
            mgr.destinationChoicesForPack(QStringLiteral("pack-a"), 1, installed, names);
        QCOMPARE(forA.size(), 2);
        QCOMPARE(forA[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Own server: localhost"));
        QVERIFY(forA[0].toMap().value(QStringLiteral("detailText")).toString().isEmpty());
        QCOMPARE(forA[1].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("Roboflow: wbirds"));
        QVERIFY(forA[1].toMap().value(QStringLiteral("detailText")).toString().isEmpty());

        const QVariantList forCoco =
            mgr.destinationChoicesForPack(QStringLiteral("coco"), 3, installed, names);
        QCOMPARE(forCoco[0].toMap().value(QStringLiteral("shortText")).toString(),
                 QStringLiteral("None"));

        using namespace UploadDestination;
        DestinationChoice rf;
        rf.ownerPackId = QStringLiteral("pack-b");
        rf.ownerPackName = QStringLiteral("Model robo");
        rf.destinationId = QString::fromLatin1(roboflowDatasetId);
        rf.label = QStringLiteral("Roboflow: wbirds");
        rf.identity = destinationIdentity(rf.destinationId, QStringLiteral("wbirds"));
        rf.photoSize = QStringLiteral("1024");
        rf.imageQuality = 90;
        rf.roboflowSplit = QStringLiteral("train");
        const auto gcpSkip = buildSendDestinationChoices(
            QStringLiteral("coco"), 4, true, QString::fromLatin1(gcpId),
            QStringLiteral("%1 cloud (GCP)").arg(QString::fromUtf8(Brand::appName())),
            destinationIdentity(QString::fromLatin1(gcpId), QString()), {rf},
            QStringLiteral("builtin"), QString::fromLatin1(photoSizeOriginal), 100,
            QStringLiteral("COCO"));
        QCOMPARE(gcpSkip[0].shortText,
                 QStringLiteral("%1 cloud (GCP) does not accept this pack")
                 .arg(QString::fromUtf8(Brand::appName())));
        QVERIFY(gcpSkip[0].detailText.isEmpty());
        QCOMPARE(gcpSkip[1].shortText, QStringLiteral("Roboflow: wbirds"));
        QVERIFY(gcpSkip[1].detailText.isEmpty());

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Override routes to the other pack's destination (key + size) with the photo pack's labels;
    // the choice is not written to pack settings; consent uses the chosen host; not-set-up packs
    // become sendable via override.
    void sendDestinationOverrideRoutesKeySizeLabelsConsentAndUnset()
    {
        const QString org = QCoreApplication::organizationName();
        const QString app = QCoreApplication::applicationName();
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("UploadDestOverride"));
        QSettings().clear();

        UploadManager mgr;
        mgr.migrateInstalledPacks(
            {QStringLiteral("model-robo"), QStringLiteral("own-server"), QStringLiteral("coco")});
        mgr.setEditingPackId(QStringLiteral("model-robo"));
        mgr.setDestinationId(QStringLiteral("roboflow-dataset"));
        mgr.setRoboflowDataset(QStringLiteral("wbirds"));
        mgr.setRoboflowApiKey(QStringLiteral("key-robo"));
        mgr.setPhotoSize(QStringLiteral("original"));
        mgr.setImageQuality(90);

        mgr.setEditingPackId(QStringLiteral("own-server"));
        mgr.setDestinationId(QStringLiteral("http"));
        mgr.setHttpFileUrl(QStringLiteral("http://localhost:8099/photo"));
        mgr.setHttpAnnotationUrl(QStringLiteral("http://localhost:8099/anno"));
        mgr.setHttpApiKey(QStringLiteral("key-http"));
        mgr.setPhotoSize(QStringLiteral("1024"));
        mgr.setImageQuality(55);

        // Consent only for the chosen host (localhost), not for Roboflow.
        QSettings().setValue(QStringLiteral("upload/allowed/localhost"), true);
        QVERIFY(!QSettings().value(QStringLiteral("upload/allowed/api.roboflow.com"), false).toBool());
        QCOMPARE(mgr.cannotSendPackStatus(QStringLiteral("own-server"), QStringLiteral("user@example.com"))
                     .value(QStringLiteral("code")),
                 QStringLiteral("Ok"));
        QCOMPARE(mgr.cannotSendPackStatus(QStringLiteral("model-robo"), QStringLiteral("user@example.com"))
                     .value(QStringLiteral("code")),
                 QStringLiteral("NoConsent")); // no Roboflow consent

        QCOMPARE(mgr.resolveUploadPackId(QStringLiteral("model-robo"), QStringLiteral("own-server")),
                 QStringLiteral("own-server"));
        QCOMPARE(mgr.photoSizeForPack(QStringLiteral("own-server")), QStringLiteral("1024"));
        QCOMPARE(mgr.imageQualityForPack(QStringLiteral("own-server")), 55);

        UploadDestination::FileSend send;
        send.imageBody = QByteArrayLiteral("hi").toBase64();
        send.fileName = QStringLiteral("a.jpg");
        QString error;
        const auto dest =
            mgr.sharedDestinationFromSettings(mgr.packSettingsSnapshot(QStringLiteral("own-server")));
        QVERIFY(dest);
        const auto req = dest->fileRequest(send, &error);
        QVERIFY2(req.has_value(), qPrintable(error));
        QCOMPARE(req->headers.size(), 1);
        QCOMPARE(req->headers.at(0).second, QByteArrayLiteral("Bearer key-http"));

        // Labels stay on the photo's own pack id (VOC rewrite), not the destination owner.
        const QByteArray voc = R"(<?xml version="1.0"?>
<annotation>
  <filename>photo.jpg</filename>
  <path>file:///tmp/photo.jpg</path>
  <source><database>Klamsy</database></source>
  <size><width>200</width><height>100</height></size>
  <object><name>14</name><bndbox>
    <xmin>10</xmin><ymin>10</ymin><xmax>50</xmax><ymax>50</ymax>
  </bndbox></object>
</annotation>)";
        QMap<int, QString> photoLabels{{14, QStringLiteral("helmet")}};
        QString vocError;
        const auto httpBody = UploadDestination::httpAnnotationBodyFromVoc(
            voc, photoLabels, QStringLiteral("model-robo"), &vocError);
        QVERIFY2(httpBody, qPrintable(vocError));
        const QString httpXml = QString::fromUtf8(*httpBody);
        QVERIFY(httpXml.contains(QStringLiteral("<name>helmet</name>")));
        QVERIFY(httpXml.contains(QStringLiteral("<pack>model-robo</pack>")));
        QVERIFY(!httpXml.contains(QStringLiteral("<pack>own-server</pack>")));

        const QVariantList photos{
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("a.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("aaa")},
                        {QStringLiteral("packId"), QStringLiteral("model-robo")}},
            QVariantMap{{QStringLiteral("fileName"), QStringLiteral("b.jpg")},
                        {QStringLiteral("fileHash"), QStringLiteral("bbb")},
                        {QStringLiteral("packId"), QStringLiteral("coco")}},
        };
        // Without override, coco (not set up) is skipped; with override to own-server it is kept.
        QCOMPARE(mgr.filterPhotosForCheckedPacks(
                         photos, {QStringLiteral("model-robo"), QStringLiteral("coco")})
                     .size(),
                 1);
        const QVariantMap overrideCoco{
            {QStringLiteral("model-robo"), QStringLiteral("own-server")},
            {QStringLiteral("coco"), QStringLiteral("own-server")},
        };
        const QVariantList kept =
            mgr.filterPhotosForCheckedPacks(
                photos, {QStringLiteral("model-robo"), QStringLiteral("coco")}, overrideCoco);
        QCOMPARE(kept.size(), 2);

        // Consent for the chosen host: gcp/registration helpers follow the override owner.
        QVERIFY(!mgr.gcpSendNeedsRegistrationForOwners(
            {QStringLiteral("model-robo")}, overrideCoco, QString()));

        const QStringList installed{QStringLiteral("model-robo"), QStringLiteral("own-server"),
                                    QStringLiteral("coco")};
        const QVariantList choices =
            mgr.destinationChoicesForPack(QStringLiteral("model-robo"), 1, installed);
        QCOMPARE(choices.size(), 2); // own Roboflow + Own server
        QCOMPARE(choices[0].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("model-robo"));
        QCOMPARE(choices[1].toMap().value(QStringLiteral("ownerPackId")).toString(),
                 QStringLiteral("own-server"));
        QCOMPARE(choices[1].toMap().value(QStringLiteral("label")).toString(),
                 QStringLiteral("Own server: localhost"));

        const QVariantList cocoChoices =
            mgr.destinationChoicesForPack(QStringLiteral("coco"), 1, installed);
        QVERIFY(cocoChoices.size() >= 2);
        QCOMPARE(cocoChoices[0].toMap().value(QStringLiteral("ownerPackId")).toString(), QString());

        // Choice is not persisted: annotation pack settings stay Roboflow after resolve/filter.
        QCOMPARE(mgr.destinationIdForPack(QStringLiteral("model-robo")),
                 QStringLiteral("roboflow-dataset"));
        mgr.setEditingPackId(QStringLiteral("model-robo"));
        QCOMPARE(mgr.roboflowApiKey(), QStringLiteral("key-robo"));
        QCOMPARE(mgr.photoSize(), QStringLiteral("original"));

        const QVariantMap names{{QStringLiteral("model-robo"), QStringLiteral("Model robo")},
                                {QStringLiteral("own-server"), QStringLiteral("Own")},
                                {QStringLiteral("coco"), QStringLiteral("COCO")}};
        const QVariantList rows =
            mgr.packSendRowsFromPhotos(photos, names, QStringLiteral("model-robo"), installed);
        QCOMPARE(rows.size(), 2);
        QVERIFY(rows[0].toMap().contains(QStringLiteral("destinationChoices")));
        QCOMPARE(rows[0].toMap().value(QStringLiteral("defaultOwnerPackId")).toString(),
                 QStringLiteral("model-robo"));
        QCOMPARE(rows[1].toMap().value(QStringLiteral("defaultOwnerPackId")).toString(), QString());

        QSettings().clear();
        QCoreApplication::setOrganizationName(org);
        QCoreApplication::setApplicationName(app);
    }

    // Original-size upload bodies must not keep Exif/GPS from the source JPEG.
    void originalUploadJpegStripsExifAndGps()
    {
        QImage img(16, 16, QImage::Format_RGB32);
        img.fill(QColor(200, 40, 40));
        QByteArray bareJpeg;
        {
            QBuffer buffer(&bareJpeg);
            QVERIFY(buffer.open(QIODevice::WriteOnly));
            QVERIFY(img.save(&buffer, "JPG", 90));
        }
        QVERIFY(bareJpeg.size() > 4);
        QVERIFY(bareJpeg.startsWith("\xff\xd8"));

        // Insert an APP1 Exif segment that mentions GPS right after SOI.
        QByteArray exifPayload = QByteArray("Exif\0\0", 6);
        exifPayload += QByteArrayLiteral("GPS");
        exifPayload += QByteArray(32, '\0');
        QByteArray app1;
        app1.append(char(0xff));
        app1.append(char(0xe1));
        const quint16 app1Len = quint16(exifPayload.size() + 2);
        app1.append(char((app1Len >> 8) & 0xff));
        app1.append(char(app1Len & 0xff));
        app1 += exifPayload;

        const QByteArray withExif = bareJpeg.left(2) + app1 + bareJpeg.mid(2);
        QVERIFY(withExif.contains(QByteArrayLiteral("Exif")));
        QVERIFY(withExif.contains(QByteArrayLiteral("GPS")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("with-gps-exif.jpg"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(withExif), withExif.size());
        }

        const QByteArray uploaded =
            UploadDestination::jpegBytesWithoutMetadata(path, PhotoDefaults::maxJpegQuality);
        QVERIFY2(!uploaded.isEmpty(), "re-encoded JPEG must not be empty");
        QVERIFY(uploaded.startsWith("\xff\xd8"));
        QVERIFY2(!uploaded.contains(QByteArrayLiteral("Exif")),
                 "upload JPEG must not contain an Exif APP1 marker");
        QVERIFY2(!uploaded.contains(QByteArrayLiteral("GPS")),
                 "upload JPEG must not contain GPS metadata");
    }

    // Orientation=6 landscape file must upload as upright pixels with no EXIF; a box in upright
    // coordinates maps to the same region in the uploaded JPEG.
    void orientation6UploadIsUprightWithoutExif()
    {
        constexpr int storedW = 200;
        constexpr int storedH = 100;
        const QByteArray oriented = jpegWithOrientation6(storedW, storedH);
        QVERIFY(oriented.startsWith("\xff\xd8"));
        QVERIFY(oriented.contains(QByteArrayLiteral("Exif")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("orient6.jpg"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(oriented), oriented.size());
        }

        // Stored pixels are landscape; upright after Orientation=6 is portrait.
        QImage raw(path);
        QCOMPARE(raw.size(), QSize(storedW, storedH));
        QCOMPARE(UploadDestination::imageSizeStored(path), QSize(storedW, storedH));
        QCOMPARE(UploadDestination::imageSizeUpright(path), QSize(storedH, storedW));
        const QImage upright = UploadDestination::readImageUpright(path);
        QCOMPARE(upright.size(), QSize(storedH, storedW));

        const QByteArray uploaded =
            UploadDestination::jpegBytesWithoutMetadata(path, PhotoDefaults::maxJpegQuality);
        QVERIFY2(!uploaded.isEmpty(), "upright re-encode must not be empty");
        QVERIFY(uploaded.startsWith("\xff\xd8"));
        QVERIFY2(!uploaded.contains(QByteArrayLiteral("Exif")),
                 "upload JPEG must not keep Orientation EXIF");

        QImage sent;
        QVERIFY(sent.loadFromData(uploaded, "JPG"));
        QCOMPARE(sent.size(), QSize(storedH, storedW));
        // Red was left half of landscape → top of upright; blue → bottom.
        const QColor top = sent.pixelColor(sent.width() / 2, 5);
        const QColor bottom = sent.pixelColor(sent.width() / 2, sent.height() - 5);
        QVERIFY2(top.red() > 150 && top.blue() < 80, "top of uploaded upright must be red");
        QVERIFY2(bottom.blue() > 150 && bottom.red() < 80, "bottom of uploaded upright must be blue");

        // Box covering the top half of the upright image must land on red in the upload.
        const QRect box(10, 10, storedH - 20, storedW / 2 - 20);
        const QColor boxSample = sent.pixelColor(box.center());
        QVERIFY2(boxSample.red() > 150 && boxSample.blue() < 80,
                 "box drawn on upright image must match the same region in the upload");
    }
};

QTemporaryDir TestUploadDestination::m_settingsIsolationDir;

static void initUploadDestinationTests()
{
    TestUploadDestination::initMain();
}
Q_COREAPP_STARTUP_FUNCTION(initUploadDestinationTests)

QTEST_GUILESS_MAIN(TestUploadDestination)
#include "tst_uploaddestination.moc"
