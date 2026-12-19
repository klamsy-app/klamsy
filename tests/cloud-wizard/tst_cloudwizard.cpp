#include "cloudmodel.h"
#include "cloudwizard.h"
#include "detectorconfig.h"
#include "modelpack.h"

#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

namespace {

QString secretKey() { return QStringLiteral("rf_SECRET_0123456789"); }

CloudWizard::Answers roboflow()
{
    CloudWizard::Answers answers;
    answers.service = QStringLiteral("roboflow");
    answers.model = QStringLiteral("helmets-abc12/3");
    answers.name = QStringLiteral("Helmets");
    return answers;
}

}

class TestCloudWizard : public QObject
{
    Q_OBJECT

private slots:
    void buildsAManifestThePackLoaderAccepts_data()
    {
        QTest::addColumn<QString>("service");
        QTest::addColumn<QString>("model");
        QTest::newRow("roboflow") << "roboflow" << "helmets-abc12/3";
        QTest::newRow("workflow") << "roboflow-workflow" << "my-space/workflows/birds-5";
        QTest::newRow("ultralytics") << "ultralytics" << "owner/project/model";
    }

    void buildsAManifestThePackLoaderAccepts()
    {
        QFETCH(QString, service);
        QFETCH(QString, model);
        CloudWizard::Answers answers;
        answers.service = service;
        answers.model = model;
        QString error;
        const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
        QVERIFY2(manifest, qPrintable(error));
        QCOMPARE(manifest->value(QStringLiteral("cloud")).toObject().value(QStringLiteral("model")).toString(), model);
        QVERIFY(CloudModel::fromManifest(manifest->value(QStringLiteral("cloud")).toObject(), &error));
        // No name given: made from the service and the model
        QVERIFY(manifest->value(QStringLiteral("name")).toString().contains(model));
    }

    void buildsAGenericServerPack()
    {
        CloudWizard::Answers answers;
        answers.service = QStringLiteral("http");
        answers.url = QStringLiteral("https://example.org/detect");
        answers.body = QStringLiteral("jpeg");
        answers.keyHeader = QStringLiteral("X-Api-Key");
        answers.responseList = QStringLiteral("result.objects");
        QString error;
        const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
        QVERIFY2(manifest, qPrintable(error));
        const QJsonObject cloud = manifest->value(QStringLiteral("cloud")).toObject();
        QCOMPARE(cloud.value(QStringLiteral("request")).toObject().value(QStringLiteral("body")).toString(), QStringLiteral("jpeg"));
        QCOMPARE(cloud.value(QStringLiteral("key")).toObject().value(QStringLiteral("header")).toString(), QStringLiteral("X-Api-Key"));
        QCOMPARE(cloud.value(QStringLiteral("response")).toObject().value(QStringLiteral("list")).toString(), QStringLiteral("result.objects"));
    }

    void aWorkflowCanNameItsOutput()
    {
        CloudWizard::Answers answers;
        answers.service = QStringLiteral("roboflow-workflow");
        answers.model = QStringLiteral("space/workflows/w1");
        answers.responseList = QStringLiteral("0.model_predictions.predictions");
        QString error;
        const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
        QVERIFY2(manifest, qPrintable(error));
        QCOMPARE(manifest->value(QStringLiteral("cloud")).toObject().value(QStringLiteral("response")).toObject()
                     .value(QStringLiteral("list")).toString(),
                 QStringLiteral("0.model_predictions.predictions"));
    }

    void refusesAnswersThatAreNotUsable_data()
    {
        QTest::addColumn<QString>("service");
        QTest::addColumn<QString>("model");
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("message");
        QTest::newRow("no service") << "" << "" << "" << "choose a service";
        QTest::newRow("unknown service") << "ftp" << "a/b" << "" << "choose a service";
        QTest::newRow("empty model") << "roboflow" << "" << "" << "must look like";
        QTest::newRow("one part only") << "roboflow" << "helmets" << "" << "must look like";
        QTest::newRow("too many parts") << "roboflow" << "a/b/c" << "" << "must look like";
        QTest::newRow("workflow typed as model") << "roboflow" << "space/workflows/flow" << ""
                                                 << "looks like a Workflow";
        QTest::newRow("dot dot") << "roboflow" << "../3" << "" << "must look like";
        QTest::newRow("query in model") << "roboflow" << "a/3?x=1" << "" << "must look like";
        QTest::newRow("workflow needs three") << "roboflow-workflow" << "a/b" << "" << "workspace/workflows";
        QTest::newRow("http without url") << "http" << "" << "" << "address of your server";
        QTest::newRow("http without host") << "http" << "" << "https://" << "address of your server";
        QTest::newRow("http plain remote") << "http" << "" << "http://example.org/x" << "";
        QTest::newRow("other scheme") << "http" << "" << "ftp://example.org/x" << "";
        QTest::newRow("model placeholder") << "http" << "" << "https://example.org/{model}/detect" << "whole address";
    }

