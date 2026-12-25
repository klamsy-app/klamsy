#include <QtTest>

#include <atomic>
#include <cmath>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>

#include "fingerprintmodel.h"
#include "fingerprintqueue.h"
#include "onnxfingerprinter.h"
#include "tinymodel.h"

namespace {
constexpr int size = 8;
const QString modelFile = QStringLiteral("tiny.onnx");

// Reports what it is asked and waits for the test
class SlowFingerprinter : public Fingerprinter
{
public:
    QString modelId() const override { return QStringLiteral("slow"); }
    ExampleMatch::Scale scale() const override { return {}; }
    Fingerprint fingerprint(const QImage &, const QRectF &box) override
    {
        mostAtOnce = std::max(mostAtOnce.load(), ++atOnce);
        thread = QThread::currentThread();
        ++started;
        go.acquire();
        --atOnce;
        return {float(box.x())};
    }

    static inline std::atomic_int atOnce, mostAtOnce, started;
    static inline std::atomic<QThread *> thread;
    static inline QSemaphore go;
};
} // namespace

class FingerprintModelTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        dir.reset(new QTemporaryDir);
        error.clear();
        writeModel(TinyModel::averageColour(size));
    }

    void theDescriptionIsRead()
    {
        const auto model = load();
        QVERIFY2(model, qPrintable(error));
        QCOMPARE(model->inputSize, size);
        QCOMPARE(model->mean[2], 0.25f);
        QCOMPARE(model->std[0], 0.5f);
        QCOMPARE(model->pad[1], 20.0f);
        QCOMPARE(model->scale.minConfidence, 0.4);
        QCOMPARE(model->scale.minOtherConfidence, 0.2);
        QCOMPARE(model->scale.otherProjectLead, 0.1);
        QCOMPARE(model->scale.chances.size(), 2);
        QCOMPARE(model->scale.chances[1].chance, 0.7);
        QCOMPARE(model->scale.otherChances.size(), 1);
        QCOMPARE(model->id.size(), 16);
    }

    void aDescriptionThatMakesNoSenseIsRefused_data()
    {
        QTest::addColumn<QString>("part"); // "" for the top level
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        const auto row = [](const char *name, const char *part, const char *key, const QJsonValue &value) {
            QTest::newRow(name) << QString::fromUtf8(part) << QString::fromUtf8(key) << value;
        };
        row("no model", "", "model", QJsonValue());
        row("model elsewhere", "", "model", "../tiny.onnx");
        row("no such model", "", "model", "other.onnx");
        row("no checksum", "", "sha256", QJsonValue());
        row("not a checksum", "", "sha256", QString(64, QLatin1Char('x')));
        row("no size", "input", "size", QJsonValue());
        row("negative size", "input", "size", -1);
        row("huge size", "input", "size", 100000);
        row("no mean", "input", "mean", QJsonValue());
        row("two means", "input", "mean", QJsonArray{0, 0});
        row("mean of words", "input", "mean", QJsonArray{"a", "b", "c"});
        row("zero std", "input", "std", QJsonArray{1, 0, 1});
        row("no pad", "input", "pad", QJsonValue());
        row("no threshold", "matching", "minConfidence", QJsonValue());
        row("no threshold for others", "matching", "minOtherConfidence", QJsonValue());
        row("no chances for others", "matching", "otherChances", QJsonValue());
        row("threshold in percent", "matching", "minConfidence", 40);
        row("no lead", "matching", "otherProjectLead", QJsonValue());
        row("no chances", "matching", "chances", QJsonArray());
        row("falling chances", "matching", "chances", QJsonArray{QJsonArray{0.4, 0.5}, QJsonArray{0.5, 0.4}});
        row("chances out of order", "matching", "chances", QJsonArray{QJsonArray{0.5, 0.3}, QJsonArray{0.4, 0.4}});
    }

    void aDescriptionThatMakesNoSenseIsRefused()
    {
        QFETCH(QString, part);
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QVERIFY(load());
        QJsonObject root = description();
        if (part.isEmpty()) {
            root[key] = value;
        } else {
            QJsonObject inner = root[part].toObject();
            inner[key] = value;
            root[part] = inner;
        }
        write(FingerprintModel::descriptionFile(), QJsonDocument(root).toJson());
        QVERIFY(!load());
        QVERIFY(!error.isEmpty());
        QVERIFY(!OnnxFingerprinter::open(dir->path(), &error));
    }

    void withoutFilesThereIsNoModel()
    {
        QVERIFY(!OnnxFingerprinter::open(dir->filePath(QStringLiteral("missing")), &error));
        QVERIFY(!error.isEmpty());
        write(FingerprintModel::descriptionFile(), "{ not json");
        QVERIFY(!OnnxFingerprinter::open(dir->path(), &error));
        write(FingerprintModel::descriptionFile(), "[]");
        QVERIFY(!OnnxFingerprinter::open(dir->path(), &error));
    }

    void theIdChangesWithWhatChangesTheNumbers()
    {
        const QString id = load()->id;
        QCOMPARE(load()->id, id);

        QJsonObject other = description();
        QJsonObject matching = other[QStringLiteral("matching")].toObject();
        matching[QStringLiteral("minConfidence")] = 0.5;
        other[QStringLiteral("matching")] = matching;
        write(FingerprintModel::descriptionFile(), QJsonDocument(other).toJson());
        QCOMPARE(load()->id, id); // the same fingerprints, judged differently

        QJsonObject input = other[QStringLiteral("input")].toObject();
        input[QStringLiteral("pad")] = QJsonArray{0, 0, 0};
        other[QStringLiteral("input")] = input;
        write(FingerprintModel::descriptionFile(), QJsonDocument(other).toJson());
        QVERIFY(load()->id != id);

        writeModel(TinyModel::averageColour(size) + TinyModel::block(2, "another file"));
        QVERIFY(load()->id != id);
    }

    // Made with Pillow: crop, paste into the middle of a square, resize with BICUBIC
    void thePictureIsPreparedAsPillowDoes_data()
    {
        QTest::addColumn<int>("target");
        QTest::addColumn<QList<int>>("expected");
        QTest::newRow("smaller") << 3 << QList<int>{
            28, 56, 83, 57, 128, 199, 28, 56, 83,
            7, 7, 7, 84, 84, 84, 83, 83, 83,
            36, 66, 91, 123, 155, 130, 72, 26, 56};
        QTest::newRow("larger") << 8 << QList<int>{
            8, 7, 5, 3, 1, 0, 0, 0, 21, 27, 39, 49, 59, 68, 79, 86,
            38, 55, 85, 111, 136, 162, 191, 208, 38, 55, 85, 111, 137, 163, 192, 209,
            38, 55, 85, 111, 137, 163, 192, 209, 38, 55, 85, 111, 136, 162, 191, 208,
            21, 27, 39, 49, 59, 68, 79, 86, 8, 7, 5, 3, 1, 0, 0, 0,
            21, 21, 21, 21, 21, 21, 21, 21, 8, 8, 8, 8, 8, 8, 8, 8,
            2, 2, 2, 2, 2, 2, 2, 2, 52, 52, 52, 52, 52, 52, 52, 52,
            112, 112, 112, 112, 112, 112, 112, 112, 161, 161, 161, 161, 161, 161, 161, 161,
            79, 79, 79, 79, 79, 79, 79, 79, 10, 10, 10, 10, 10, 10, 10, 10,
            30, 29, 27, 25, 23, 22, 20, 19, 27, 33, 44, 53, 62, 71, 89, 102,
            37, 54, 81, 105, 130, 153, 174, 185, 92, 118, 156, 180, 211, 234, 131, 51,
            169, 148, 127, 149, 183, 206, 103, 23, 237, 134, 5, 23, 56, 80, 100, 112,
            116, 69, 10, 16, 29, 38, 56, 69, 15, 23, 32, 31, 29, 27, 25, 24};
    }

    void thePictureIsPreparedAsPillowDoes()
    {
        QFETCH(int, target);
        QFETCH(QList<int>, expected);
        QImage photo(7, 4, QImage::Format_RGB888);
        for (int y = 0; y < photo.height(); ++y) {
            for (int x = 0; x < photo.width(); ++x)
                photo.setPixelColor(x, y, QColor(x * 40, y * 80, (x * 37 + y * 91) % 256));
        }
        auto model = *load();
        model.inputSize = target;
        model.pad = {10, 20, 30};
        const std::vector<float> input = model.inputOf(photo, QRectF(1, 0, 5, 3));
        QCOMPARE(qsizetype(input.size()), expected.size());
        const size_t plane = size_t(target) * size_t(target);
        for (size_t i = 0; i < input.size(); ++i) {
            const size_t c = i / plane;
            const double colour = (input[i] * model.std[c] + model.mean[c]) * 255;
            QVERIFY2(std::abs(colour - expected[qsizetype(i)]) < 0.01,
                     qPrintable(QStringLiteral("%1: %2, not %3").arg(i).arg(colour).arg(expected[qsizetype(i)])));
        }
    }

    void aBoxIsCutToThePhoto()
    {
        const auto model = load();
        const QImage photo = red(20, 10);
        QCOMPARE(model->inputOf(photo, QRectF(-50, -50, 1e12, 1e12)), model->inputOf(photo, QRectF(0, 0, 20, 10)));
        QVERIFY(!model->inputOf(photo, QRectF(19.9, 9.9, 5, 5)).empty());
        QVERIFY(model->inputOf(photo, QRectF(30, 0, 5, 5)).empty());
        QVERIFY(model->inputOf(photo, QRectF()).empty());
        QVERIFY(model->inputOf(QImage(), QRectF(0, 0, 5, 5)).empty());
        QVERIFY(model->inputOf(photo, QRectF(qQNaN(), 0, 5, 5)).empty());
    }

    void theModelRuns()
    {
        const auto fingerprinter = OnnxFingerprinter::open(dir->path(), &error);
        QVERIFY2(fingerprinter, qPrintable(error));
        QCOMPARE(fingerprinter->modelId(), load()->id);
        QCOMPARE(fingerprinter->scale().minConfidence, 0.4);
        const Fingerprint found = fingerprinter->fingerprint(red(20, 20), QRectF(2, 2, 10, 10));
        QCOMPARE(found.size(), 3);
        QVERIFY(std::abs(found[0] - 1.0f) < 1e-4f);  // (1 - 0.5) / 0.5
        QVERIFY(std::abs(found[1] + 1.0f) < 1e-4f);  // (0 - 0.5) / 0.5
        QVERIFY(std::abs(found[2] + 0.5f) < 1e-4f);  // (0 - 0.25) / 0.5
        QVERIFY(fingerprinter->fingerprint(red(20, 20), QRectF(50, 50, 10, 10)).isEmpty());
        QVERIFY(!fingerprinter->fingerprint(red(20, 20), QRectF(2, 2, 10, 10)).isEmpty());
    }

    void aModelThatCannotBeUsedGivesNothing_data()
    {
        QTest::addColumn<QByteArray>("file");
        QTest::addColumn<QString>("output");
        const QByteArray good = TinyModel::averageColour(size);
        const QByteArray picture = TinyModel::tensor("picture", {1, 3, size, size});
        QTest::newRow("empty") << QByteArray() << QString();
        QTest::newRow("not a model") << QByteArray(1000, 'x') << QString();
        QTest::newRow("cut short") << good.left(good.size() / 2) << QString();
        QTest::newRow("other input size") << TinyModel::averageColour(size + 1) << QString();
        QTest::newRow("no such output") << good << QStringLiteral("elsewhere");
        QTest::newRow("a picture as output") << TinyModel::make("Relu", picture, TinyModel::tensor("result", {1, 3, size, size}))
                                             << QString();
        QTest::newRow("a list as input") << TinyModel::make("SequenceLength", TinyModel::sequence("picture"),
                                                            TinyModel::tensor("result", {}, 7))
                                         << QString();
        QTest::newRow("a list as output") << TinyModel::make("SequenceConstruct", picture, TinyModel::sequence("result"))
                                          << QString();
        QTest::newRow("unknown operation") << TinyModel::make("NoSuchThing", picture, TinyModel::tensor("result", {1, 3}))
                                           << QString();
        QTest::newRow("numbers of another type")
            << TinyModel::make("GlobalAveragePool", TinyModel::tensor("picture", {1, 3, size, size}, 11),
                               TinyModel::tensor("result", {1, 3, 1, 1}, 11))
            << QString();
    }

    void aModelThatCannotBeUsedGivesNothing()
    {
        QFETCH(QByteArray, file);
        QFETCH(QString, output);
        writeModel(file, output);
        const auto fingerprinter = OnnxFingerprinter::open(dir->path(), &error);
        QVERIFY2(fingerprinter, qPrintable(error));
        for (int i = 0; i < 2; ++i)
            QVERIFY(fingerprinter->fingerprint(red(20, 20), QRectF(2, 2, 10, 10)).isEmpty());
    }

    void numbersThatAreNotFiniteAreNoFingerprint()
    {
        // The logarithm of a colour below the mean
        writeModel(TinyModel::make("Log", TinyModel::tensor("picture", {1, 3, 1, 1}),
                                   TinyModel::tensor("result", {1, 3, 1, 1})), QString(), 1);
        const auto fingerprinter = OnnxFingerprinter::open(dir->path(), &error);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("not finite")));
        QVERIFY(fingerprinter->fingerprint(red(20, 20), QRectF(2, 2, 10, 10)).isEmpty());
        QImage white(20, 20, QImage::Format_RGB32);
        white.fill(Qt::white);
        QCOMPARE(fingerprinter->fingerprint(white, QRectF(2, 2, 10, 10)).size(), 3);
    }

    void aFileThatIsNotTheDescribedOneIsNotUsed()
    {
        const auto fingerprinter = OnnxFingerprinter::open(dir->path(), &error);
        // Works by itself, but its fingerprints would be kept under the id of the other
        write(modelFile, TinyModel::averageColour(size) + TinyModel::block(2, "another file"));
        QVERIFY(fingerprinter->fingerprint(red(20, 20), QRectF(2, 2, 10, 10)).isEmpty());
    }

    void boxesAreDoneOneAtATimeOffTheCallersThread()
    {
        SlowFingerprinter::started = 0;
        SlowFingerprinter::mostAtOnce = 0;
        FingerprintQueue queue(std::make_unique<SlowFingerprinter>());
        QList<QFuture<Fingerprint>> answers;
        for (int i = 0; i < 4; ++i)
            answers.append(queue.request(red(4, 4), QRectF(i, 0, 1, 1)));
        QTRY_COMPARE(SlowFingerprinter::started.load(), 1);
        QVERIFY(!answers[0].isFinished());
        SlowFingerprinter::go.release(4);
        for (int i = 0; i < 4; ++i)
            QCOMPARE(answers[i].result(), Fingerprint({float(i)}));
        QCOMPARE(SlowFingerprinter::mostAtOnce.load(), 1);
        QVERIFY(SlowFingerprinter::thread.load() != QThread::currentThread());
    }

    void aClosedQueueAnswersEveryRequest()
    {
        SlowFingerprinter::started = 0;
        auto queue = std::make_unique<FingerprintQueue>(std::make_unique<SlowFingerprinter>());
        auto first = queue->request(red(4, 4), QRectF(7, 0, 1, 1));
        auto second = queue->request(red(4, 4), QRectF(8, 0, 1, 1));
        QTRY_COMPARE(SlowFingerprinter::started.load(), 1);
        QThread *closing = QThread::create([&] { queue.reset(); });
        closing->start();
        QTest::qWait(50);
        SlowFingerprinter::go.release();
        QVERIFY(closing->wait(5000));
        delete closing;
        QCOMPARE(first.result(), Fingerprint({7.0f}));
        QVERIFY(second.result().isEmpty());
        QCOMPARE(SlowFingerprinter::started.load(), 1);
    }

    void withoutAModelEveryAnswerIsEmpty()
    {
        FingerprintQueue queue(OnnxFingerprinter::open(dir->filePath(QStringLiteral("missing")), &error));
        QVERIFY(!queue.model());
        QVERIFY(queue.request(red(4, 4), QRectF(0, 0, 4, 4)).result().isEmpty());
    }

    // docs/reference/fingerprint-model.md, "Checking a model"
    void fingerprintsMatchTheReference()
    {
        const QDir reference(qEnvironmentVariable("KLAMSY_FINGERPRINT_REFERENCE"));
        if (qEnvironmentVariableIsEmpty("KLAMSY_FINGERPRINT_REFERENCE"))
            QSKIP("KLAMSY_FINGERPRINT_REFERENCE names no folder");
        const auto fingerprinter = OnnxFingerprinter::open(reference.path(), &error);
        QVERIFY2(fingerprinter, qPrintable(error));
        QFile file(reference.filePath(QStringLiteral("reference.json")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonArray entries = QJsonDocument::fromJson(file.readAll()).array();
        QVERIFY(!entries.isEmpty());
        QList<double> cosines;
        for (const QJsonValue &entry : entries) {
            const QImage photo(reference.filePath(entry[QLatin1String("photo")].toString()));
            const QJsonArray box = entry[QLatin1String("box")].toArray();
            Fingerprint expected;
            for (const QJsonValue &value : entry[QLatin1String("fingerprint")].toArray())
                expected.append(float(value.toDouble()));
            const auto found = unitLength(fingerprinter->fingerprint(
                photo, QRectF(box[0].toDouble(), box[1].toDouble(), box[2].toDouble(), box[3].toDouble())));
            const auto wanted = unitLength(expected);
            QVERIFY(found && wanted && found->size() == wanted->size());
            cosines.append(similarity(*found, *wanted));
        }
        std::sort(cosines.begin(), cosines.end());
        qInfo() << cosines.size() << "boxes, cosine: lowest" << cosines.first() << "median" << cosines[cosines.size() / 2];
        QVERIFY(cosines.first() >= 0.99);
    }

private:
    static QImage red(int width, int height)
    {
        QImage image(width, height, QImage::Format_RGB32);
        image.fill(Qt::red);
        return image;
    }

    std::optional<FingerprintModel> load() { return FingerprintModel::load(dir->path(), &error); }

    void write(const QString &name, const QByteArray &content)
    {
        QFile file(dir->filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(content);
    }

    QJsonObject description()
    {
        QFile file(dir->filePath(FingerprintModel::descriptionFile()));
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    }

    void writeModel(const QByteArray &content, const QString &output = QString(), int inputSize = size)
    {
        write(modelFile, content);
        const QString checksum =
            QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
        const QJsonObject root{
            {"model", modelFile},
            {"sha256", checksum},
            {"output", output},
            {"input", QJsonObject{{"size", inputSize},
                                  {"mean", QJsonArray{0.5, 0.5, 0.25}},
                                  {"std", QJsonArray{0.5, 0.5, 0.5}},
                                  {"pad", QJsonArray{10, 20, 30}}}},
            {"matching", QJsonObject{{"minConfidence", 0.4},
                                     {"minOtherConfidence", 0.2},
                                     {"otherProjectLead", 0.1},
                                     {"otherChances", QJsonArray{QJsonArray{0.4, 0.2}}},
                                     {"chances", QJsonArray{QJsonArray{0.4, 0.3}, QJsonArray{0.65, 0.7}}}}}};
        write(FingerprintModel::descriptionFile(), QJsonDocument(root).toJson());
    }

    std::unique_ptr<QTemporaryDir> dir;
    QString error;
};

QTEST_GUILESS_MAIN(FingerprintModelTest)
#include "tst_fingerprintmodel.moc"
