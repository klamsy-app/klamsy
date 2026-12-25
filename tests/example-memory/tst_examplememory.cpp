#include <QtTest>

#include <cmath>
#include <limits>

#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "examplestore.h"
#include "fakefingerprinter.h"

namespace {
const QString model = QStringLiteral("model-a");
const QString otherModel = QStringLiteral("model-b");
const QRectF box(10, 20, 100, 50);

// A fingerprint at an angle: two of them are alike by the cosine of the angle between them
Fingerprint at(double degrees)
{
    const double radians = qDegreesToRadians(degrees);
    return {float(std::cos(radians)), float(std::sin(radians))};
}

QString photo(int number)
{
    return QStringLiteral("photo%1").arg(number);
}
} // namespace

class ExampleMemoryTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        dir.reset(new QTemporaryDir);
        path = dir->filePath(QStringLiteral("memory.db"));
        error.clear();
        store.reset(new ExampleStore);
        QVERIFY2(store->open(path, &error), qPrintable(error));
        QVERIFY(!store->startedOver());
    }

    void cleanup() { store.reset(); }

    void examplesSurviveReopening()
    {
        QVERIFY2(add({1, 7}, 1, {3, 4}), qPrintable(error));
        reopen();
        const auto found = examples();
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].owner, (ClassRef{1, 7}));
        QCOMPARE(found[0].fingerprint, Fingerprint({0.6f, 0.8f}));
        const auto objects = store->classObjects(&error);
        QVERIFY(objects);
        QCOMPARE(objects->size(), 1);
        QCOMPARE(store->objectOf({1, 7}), std::optional<int>(objects->value({1, 7})));
    }

    void modelsDoNotMix()
    {
        QVERIFY(add({1, 1}, 1, {1, 0}));
        QVERIFY(store->add({1, 1}, photo(1), box, otherModel, {1, 0, 0}, &error));
        QCOMPARE(examples().size(), 1);
        QCOMPARE(examples(otherModel).size(), 1);
        QCOMPARE(examples(otherModel)[0].fingerprint.size(), 3);
        QVERIFY(examples(QStringLiteral("unknown")).isEmpty());
    }

    void unusableFingerprintIsRefused_data()
    {
        QTest::addColumn<Fingerprint>("fingerprint");
        QTest::newRow("empty") << Fingerprint();
        QTest::newRow("zeros") << Fingerprint({0, 0});
        QTest::newRow("not a number") << Fingerprint({1, std::numeric_limits<float>::quiet_NaN()});
        QTest::newRow("infinite") << Fingerprint({1, std::numeric_limits<float>::infinity()});
        QTest::newRow("other length") << Fingerprint({1, 0, 0});
    }

    void unusableFingerprintIsRefused()
    {
        QFETCH(Fingerprint, fingerprint);
        QVERIFY(add({1, 1}, 1, {1, 0}));
        QVERIFY(!add({1, 2}, 2, fingerprint));
        QVERIFY(!error.isEmpty());
        QCOMPARE(examples().size(), 1);
        QVERIFY(!store->objectOf({1, 2}));
    }

    void sameBoxIsRememberedOnce()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(store->add({1, 2}, photo(1), box.adjusted(0.6, 0, 0.004, 0), model, at(90), &error));
        QCOMPARE(owners(), QList<ClassRef>({{1, 2}}));
        // The same photo in another project is another box
        QVERIFY(add({2, 1}, 1, at(0)));
        QCOMPARE(examples().size(), 2);
    }

    void aClassKeepsItsMostVariedExamples()
    {
        // As many different examples as fit, then near copies of the first
        const int most = ExampleStore::maxExamplesPerClass;
        for (int i = 0; i < most; ++i)
            QVERIFY(add({1, 1}, i, at(i * 5)));
        for (int i = 0; i < 10; ++i)
            QVERIFY(add({1, 1}, most + i, at(0.01 * (i + 1))));
        QCOMPARE(examples().size(), most);
        for (int i = 0; i < most; ++i)
            QVERIFY2(closest(at(i * 5)) > 0.99999, qPrintable(QString::number(i)));

        // A new look takes the place of one that adds less
        QVERIFY(add({1, 1}, 100, at(180)));
        QCOMPARE(examples().size(), most);
        QVERIFY(closest(at(180)) > 0.99999);
    }

    void theLimitIsPerClassAndModel()
    {
        const int most = ExampleStore::maxExamplesPerClass;
        for (int i = 0; i <= most; ++i) {
            QVERIFY(add({1, 1}, i, at(i)));
            QVERIFY(add({2, 1}, i, at(i)));
            QVERIFY(store->add({1, 1}, photo(i), box, otherModel, at(i), &error));
        }
        QCOMPARE(owners().count({1, 1}), most);
        QCOMPARE(owners().count({2, 1}), most);
        QCOMPARE(examples(otherModel).size(), most);
    }

    void examplesFollowTheBoxesOfAPhoto()
    {
        const QRectF second = box.translated(200, 0);
        const QRectF third = box.translated(0, 200);
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(store->add({1, 2}, photo(1), second, model, at(30), &error));
        QVERIFY(store->add({1, 3}, photo(1), third, model, at(60), &error));
        QVERIFY(add({1, 4}, 2, at(90)));
        QVERIFY(add({2, 5}, 1, at(90)));

        // The first is as it was but for rounding, the second got another class, the third moved
        QVERIFY(store->keepOnly(1, photo(1), {{box.adjusted(0.9, 0, 0.005, 0), 1}, {second, 9},
                                              {third.translated(5, 0), 3}}, &error));
        QCOMPARE(owners(), QList<ClassRef>({{1, 1}, {1, 4}, {2, 5}}));

        QVERIFY(store->keepOnly(1, photo(1), {}, &error));
        QCOMPARE(owners(), QList<ClassRef>({{1, 4}, {2, 5}}));
    }

    void deletedPhotoIsForgottenInEveryProject()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(store->forgetPhoto(photo(1), &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}}));
    }

    void deletedClassTakesItsExamplesAlong()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(store->forgetClass({1, 1}, std::nullopt, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}}));
        QVERIFY(!store->objectOf({1, 1}));
        QVERIFY(store->objectOf({2, 1}));
    }

    void examplesMoveWithTheBoxesOfADeletedClass()
    {
        const int most = ExampleStore::maxExamplesPerClass;
        for (int i = 0; i < most; ++i) {
            QVERIFY(add({1, 1}, i, at(i)));
            QVERIFY(add({1, 2}, most + i, at(90 + i)));
        }
        QVERIFY(!store->forgetClass({1, 1}, 1, &error));
        QCOMPARE(examples().size(), 2 * most);
        QVERIFY(store->forgetClass({1, 1}, 2, &error));
        QCOMPARE(owners(), QList<ClassRef>(most, {1, 2}));
        // Both kinds are still there
        QVERIFY(closest(at(most / 2)) > 0.999);
        QVERIFY(closest(at(90 + most / 2)) > 0.999);
        // A class without examples yet takes them too
        QVERIFY(store->forgetClass({1, 2}, 3, &error));
        QCOMPARE(owners(), QList<ClassRef>(most, {1, 3}));
    }

    void damagedFileIsSetAsideAndMemoryStartsOver_data()
    {
        QTest::addColumn<bool>("wholeFile");
        QTest::newRow("not a database") << true;
        QTest::newRow("broken inside") << false;
    }

    void damagedFileIsSetAsideAndMemoryStartsOver()
    {
        QFETCH(bool, wholeFile);
        for (int i = 0; i < 50; ++i)
            QVERIFY(add({1, i}, i, at(i)));
        store.reset();
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        const qint64 firstPage = 4096;
        QVERIFY(file.size() > 2 * firstPage);
        file.seek(wholeFile ? 0 : firstPage);
        file.write(QByteArray(int(file.size() - file.pos()), 'x'));
        file.close();

        store.reset(new ExampleStore);
        QVERIFY2(store->open(path, &error), qPrintable(error));
        QVERIFY(store->startedOver());
        QVERIFY(QFile::exists(path + QStringLiteral(".damaged")));
        QVERIFY(examples().isEmpty());
        QVERIFY(add({1, 1}, 1, at(0)));
        reopen();
        QVERIFY(!store->startedOver());
        QCOMPARE(examples().size(), 1);
    }

    void fileOfANewerVersionIsLeftAlone()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        store.reset();
        setVersion(ExampleStore::schemaVersion + 1);
        ExampleStore newer;
        QVERIFY(!newer.open(path, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFile::exists(path + QStringLiteral(".damaged")));
        setVersion(ExampleStore::schemaVersion);
        reopen();
        QCOMPARE(examples().size(), 1);
    }

    void aPlaceThatCannotBeOpenedIsAnError()
    {
        ExampleStore elsewhere;
        QVERIFY(!elsewhere.open(dir->filePath(QStringLiteral("missing/memory.db")), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!elsewhere.startedOver());
    }

    void aModelBehindTheInterfaceFillsTheMemory()
    {
        QImage image(100, 50, QImage::Format_RGB32);
        image.fill(Qt::red);
        FakeFingerprinter fake;
        Fingerprinter &fingerprinter = fake;
        QVERIFY(store->add({1, 1}, photo(1), QRectF(0, 0, 40, 40), fingerprinter.modelId(),
                           fingerprinter.fingerprint(image, QRectF(0, 0, 40, 40)), &error));
        QCOMPARE(examples(fingerprinter.modelId())[0].fingerprint, Fingerprint({1, 0, 0}));
        QVERIFY(fingerprinter.fingerprint(image, QRectF(200, 200, 10, 10)).isEmpty());
    }

private:
    bool add(const ClassRef &owner, int photoNumber, const Fingerprint &fingerprint)
    {
        return store->add(owner, photo(photoNumber), box, model, fingerprint, &error);
    }

    QList<ExampleStore::Example> examples(const QString &modelId = model)
    {
        const auto found = store->examples(modelId, &error);
        return found ? *found : QList<ExampleStore::Example>();
    }

    QList<ClassRef> owners()
    {
        QList<ClassRef> list;
        for (const auto &example : examples())
            list.append(example.owner);
        return list;
    }

    double closest(const Fingerprint &fingerprint)
    {
        double best = -1;
        for (const auto &example : examples())
            best = std::max(best, similarity(example.fingerprint, fingerprint));
        return best;
    }

    void reopen()
    {
        store.reset(new ExampleStore);
        QVERIFY2(store->open(path, &error), qPrintable(error));
    }

    void setVersion(int version)
    {
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("version"));
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec(QStringLiteral("PRAGMA user_version = %1").arg(version)));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("version"));
    }

    std::unique_ptr<QTemporaryDir> dir;
    std::unique_ptr<ExampleStore> store;
    QString path;
    QString error;
};

QTEST_GUILESS_MAIN(ExampleMemoryTest)
#include "tst_examplememory.moc"