    void refusesAnswersThatAreNotUsable()
    {
        QFETCH(QString, service);
        QFETCH(QString, model);
        QFETCH(QString, url);
        QFETCH(QString, message);
        CloudWizard::Answers answers;
        answers.service = service;
        answers.model = model;
        answers.url = url;
        QString error;
        QVERIFY(!CloudWizard::buildManifest(answers, {}, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY2(error.contains(message), qPrintable(error));
    }

    void idsAreValidAndUnique()
    {
        QCOMPARE(CloudWizard::makeId(QStringLiteral("Helmets"), {}), QStringLiteral("helmets"));
        QCOMPARE(CloudWizard::makeId(QStringLiteral("  My Site / Cats & Dogs! "), {}), QStringLiteral("my-site-cats-dogs"));
        QCOMPARE(CloudWizard::makeId(QStringLiteral(".hidden"), {}), QStringLiteral("hidden"));
        QCOMPARE(CloudWizard::makeId(QStringLiteral("Каски"), {}), QStringLiteral("cloud-pack"));
        QCOMPARE(CloudWizard::makeId(QStringLiteral("Helmets"), {QStringLiteral("helmets")}), QStringLiteral("helmets-2"));
        // A folder "Helmets" is the same folder as "helmets" on a case-insensitive file system
        QCOMPARE(CloudWizard::makeId(QStringLiteral("helmets"), {QStringLiteral("Helmets")}), QStringLiteral("helmets-2"));
        QCOMPARE(CloudWizard::makeId(QStringLiteral("Helmets"), {QStringLiteral("helmets"), QStringLiteral("helmets-2")}),
                 QStringLiteral("helmets-3"));
        const QString longId = CloudWizard::makeId(QString(200, QLatin1Char('a')), {});
        QCOMPARE(longId.size(), 64);
        QCOMPARE(CloudWizard::makeId(QString(200, QLatin1Char('a')), {longId}).size(), 64);
        QVERIFY(CloudWizard::makeId(QString(200, QLatin1Char('a')), {longId}) != longId);
    }

    void aBuiltInIdIsNeverReused()
    {
        QString error;
        const auto manifest = CloudWizard::buildManifest(roboflow(), {QStringLiteral("helmets"), QStringLiteral("bundled")}, &error);
        QVERIFY2(manifest, qPrintable(error));
        QCOMPARE(manifest->value(QStringLiteral("id")).toString(), QStringLiteral("helmets-2"));
    }

    void theConsentNamesTheHostTheServerReallyIs_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("host");
        QTest::newRow("userinfo trick") << "https://trusted.com@evil.example/detect" << "evil.example";
        QTest::newRow("port") << "https://example.org:8443/detect" << "example.org:8443";
        QTest::newRow("homograph") << QString::fromUtf8("https://\u0430pple.example/detect") << "xn--pple-43d.example";
        QTest::newRow("upper case") << "https://EXAMPLE.org/detect" << "example.org";
        QTest::newRow("localhost over http") << "http://localhost:8099/detect" << "localhost:8099";
    }

    void theConsentNamesTheHostTheServerReallyIs()
    {
        QFETCH(QString, url);
        QFETCH(QString, host);
        CloudWizard::Answers answers;
        answers.service = QStringLiteral("http");
        answers.url = url;
        QString error;
        const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
        QVERIFY2(manifest, qPrintable(error));
        const auto cloud = CloudModel::fromManifest(manifest->value(QStringLiteral("cloud")).toObject(), &error);
        QVERIFY2(cloud, qPrintable(error));
        QCOMPARE(cloud->host(), host);
    }

    void theModelCannotChangeTheServer()
    {
        for (const QString &model : {QStringLiteral("evil.example/x"), QStringLiteral("a@evil.example/3"), QStringLiteral("a/3#x"),
                                     QStringLiteral("a/%2e%2e"), QStringLiteral("a/b c"), QStringLiteral("./3")}) {
            CloudWizard::Answers answers;
            answers.service = QStringLiteral("roboflow");
            answers.model = model;
            QString error;
            const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
            if (!manifest)
                continue; // refused: fine
            const auto cloud = CloudModel::fromManifest(manifest->value(QStringLiteral("cloud")).toObject(), &error);
            QVERIFY2(cloud && cloud->host() == QStringLiteral("serverless.roboflow.com"), qPrintable(model));
        }
    }

    void classNamesInBothForms_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("expected"); // "id=name"
        QTest::newRow("empty") << "" << QStringList{};
        QTest::newRow("only blanks and comments") << "\n  \n# nothing\n" << QStringList{};
        QTest::newRow("explicit") << "16 = helmet\n17=vest" << QStringList{"16=helmet", "17=vest"};
        QTest::newRow("explicit with comment and spaces") << "# safety gear\n  3 =  hard hat 2  \n\n" << QStringList{"3=hard hat 2"};
        QTest::newRow("names get ids from 0") << "person\nbicycle\n\ncar" << QStringList{"0=person", "1=bicycle", "2=car"};
        QTest::newRow("windows line ends") << "a\r\nb\r\n" << QStringList{"0=a", "1=b"};
        QTest::newRow("id zero") << "0 = first" << QStringList{"0=first"};
        QTest::newRow("name holds an equals sign after the first") << "5 = a=b" << QStringList{"5=a=b"};
        QTest::newRow("plain names may hold an equals sign") << "sensor (a=b)\nsecond" << QStringList{"0=sensor (a=b)", "1=second"};
        QTest::newRow("byte order mark") << QString(QChar(0xFEFF)) + "16 = helmet" << QStringList{"16=helmet"};
        QTest::newRow("byte order mark, names") << QString(QChar(0xFEFF)) + "a\nb" << QStringList{"0=a", "1=b"};
    }

