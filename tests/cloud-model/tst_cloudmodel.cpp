#include "cloudmodel.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrlQuery>

namespace {

CloudModel parse(const char *json)
{
    QString error;
    const auto m = CloudModel::fromManifest(QJsonDocument::fromJson(QByteArray(json)).object(), &error);
    if (!m)
        qWarning() << "unexpected error:" << error;
    return m.value_or(CloudModel());
}

QByteArray header(const CloudModel::Request &r, const QByteArray &name)
{
    for (const auto &[n, v] : r.headers) {
        if (n == name)
            return v;
    }
    return {};
}

}

class TestCloudModel : public QObject
{
    Q_OBJECT

private slots:
    // Request and response shapes from https://docs.roboflow.com/deploy/serverless/object-detection
    void roboflow()
    {
        const CloudModel m = parse(R"({"service": "roboflow", "model": "helmets/3"})");
        QCOMPARE(m.host(), QStringLiteral("serverless.roboflow.com"));

        const CloudModel::Request r = m.request("JPEG", 0.4f, 0.3f, QStringLiteral("KEY"));
        QCOMPARE(r.url.toString(QUrl::RemoveQuery), QStringLiteral("https://serverless.roboflow.com/helmets/3"));
        const QUrlQuery q(r.url);
        QCOMPARE(q.queryItemValue(QStringLiteral("confidence")), QStringLiteral("40"));
        QCOMPARE(q.queryItemValue(QStringLiteral("overlap")), QStringLiteral("30"));
        QCOMPARE(header(r, "Authorization"), QByteArray("Bearer KEY"));
        QCOMPARE(header(r, "Content-Type"), QByteArray("application/x-www-form-urlencoded"));
        QCOMPARE(r.body, QByteArray("JPEG").toBase64());

        const QByteArray answer = R"({"predictions": [{"x": 189.5, "y": 100, "width": 163, "height": 186,
            "class": "helmet", "class_id": 2, "confidence": 0.544}], "image": {"width": 2048, "height": 1371}})";
        QString error;
        // The photo sent was half the photo's size: boxes double
        const auto boxes = m.parse(answer, QSize(1024, 686), QSize(2048, 1372), &error);
        QVERIFY2(boxes, qPrintable(error));
        QCOMPARE(boxes->size(), 1);
        QCOMPARE(boxes->at(0).x, 379.f);
        QCOMPARE(boxes->at(0).y, 200.f);
        QCOMPARE(boxes->at(0).width, 326.f);
        QCOMPARE(boxes->at(0).height, 372.f);
        QCOMPARE(boxes->at(0).confidence, 0.544f);
        QCOMPARE(boxes->at(0).classId, 2);
        QCOMPARE(boxes->at(0).className, QStringLiteral("helmet"));

        // A class the project names by a number: the number is the class id, not the model's index
        const auto numbered = m.parse(R"({"predictions": [{"x": 10, "y": 10, "width": 8, "height": 8,
            "class": "16", "class_id": 9, "confidence": 0.9}]})", QSize(1024, 686), QSize(1024, 686), &error);
        QVERIFY2(numbered, qPrintable(error));
        QCOMPARE(numbered->at(0).classId, 16);
        QCOMPARE(numbered->at(0).className, QStringLiteral("16"));
    }

    // The request and answer of a Roboflow Workflow, as in the "integrate this workflow" instructions Roboflow
    // generates: POST /{workspace}/workflows/{workflow} with {"inputs": {"image": {"type": "base64", ...}}},
    // and a list with an entry per photo, each keyed by the workflow's output names
    void roboflowWorkflow()
    {
        const CloudModel m = parse(R"({"service": "roboflow-workflow", "model": "my-ws/workflows/my-flow"})");
        QCOMPARE(m.host(), QStringLiteral("serverless.roboflow.com"));

        const CloudModel::Request r = m.request("JPEG", 0.4f, 0.3f, QStringLiteral("KEY"));
        QCOMPARE(r.url.toString(), QStringLiteral("https://serverless.roboflow.com/my-ws/workflows/my-flow"));
        QCOMPARE(header(r, "Authorization"), QByteArray("Bearer KEY"));
        QCOMPARE(header(r, "Content-Type"), QByteArray("application/json"));
        const QJsonObject body = QJsonDocument::fromJson(r.body).object();
        const QJsonObject image = body.value("inputs").toObject().value("image").toObject();
        QCOMPARE(image.value("type").toString(), QStringLiteral("base64"));
        QCOMPARE(image.value("value").toString().toLatin1(), QByteArray("JPEG").toBase64());
        QCOMPARE(body.keys(), QStringList{QStringLiteral("inputs")});

        const QByteArray answer = R"([{"predictions": {"image": {"width": 1024, "height": 686}, "predictions": [
            {"x": 189.5, "y": 100, "width": 163, "height": 186, "class": "helmet", "class_id": 3, "confidence": 0.81,
             "detection_id": "abc"}]}, "visualization": {"type": "base64", "value": "AAAA"}}])";
        QString error;
        const auto boxes = m.parse(answer, QSize(1024, 686), QSize(2048, 1372), &error);
        QVERIFY2(boxes, qPrintable(error));
        QCOMPARE(boxes->size(), 1);
        QCOMPARE(boxes->at(0).x, 379.f);
        QCOMPARE(boxes->at(0).classId, 3);
        QCOMPARE(boxes->at(0).className, QStringLiteral("helmet"));
    }

    void aWorkflowWithAnotherOutputName()
    {
        const CloudModel m = parse(R"({"service": "roboflow-workflow", "model": "w/workflows/f",
            "response": {"list": "0.model_predictions.predictions"}})");
        QString error;
        const auto boxes = m.parse(R"([{"model_predictions": {"predictions": [{"x": 5, "y": 5, "width": 4, "height": 4,
            "class": "a", "class_id": 0, "confidence": 0.9}]}}])", QSize(10, 10), QSize(10, 10), &error);
        QVERIFY2(boxes, qPrintable(error));
        QCOMPARE(boxes->size(), 1);
    }

    void aGenericJsonBody()
    {
        const CloudModel m = parse(R"({"service": "http", "url": "https:\/\/e.org/x",
            "request": {"body": "json", "json": {"data": [{"img": "{image}"}], "options": {"top": 5}}}})");
        const QJsonObject body = QJsonDocument::fromJson(m.request("AB", 0.5f, 0.5f, QString()).body).object();
        QCOMPARE(body.value("data").toArray().at(0).toObject().value("img").toString().toLatin1(), QByteArray("AB").toBase64());
        QCOMPARE(body.value("options").toObject().value("top").toInt(), 5);
    }

    // Request and response shapes from https://docs.ultralytics.com/platform/deploy/inference
    void ultralytics()
    {
        const CloudModel m = parse(R"({"service": "ultralytics", "model": "me/project/model"})");
        QCOMPARE(m.host(), QStringLiteral("platform.ultralytics.com"));

        const CloudModel::Request r = m.request("JPEG", 0.25f, 0.5f, QStringLiteral("KEY"));
        QCOMPARE(r.url.toString(), QStringLiteral("https://platform.ultralytics.com/api/models/me/project/model/predict"));
        QCOMPARE(header(r, "Authorization"), QByteArray("Bearer KEY"));
        const QByteArray type = header(r, "Content-Type");
        QVERIFY(type.startsWith("multipart/form-data; boundary="));
        const QByteArray boundary = type.mid(type.indexOf('=') + 1);
        QVERIFY(r.body.contains("name=\"conf\"\r\n\r\n0.25\r\n"));
        QVERIFY(r.body.contains("name=\"iou\"\r\n\r\n0.5\r\n"));
        QVERIFY(r.body.contains("name=\"file\"; filename=\"photo.jpg\"\r\nContent-Type: image/jpeg\r\n\r\nJPEG\r\n"));
        QVERIFY(r.body.endsWith("--" + boundary + "--\r\n"));

        const QByteArray answer = R"({"images": [{"shape": [1080, 1920], "results": [{"class": 0, "name": "person",
            "confidence": 0.92, "box": {"x1": 100, "y1": 50, "x2": 300, "y2": 400}}]}], "metadata": {"imageCount": 1}})";
        QString error;
        const auto boxes = m.parse(answer, QSize(1920, 1080), QSize(1920, 1080), &error);
        QVERIFY2(boxes, qPrintable(error));
        QCOMPARE(boxes->size(), 1);
        QCOMPARE(boxes->at(0).x, 200.f);
        QCOMPARE(boxes->at(0).y, 225.f);
        QCOMPARE(boxes->at(0).width, 200.f);
        QCOMPARE(boxes->at(0).height, 350.f);
        QCOMPARE(boxes->at(0).classId, 0);
        QCOMPARE(boxes->at(0).className, QStringLiteral("person"));
    }

    void httpEndpointDescribedInTheManifest()
    {
        const CloudModel m = parse(R"({"service": "http", "url": "https:\/\/example.org/detect",
            "key": {"header": "X-Api-Key", "prefix": ""},
            "request": {"body": "jpeg", "query": {"min": "{confidence}"}},
            "response": {"list": "result.objects", "box": "corners", "units": "fractions",
                         "fields": {"x1": "b.0", "y1": "b.1", "x2": "b.2", "y2": "b.3", "score": "p", "classId": "c"}}})");
        const CloudModel::Request r = m.request("JPEG", 0.5f, 0.5f, QStringLiteral("KEY"));
        QCOMPARE(r.url.toString(), QStringLiteral("https://example.org/detect?min=0.5"));
        QCOMPARE(header(r, "X-Api-Key"), QByteArray("KEY"));
        QCOMPARE(header(r, "Content-Type"), QByteArray("image/jpeg"));
        QCOMPARE(r.body, QByteArray("JPEG"));

        QString error;
        const auto boxes = m.parse(R"({"result": {"objects": [{"b": [0.25, 0.5, 0.75, 1.0], "p": 0.8, "c": 7}]}})",
                                   QSize(400, 300), QSize(800, 600), &error);
        QVERIFY2(boxes, qPrintable(error));
        QCOMPARE(boxes->at(0).x, 400.f);
        QCOMPARE(boxes->at(0).y, 450.f);
        QCOMPARE(boxes->at(0).width, 400.f);
        QCOMPARE(boxes->at(0).height, 300.f);
        QCOMPARE(boxes->at(0).classId, 7);
        QVERIFY(boxes->at(0).className.isEmpty());
    }

    void hostIsShownInAscii()
    {
        // A Cyrillic "о" cannot pass for the real host in the consent text
        const CloudModel lookalike = parse(R"({"service": "roboflow", "model": "a/1", "url": "https:\/\/serverless.r\u043eboflow.com/{model}"})");
        QVERIFY(lookalike.host().startsWith(QStringLiteral("serverless.xn--")));
        const CloudModel ipv6 = parse(R"({"service": "http", "url": "https:\/\/[2001:db8::1]:8443/detect"})");
        QCOMPARE(ipv6.host(), QStringLiteral("[2001:db8::1]:8443"));
    }

    void plainHttpOnlyToLocalhost()
    {
        QString error;
        QVERIFY(CloudModel::fromManifest(QJsonDocument::fromJson(R"({"service": "http", "url": "http:\/\/localhost:8080/detect"})").object(), &error));
        QVERIFY(CloudModel::fromManifest(QJsonDocument::fromJson(R"({"service": "http", "url": "http:\/\/127.0.0.1/detect"})").object(), &error));
        QVERIFY(!CloudModel::fromManifest(QJsonDocument::fromJson(R"({"service": "http", "url": "http:\/\/localhost.example.org/x"})").object(), &error));
    }

    void noKeyMeansNoKeyHeader()
    {
        const CloudModel m = parse(R"({"service": "http", "url": "https:\/\/example.org/detect"})");
        QVERIFY(header(m.request("J", 0.5f, 0.5f, QString()), "Authorization").isEmpty());
    }

    void refusesInvalidSections_data()
    {
        QTest::addColumn<QString>("cloud");
        QTest::addColumn<QString>("error");
        QTest::newRow("unknown service") << R"({"service": "azure"})" << "cloud.service must be";
        QTest::newRow("roboflow without model") << R"({"service": "roboflow"})" << "cloud.model is needed";
        QTest::newRow("http without url") << R"({"service": "http"})" << "cloud.url must be an https URL";
        QTest::newRow("plain http") << R"({"service": "http", "url": "http:\/\/example.org"})" << "cloud.url must be an https URL";
        QTest::newRow("typo") << R"({"service": "roboflow", "model": "a/1", "modle": "x"})" << "cloud.modle is not a setting";
        QTest::newRow("typo in fields") << R"({"service": "http", "url": "https:\/\/e.org", "response": {"fields": {"scor": "s"}}})"
                                        << "cloud.response.fields.scor is not a setting";
        QTest::newRow("unknown body") << R"({"service": "http", "url": "https:\/\/e.org", "request": {"body": "png"}})"
                                      << "cloud.request.body must be one of";
        QTest::newRow("model changes the host") << R"({"service": "roboflow", "model": "evil.io/", "url": "https:\/\/{model}.roboflow.com/x"})"
                                                << "cloud.model must not change the server";
        QTest::newRow("key not an object") << R"({"service": "http", "url": "https:\/\/e.org", "key": "X-Api-Key"})"
                                           << "cloud: \"key\" must be an object";
        QTest::newRow("request not an object") << R"({"service": "http", "url": "https:\/\/e.org", "request": "jpeg"})"
                                               << "cloud: \"request\" must be an object";
        QTest::newRow("json without a place for the photo") << R"({"service": "http", "url": "https:\/\/e.org", "request": {"body": "json", "json": {"a": 1}}})"
                                                            << "cloud.request.json must hold the string";
        QTest::newRow("json body without json") << R"({"service": "http", "url": "https:\/\/e.org", "request": {"body": "json"}})"
                                                << "cloud.request.json must hold the string";
        QTest::newRow("json given for another body") << R"({"service": "http", "url": "https:\/\/e.org", "request": {"body": "jpeg", "json": {"a": "{image}"}}})"
                                                     << "cloud.request.json needs";
        QTest::newRow("json not an object") << R"({"service": "http", "url": "https:\/\/e.org", "request": {"body": "json", "json": "x"}})"
                                            << "cloud.request.json must be a non-empty object";
        QTest::newRow("form without multipart") << R"({"service": "http", "url": "https:\/\/e.org", "request": {"body": "jpeg", "form": {"a": "b"}}})"
                                                << "cloud.request.form needs";
    }

    void refusesInvalidSections()
    {
        QFETCH(QString, cloud);
        QFETCH(QString, error);
        QString message;
        QVERIFY(!CloudModel::fromManifest(QJsonDocument::fromJson(cloud.toUtf8()).object(), &message));
        QVERIFY2(message.contains(error), qPrintable(message));
    }

    void refusesAnswersThatDoNotFit_data()
    {
        QTest::addColumn<QString>("answer");
        QTest::addColumn<QString>("error");
        QTest::newRow("not json") << "<html>" << "not JSON";
        QTest::newRow("no list") << R"({"error": "unauthorised"})" << "no list of boxes at \"predictions\"";
        QTest::newRow("missing width") << R"({"predictions": [{"x": 1, "y": 1, "height": 1, "confidence": 0.5, "class_id": 1}]})"
                                       << "lacks a number";
        QTest::newRow("class not an id") << R"({"predictions": [{"x": 1, "y": 1, "width": 1, "height": 1, "confidence": 0.5, "class_id": "cat"}]})"
                                         << "lacks a number";
    }

    void refusesAnswersThatDoNotFit()
    {
        QFETCH(QString, answer);
        QFETCH(QString, error);
        const CloudModel m = parse(R"({"service": "roboflow", "model": "a/1"})");
        QString message;
        QVERIFY(!m.parse(answer.toUtf8(), QSize(10, 10), QSize(10, 10), &message));
        QVERIFY2(message.contains(error), qPrintable(message));
    }

    void missingListNamesTopLevelKeysNeverValues()
    {
        const CloudModel m = parse(R"({"service": "roboflow-workflow", "model": "w/workflows/f"})");
        QString message;
        const QByteArray answer =
            R"({"model_predictions": {"predictions": []}, "secret": "do-not-leak", "drawn_image": "xxxx"})";
        QVERIFY(!m.parse(answer, QSize(10, 10), QSize(10, 10), &message));
        QVERIFY2(message.contains(QStringLiteral("no list of boxes")), qPrintable(message));
        QVERIFY2(message.contains(QStringLiteral("top-level keys")), qPrintable(message));
        QVERIFY2(message.contains(QStringLiteral("model_predictions")), qPrintable(message));
        QVERIFY2(message.contains(QStringLiteral("secret")), qPrintable(message));
        QVERIFY2(message.contains(QStringLiteral("drawn_image")), qPrintable(message));
        QVERIFY2(!message.contains(QStringLiteral("do-not-leak")), qPrintable(message));
        QVERIFY2(!message.contains(QStringLiteral("xxxx")), qPrintable(message));
    }

    void boxesAreCutAtThePhotoEdge()
    {
        const CloudModel m = parse(R"({"service": "http", "url": "https:\/\/e.org", "response": {"box": "corners", "units": "fractions",
            "fields": {"score": "s", "classId": "c"}}})");
        QString error;
        const auto boxes = m.parse(R"({"predictions": [{"x1": -0.1, "y1": 0.5, "x2": 0.5, "y2": 1.2, "s": 0.9, "c": 1},
                                                       {"x1": 0.6, "y1": 0.1, "x2": 0.4, "y2": 0.2, "s": 0.9, "c": 1}]})",
                                   QSize(100, 100), QSize(100, 100), &error);
        QVERIFY2(boxes, qPrintable(error));
        QCOMPARE(boxes->size(), 1); // the second has x2 < x1: no area
        QCOMPARE(boxes->at(0).x, 25.f);
        QCOMPARE(boxes->at(0).width, 50.f);
        QCOMPARE(boxes->at(0).y, 75.f);
        QCOMPARE(boxes->at(0).height, 50.f);
    }

    void thresholdsTheServicesAccept()
    {
        // Ultralytics takes conf 0.01..1 and iou 0..0.95
        const CloudModel u = parse(R"({"service": "ultralytics", "model": "a/b/c"})");
        const QByteArray body = u.request("J", 0.005f, 1.f, QString()).body;
        QVERIFY(body.contains("name=\"conf\"\r\n\r\n0.01\r\n"));
        QVERIFY(body.contains("name=\"iou\"\r\n\r\n0.95\r\n"));
        // Roboflow's 0..100: confidence rounded down and overlap rounded up, so the server keeps
        // every box the pack does; no Ultralytics limits
        const CloudModel r = parse(R"({"service": "roboflow", "model": "a/1"})");
        const QUrlQuery q(r.request("J", 0.249f, 0.451f, QString()).url);
        QCOMPARE(q.queryItemValue(QStringLiteral("confidence")), QStringLiteral("24"));
        QCOMPARE(q.queryItemValue(QStringLiteral("overlap")), QStringLiteral("46"));
        QCOMPARE(QUrlQuery(r.request("J", 0.f, 1.f, QString()).url).queryItemValue(QStringLiteral("overlap")), QStringLiteral("100"));
    }

    void anEmptyListIsNoBoxes()
    {
        const CloudModel m = parse(R"({"service": "roboflow", "model": "a/1"})");
        QString error;
        const auto boxes = m.parse(R"({"predictions": []})", QSize(10, 10), QSize(10, 10), &error);
        QVERIFY(boxes && boxes->isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestCloudModel)
#include "tst_cloudmodel.moc"
