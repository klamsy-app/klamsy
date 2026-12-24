// PackManager in a brand with BRAND_CLOUD_PACKS OFF.
#include "cloudrecognizer.h"
#include "onnxdetector.h"
#include "packlibrary.h"
#include "packmanager.h"
#include "uploaddestination.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

static int photosSent = 0;

namespace OnnxDetector {
void setPackDir(const QString &) {}
void preload() {}
void release() {}
}

namespace CloudRecognizer {
Result recognize(const QImage &, const ModelPack &, const QString &, const std::function<bool()> &)
{
    ++photosSent;
    return {};
}
void forgetRefusedKeys() {}
}

namespace UploadDestination {
QImage readImageUpright(const QString &imagePath)
{
    return QImage(imagePath);
}
}

class TestDeviceOnly : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_settings;

    static void writePack(const QString &id, const QByteArray &manifest)
    {
        const QString dir = PackManager::installDir() + QLatin1Char('/') + id;
        QVERIFY(QDir().mkpath(dir));
        for (const auto &[name, content] : {std::pair{QStringLiteral("/manifest.json"), manifest},
                                            std::pair{QStringLiteral("/model.onnx"), QByteArray("x")}}) {
            QFile file(dir + name);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(content);
        }
    }

    static QVariantMap answers()
    {
        return {{QStringLiteral("service"), QStringLiteral("roboflow")},
                {QStringLiteral("name"), QStringLiteral("Server pack")},
                {QStringLiteral("model"), QStringLiteral("project/1")},
                {QStringLiteral("apiKey"), QStringLiteral("key")},
                {QStringLiteral("allowed"), true}};
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("KlamsyTestOrg"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_deviceonly"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settings.path());
        QVERIFY(QSettings().fileName().startsWith(m_settings.path()));
    }

    void init() { QDir(PackManager::installDir()).removeRecursively(); }
    void cleanupTestCase() { QDir(PackManager::installDir()).removeRecursively(); }

    void anInstalledCloudPackIsNotUsed()
    {
        writePack(QStringLiteral("server"),
                  R"({"id":"server","name":"S","cloud":{"service":"roboflow","model":"project/1"}})");
        writePack(QStringLiteral("device"), R"({"id":"device","name":"D","model":"model.onnx"})");
        QSettings().setValue(QStringLiteral("modelPack/active"), QStringLiteral("server"));
        PackManager manager;
        QVERIFY(!manager.packIds().contains(QStringLiteral("server")));
        QVERIFY(manager.packIds().contains(QStringLiteral("device")));
        QVERIFY(manager.activeId() != QLatin1String("server"));
        QVERIFY(!manager.activate(QStringLiteral("server")));
    }

    void aCloudPackCannotBeAdded()
    {
        PackManager manager;
        const QStringList before = manager.packIds();
        QVERIFY(manager.createCloudPack(answers()).contains(QLatin1String("only on the device")));
        QCOMPARE(manager.packIds(), before);
    }

    void aTestPhotoIsNotSent()
    {
        const QString photo = m_settings.filePath(QStringLiteral("photo.png"));
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::gray);
        QVERIFY(image.save(photo));
        PackManager manager;
        QSignalSpy finished(&manager, &PackManager::cloudTestFinished);
        manager.testCloudPack(answers(), QUrl::fromLocalFile(photo).toString());
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.first().first().toBool(), false);
        QCOMPARE(photosSent, 0);
    }
};

QTEST_MAIN(TestDeviceOnly)
#include "tst_deviceonly.moc"