    void classNamesInBothForms()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, expected);
        QString error;
        const auto labels = CloudWizard::parseClassNames(text, &error);
        QVERIFY2(labels, qPrintable(error));
        QStringList got;
        for (auto it = labels->begin(); it != labels->end(); ++it)
            got.append(it.key() + QLatin1Char('=') + it.value().toString());
        got.sort();
        expected.sort();
        QCOMPARE(got, expected);
    }

    void classNamesThatAreRefused_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("message");
        QTest::newRow("mixed forms") << "1 = a\nb" << "line 2: write every class as id = name";
        QTest::newRow("mixed, name first") << "a\n1 = b" << "line 1: write every class as id = name";
        QTest::newRow("one wrong line among explicit ones") << "1 = a\nx = b" << "line 2: write every class as id = name";
        QTest::newRow("negative") << "# c\n-1 = a" << "line 2: the id before = must be a whole number";
        QTest::newRow("empty name") << "1 = \n" << "line 1: the class has no name";
        QTest::newRow("twice") << "1 = a\n\n1 = b" << "line 3: class 1 is named twice";
        QTest::newRow("too big") << QStringLiteral("%1 = a").arg(DetectorConfig::maxClassIndex)
                                 << QStringLiteral("the class id must be below %1").arg(DetectorConfig::maxClassIndex);
        QTest::newRow("id beyond int") << QStringLiteral("99999999999 = a") << "line 1";
    }

    void classNamesThatAreRefused()
    {
        QFETCH(QString, text);
        QFETCH(QString, message);
        QString error;
        QVERIFY(!CloudWizard::parseClassNames(text, &error));
        QVERIFY2(error.contains(message), qPrintable(error));
    }

    void theLargestAllowedIdIsAccepted()
    {
        QString error;
        const auto labels = CloudWizard::parseClassNames(QStringLiteral("%1 = last").arg(DetectorConfig::maxClassIndex - 1), &error);
        QVERIFY2(labels, qPrintable(error));
    }

    void tooManyNamesAreRefused()
    {
        QString text;
        for (int i = 0; i <= DetectorConfig::maxClassIndex; ++i)
            text += QStringLiteral("n%1\n").arg(i);
        QString error;
        QVERIFY(!CloudWizard::parseClassNames(text, &error));
        QVERIFY2(error.contains(QStringLiteral("too many")), qPrintable(error));
    }

    void classNamesReachThePackAndTheLoaderReadsThem()
    {
        CloudWizard::Answers answers = roboflow();
        answers.classNames = QStringLiteral("16 = helmet\n17 = vest");
        QString error;
        const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
        QVERIFY2(manifest, qPrintable(error));

        QTemporaryDir dir;
        QFile out(dir.filePath(QStringLiteral("manifest.json")));
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(*manifest).toJson());
        out.close();
        const auto pack = ModelPack::load(dir.path(), &error);
        QVERIFY2(pack, qPrintable(error));
        QCOMPARE(pack->labels.size(), 2);
        QCOMPARE(pack->labels.value(16).name, QStringLiteral("helmet"));
        QCOMPARE(pack->labels.value(17).name, QStringLiteral("vest"));
    }

    void noClassNamesMeansNoLabelsKey()
    {
        QString error;
        const auto manifest = CloudWizard::buildManifest(roboflow(), {}, &error);
        QVERIFY2(manifest, qPrintable(error));
        QVERIFY(!manifest->contains(QStringLiteral("labels")));
    }

    void aBadClassNamesLineBlocksTheWholePack()
    {
        CloudWizard::Answers answers = roboflow();
        answers.classNames = QStringLiteral("1 = a\n1 = b");
        QString error;
        QVERIFY(!CloudWizard::buildManifest(answers, {}, &error));
        QVERIFY2(error.contains(QStringLiteral("named twice")), qPrintable(error));
        // The message says which field it is about
        QVERIFY2(error.startsWith(QStringLiteral("class names, line 2")), qPrintable(error));
    }

    void theManifestHoldsNoKey()
    {
        CloudWizard::Answers answers = roboflow();
        answers.name = QStringLiteral("Helmets");
        QString error;
        const auto manifest = CloudWizard::buildManifest(answers, {}, &error);
        QVERIFY2(manifest, qPrintable(error));
        const QByteArray json = QJsonDocument(*manifest).toJson();
        QVERIFY(!json.contains(secretKey().toUtf8()));
        QVERIFY(!json.contains("apiKey"));
    }
};

QTEST_GUILESS_MAIN(TestCloudWizard)
#include "tst_cloudwizard.moc"
