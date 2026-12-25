#include <QtTest>

#include <cmath>
#include <limits>

#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "examplematch.h"
#include "examplestore.h"
#include "fakefingerprinter.h"
#include "objectlinks.h"
#include "projectstore.h"

namespace {
const QString model = QStringLiteral("model-a");
const QString otherModel = QStringLiteral("model-b");
const QRectF box(10, 20, 100, 50);
// The numbers of docs/reference/fingerprint-model.md
const ExampleMatch::Scale measured{0.46, 0.30, 0.10,
                                   {{0.475, 0.50}, {0.525, 0.53}, {0.575, 0.60}, {0.65, 0.68}, {0.75, 0.76}, {1.0, 0.82}},
                                   {{0.275, 0.05}, {0.375, 0.10}, {0.475, 0.17}, {0.575, 0.23}, {0.675, 0.35}}};

// A fingerprint at an angle: two of them are alike by the cosine of the angle between them
Fingerprint at(double degrees)
{
    const double radians = qDegreesToRadians(degrees);
    return {float(std::cos(radians)), float(std::sin(radians))};
}

// A fingerprint this similar to at(0)
Fingerprint alike(double similarity)
{
    return at(qRadiansToDegrees(std::acos(similarity)));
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
        const QRectF saved = box.adjusted(0.6, 0, 0.004, 0);
        QVERIFY(store->add({1, 1}, photo(1), saved, model, at(90), &error));
        QCOMPARE(owners(), QList<ClassRef>({{1, 1}}));
        QVERIFY(closest(at(90)) > 0.99999);
        // The box gets another class
        QVERIFY(store->add({1, 2}, photo(1), saved, model, at(90), &error));
        QVERIFY(store->keepOnly(1, photo(1), {{saved, 2}}, &error));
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

    void examplesOfADeletedProjectGo()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({1, 2}, 2, at(10)));
        QVERIFY(add({2, 1}, 1, at(20)));
        QVERIFY(store->setDifferent({1, 7}, {2, 1}, &error)); // a class without examples
        QVERIFY(store->forgetProject(1, std::nullopt, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}}));
        QCOMPARE(store->classObjects(&error)->size(), 1);
        QVERIFY(!store->areDifferent({1, 7}, {2, 1}));
        QVERIFY(store->forgetProject(9, std::nullopt, &error)); // nothing is known about it
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}}));
    }

    void examplesFollowTheBoxesOfADeletedProject()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({1, 2}, 2, at(10)));
        QVERIFY(add({1, 3}, 3, at(20))); // its class has no number there
        QVERIFY(store->add({1, 1}, photo(1), box, otherModel, {1, 0, 0}, &error));
        QVERIFY(add({2, 1}, 4, at(30)));
        const QHash<int, int> numbers{{1, 2}, {2, 1}};
        QVERIFY(!store->forgetProject(1, ExampleStore::ProjectMove{1, numbers}, &error));
        QCOMPARE(owners().size(), 4);
        QVERIFY(store->forgetProject(1, ExampleStore::ProjectMove{2, numbers}, &error));
        // The numbers cross over: 1 became 2 and 2 became 1
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}, {2, 2}, {2, 1}}));
        QCOMPARE(examples(otherModel)[0].owner, (ClassRef{2, 2}));
        QVERIFY(store->objectOf({2, 2}));
        QVERIFY(!store->objectOf({1, 1}));
        // They are examples of the photo's boxes there
        QVERIFY(store->keepOnly(2, photo(1), {{box, 2}}, &error));
        QCOMPARE(owners().size(), 3);
        QVERIFY(store->keepOnly(2, photo(1), {}, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}, {2, 1}}));
    }

    void aBoxBothProjectsRememberIsKeptOnce()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(store->add({1, 1}, photo(1), box.translated(50, 0), model, at(10), &error));
        QVERIFY(store->add({2, 5}, photo(1), box.translated(1, 0), model, at(1), &error));
        QVERIFY(store->forgetProject(1, ExampleStore::ProjectMove{2, {{1, 5}}}, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 5}, {2, 5}}));
        // The one that was there stays, though the other is older
        QVERIFY(closest(at(1)) > 0.99999);
        QVERIFY(closest(at(0)) < 0.99999);
        // Examples added later are still told apart from the moved ones
        QVERIFY(add({2, 5}, 2, at(90)));
        QCOMPARE(owners().size(), 3);
    }

    void aClassThatTakesExamplesKeepsItsOwnOfTheSameBox()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({1, 2}, 1, at(1)));
        QVERIFY(store->forgetClass({1, 1}, 2, &error));
        QCOMPARE(owners(), QList<ClassRef>({{1, 2}}));
        QVERIFY(closest(at(1)) > 0.99999);
    }

    void aBoxTheProjectsNameDifferentlyKeepsBothExamples()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 5}, 1, at(0)));
        QVERIFY(store->forgetProject(1, ExampleStore::ProjectMove{2, {{1, 1}}}, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 5}, {2, 1}}));
        QVERIFY(store->keepOnly(2, photo(1), {{box, 1}, {box, 5}}, &error));
        QCOMPARE(owners().size(), 2);
        // Saving one of them again leaves the other
        QVERIFY(add({2, 1}, 1, at(0)));
        QCOMPARE(owners().size(), 2);
        QVERIFY(owners().contains(ClassRef{2, 5}));
        // Two classes of one box become one: here when a class is deleted
        QVERIFY(store->forgetClass({2, 1}, 5, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 5}}));
        // and here when a project is
        QVERIFY(add({2, 1}, 1, at(0)));
        QVERIFY(store->forgetProject(2, ExampleStore::ProjectMove{3, {{1, 7}, {5, 7}}}, &error));
        QCOMPARE(owners(), QList<ClassRef>({{3, 7}}));
    }

    void aClassThatTakesExamplesKeepsNoMoreThanItMay()
    {
        const int most = ExampleStore::maxExamplesPerClass;
        for (int i = 0; i < most; ++i) {
            QVERIFY(add({1, 1}, i, at(i)));
            QVERIFY(add({2, 1}, most + i, at(90 + i)));
        }
        QVERIFY(store->forgetProject(1, ExampleStore::ProjectMove{2, {{1, 1}}}, &error));
        QCOMPARE(owners(), QList<ClassRef>(most, {2, 1}));
    }

    void linksOfADeletedProjectAreNotPassedOn()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(add({3, 1}, 3, at(0)));
        QVERIFY(store->link({1, 1}, {3, 1}, &error));
        QVERIFY(store->setDifferent({1, 1}, {4, 1}, &error));
        QVERIFY(store->forgetProject(1, ExampleStore::ProjectMove{2, {{1, 1}}}, &error));
        QVERIFY(linked({2, 1}).isEmpty());
        QVERIFY(linked({3, 1}).isEmpty());
        // What was said about the object still holds for the class that was linked to it
        QVERIFY(store->areDifferent({3, 1}, {4, 1}));
        QVERIFY(!store->areDifferent({2, 1}, {4, 1}));
    }

    void aProjectThatCannotBeForgottenStaysWhole()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        edit(QStringLiteral("DROP TABLE DifferentClasses"));
        QVERIFY(!store->forgetProject(1, ExampleStore::ProjectMove{2, {{1, 1}}}, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(owners(), QList<ClassRef>({{1, 1}}));
    }

    void aSavedBoxIsNotComparedWithItself()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(store->add({1, 2}, photo(1), box.translated(50, 0), model, at(1), &error));
        QVERIFY(add({1, 3}, 2, at(2)));
        QVERIFY(add({2, 4}, 1, at(3)));
        const auto left = [&](const ExampleStore::SavedBox &saved) {
            QList<ClassRef> refs;
            const auto found = store->examples(model, &error, saved);
            for (const auto &example : found.value_or(QList<ExampleStore::Example>()))
                refs.append(example.owner);
            return refs;
        };
        // Another box of the photo, the same place in another photo, and the same box in
        // another project stay
        const QList<ClassRef> others{{1, 2}, {1, 3}, {2, 4}};
        QCOMPARE(left({1, photo(1), box}), others);
        QCOMPARE(left({1, photo(1), box.translated(1, 0)}), others);
        QCOMPARE(left({1, photo(1), box.translated(5, 0)}).size(), 4);
        QCOMPARE(examples().size(), 4);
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

    void fileOfANewerVersionIsLeftAlone_data()
    {
        QTest::addColumn<bool>("readable");
        QTest::newRow("of the same shape") << true;
        QTest::newRow("this app cannot read") << false;
    }

    void fileOfANewerVersionIsLeftAlone()
    {
        QFETCH(bool, readable);
        QVERIFY(add({1, 1}, 1, at(0)));
        store.reset();
        setVersion(ExampleStore::schemaVersion + 1);
        QByteArray content;
        if (!readable) {
            // The first page holds the version and the tables' descriptions; the rest is spoiled
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadWrite));
            file.seek(4096);
            file.write(QByteArray(int(file.size() - file.pos()), 'x'));
            file.seek(0);
            content = file.readAll();
        }
        ExampleStore newer;
        QVERIFY(!newer.open(path, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFile::exists(path + QStringLiteral(".damaged")));
        if (!readable) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), content);
            return;
        }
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

    void onlyNamesAlikeEnoughAreOffered()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup")};
        QCOMPARE(offered(alike(0.461), known), QStringList({"cup"}));
        QVERIFY(offered(alike(0.459), known).isEmpty());
        QVERIFY(offered(at(180), known).isEmpty());
        QVERIFY(offered({}, known).isEmpty());
        QVERIFY(offered({1, 0, 0}, known).isEmpty());
        QVERIFY(offered(at(0), {}).isEmpty());
    }

    void aLeadOverTheSecondNameAddsConfidence()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({1, 2}, 2, at(180)));
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({1, 2}, "fork")};
        // 0.3 alike to one, -0.3 to the other: too little by itself, clear enough by comparison
        const auto found = suggest(alike(0.3), known);
        QCOMPARE(names(found), QStringList({"cup"}));
        QVERIFY(std::abs(found[0].confidence - 0.9) < 1e-5);
        QVERIFY(suggest(alike(0.3), {known[0]}).isEmpty());
        // As like the one as the other: both, and neither for sure
        const auto torn = suggest(at(0), {named({1, 1}, "cup"), named({1, 2}, "fork"), named({1, 3}, "jug")});
        QCOMPARE(names(torn), QStringList({"cup"}));
        QVERIFY(add({1, 3}, 3, at(0)));
        const auto tie = suggest(at(0), {named({1, 1}, "cup"), named({1, 3}, "jug")});
        QCOMPARE(names(tie), QStringList({"cup", "jug"}));
        QCOMPARE(tie[0].confidence, tie[1].confidence);
        QVERIFY(tie[0].chance > tie[1].chance);
    }

    void anObjectScoresByItsThreeClosestExamples()
    {
        // The closest example of all is a stray one of "fork"; three of "cup" are nearly as close
        for (int i = 0; i < 3; ++i)
            QVERIFY(add({1, 1}, i, at(20 + i)));
        QVERIFY(add({1, 1}, 3, at(170))); // a fourth does not count
        QVERIFY(add({1, 2}, 4, at(5)));
        QVERIFY(add({1, 2}, 5, at(-80)));
        QVERIFY(add({1, 2}, 6, at(-85)));
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({1, 2}, "fork")};
        const auto found = suggest(at(0), known);
        QCOMPARE(found[0].named.name, QStringLiteral("cup"));
        const auto cosine = [](double degrees) { return std::cos(qDegreesToRadians(degrees)); };
        const double cup = (cosine(20) + cosine(21) + cosine(22)) / 3;
        const double fork = (cosine(5) + cosine(80) + cosine(85)) / 3;
        QVERIFY(std::abs(found[0].confidence - (cosine(5) + cup - fork)) < 1e-5);
        if (found.size() > 1)
            QVERIFY(std::abs(found[1].confidence - (cosine(5) + fork - cup)) < 1e-5);
    }

    void aClassWithFewExamplesScoresByThoseItHas()
    {
        QVERIFY(add({1, 1}, 1, at(10)));
        QVERIFY(add({1, 2}, 2, at(20)));
        QVERIFY(add({1, 2}, 3, at(30)));
        for (int i = 0; i < 3; ++i)
            QVERIFY(add({1, 3}, 10 + i, at(40 + i)));
        QCOMPARE(offered(at(0), {named({1, 1}, "one"), named({1, 2}, "two"), named({1, 3}, "three")}),
                 QStringList({"one", "two", "three"}));
        QCOMPARE(offered(at(45), {named({1, 1}, "one"), named({1, 2}, "two"), named({1, 3}, "three")}),
                 QStringList({"three", "two", "one"}));
    }

    void theChanceShownIsTheMeasuredOne_data()
    {
        QTest::addColumn<double>("similarity");
        QTest::addColumn<int>("percent");
        QTest::newRow("just enough") << 0.461 << 50;
        QTest::newRow("0.575") << 0.575 << 60;
        QTest::newRow("between points") << 0.70 << 72;
        QTest::newRow("the same picture is not certain") << 1.0 << 82;
    }

    void theChanceShownIsTheMeasuredOne()
    {
        QFETCH(double, similarity);
        QFETCH(int, percent);
        QVERIFY(add({1, 1}, 1, at(0)));
        const auto found = suggest(alike(similarity), {named({1, 1}, "cup")});
        QCOMPARE(found.size(), 1);
        QCOMPARE(qRound(found[0].chance * 100), percent);
    }

    void atMostThreeNamesTheMostAlikeFirst()
    {
        QList<ExampleMatch::NamedClass> known;
        for (int i = 0; i < 5; ++i) {
            QVERIFY(add({1, i}, i, at(4 * (i + 1))));
            known.append(named({1, i}, qPrintable(QString::number(i))));
        }
        const auto found = suggest(at(0), known);
        QCOMPARE(names(found), QStringList({"0", "1", "2"}));
        double total = 0;
        for (const auto &suggestion : found)
            total += suggestion.chance;
        QVERIFY(total <= 1.0001);
    }

    void namesFarBehindAreLeftOut()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({1, 2}, 2, at(30)));
        QVERIFY(add({1, 3}, 3, at(80)));
        QCOMPARE(offered(at(0), {named({1, 1}, "cup"), named({1, 2}, "mug"), named({1, 3}, "fork")}),
                 QStringList({"cup", "mug"}));
    }

    void namesOfTheOpenProjectComeFirst()
    {
        QVERIFY(add({1, 1}, 1, at(30)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(add({3, 1}, 3, at(20)));
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({2, 1}, "mug"), named({3, 1}, "jug")};
        const auto found = suggest(at(0), known);
        QCOMPARE(names(found), QStringList({"cup", "mug", "jug"}));
        QCOMPARE(found[1].named.projectName, QStringLiteral("project 2"));
        // The order is the project's, the chance is not: "mug" is the best one
        QVERIFY(found[1].chance > found[0].chance);
        QCOMPARE(offered(at(0), known, 3), QStringList({"jug", "mug", "cup"}));
    }

    void theThirdPlaceGoesToAClearlyLikelierNameOfAnotherProject_data()
    {
        QTest::addColumn<int>("own");    // names of the open project, 60 degrees from the box
        QTest::addColumn<double>("other"); // similarity of two of another project
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("clearly likelier") << 4 << 0.95 << QStringList({"a", "b", "x"});
        QTest::newRow("less likely") << 4 << 0.45 << QStringList({"a", "b", "c"});
        QTest::newRow("equally likely") << 4 << 0.5 << QStringList({"a", "b", "c"});
        QTest::newRow("two own") << 2 << 0.45 << QStringList({"a", "b", "x"});
        QTest::newRow("one own") << 1 << 0.45 << QStringList({"a", "x", "y"});
        QTest::newRow("none") << 0 << 0.55 << QStringList({"x", "y"});
        QTest::newRow("no other fits") << 4 << -0.9 << QStringList({"a", "b", "c"});
    }

    void theThirdPlaceGoesToAClearlyLikelierNameOfAnotherProject()
    {
        QFETCH(int, own);
        QFETCH(double, other);
        QFETCH(QStringList, expected);
        QList<ExampleMatch::NamedClass> known;
        for (int i = 0; i < own; ++i) {
            QVERIFY(add({1, i}, i, at(60 + 0.01 * i)));
            known.append(named({1, i}, qPrintable(QString(QChar('a' + i)))));
        }
        QVERIFY(add({2, 0}, 10, alike(other)));
        QVERIFY(add({2, 1}, 11, alike(other - 0.001)));
        known.append({named({2, 0}, "x"), named({2, 1}, "y")});
        const auto found = suggest(at(0), known);
        QCOMPARE(names(found), expected);
    }

    void theLeadIsCountedInTheChanceShown()
    {
        for (int i = 0; i < 3; ++i)
            QVERIFY(add({1, i}, i, at(60 + 0.01 * i)));
        QVERIFY(add({2, 0}, 10, alike(0.6)));
        const QList<ExampleMatch::NamedClass> known{named({1, 0}, "a"), named({1, 1}, "b"), named({1, 2}, "c"),
                                                    named({2, 0}, "x")};
        // "x" is first with 0.6 and a lead of 0.1; "c" has 0.6 less the 0.1 it is behind
        const double x = 0.68 + (0.70 - 0.65) / (0.75 - 0.65) * (0.76 - 0.68);
        const double c = 0.17 + (0.50 - 0.475) / (0.575 - 0.475) * (0.23 - 0.17);
        ExampleMatch::Scale scale = measured;
        scale.otherProjectLead = x - c - 0.001;
        QCOMPARE(names(suggest(at(0), known, 1, scale)), QStringList({"a", "b", "x"}));
        scale.otherProjectLead = x - c + 0.001;
        QCOMPARE(names(suggest(at(0), known, 1, scale)), QStringList({"a", "b", "c"}));
    }

    void classesOfOneNameAreOneChoice()
    {
        QVERIFY(add({1, 1}, 1, at(50)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(add({3, 1}, 3, at(1)));
        QVERIFY(add({3, 2}, 4, at(180)));
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({2, 1}, "  Cup"), named({3, 1}, "CUP"),
                                                    named({3, 2}, "fork")};
        // A box named "cup" in project 1 gets the class of project 1
        auto found = suggest(at(0), known);
        QCOMPARE(names(found), QStringList({"cup"}));
        QCOMPARE(found[0].named.ref, (ClassRef{1, 1}));
        // The lead is over "fork", not over the same name of another project
        QVERIFY(found[0].confidence > 2.9);
        // A project without the name is offered the most alike one
        found = suggest(at(0), known, 9);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].named.ref, (ClassRef{2, 1}));
    }

    void ofTwoClassesOfOneNameTheRememberedOneIsOffered()
    {
        QVERIFY(add({1, 3}, 1, at(0)));
        QList<ExampleMatch::NamedClass> known{named({1, 3}, "cup"), named({1, 8}, "cup"), named({2, 1}, "cup")};
        QCOMPARE(suggest(at(0), known)[0].named.ref, (ClassRef{1, 3}));
        known[1].hidden = true;
        QCOMPARE(suggest(at(0), known)[0].named.ref, (ClassRef{1, 3}));
        // Only another project remembers one: the name stands for the first class that is offered
        QVERIFY(store->keepOnly(1, photo(1), {}, &error));
        QVERIFY(add({2, 1}, 2, at(0)));
        QCOMPARE(suggest(at(0), known)[0].named.ref, (ClassRef{1, 3}));
        known[0].hidden = true;
        known[1].hidden = false;
        QCOMPARE(suggest(at(0), known)[0].named.ref, (ClassRef{1, 8}));
    }

    void aNameIsOfferedThoughTheRememberedClassOfItIsHidden()
    {
        QVERIFY(add({1, 3}, 1, at(0)));
        QList<ExampleMatch::NamedClass> known{named({1, 3}, "cup"), named({1, 8}, "cup")};
        known[0].hidden = true;
        auto found = suggest(at(0), known);
        QCOMPARE(names(found), QStringList({"cup"}));
        QCOMPARE(found[0].named.ref, (ClassRef{1, 8}));
        // Also when the other one is remembered as well, but less alike
        QVERIFY(add({1, 8}, 2, at(40)));
        found = suggest(at(0), known);
        QCOMPARE(names(found), QStringList({"cup"}));
        QCOMPARE(found[0].named.ref, (ClassRef{1, 8}));
    }

    void anotherProjectsNameGetsTheRememberedClassOfTheOpenOne()
    {
        QVERIFY(add({1, 8}, 1, at(45)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QList<ExampleMatch::NamedClass> known{named({1, 3}, "cup"), named({1, 8}, "cup"), named({2, 1}, "cup")};
        const auto found = suggest(at(0), known);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].named.ref, (ClassRef{1, 8}));
        // Of two remembered ones, the more alike
        QVERIFY(add({1, 3}, 3, at(60)));
        QCOMPARE(suggest(at(0), known)[0].named.ref, (ClassRef{1, 8}));
    }

    void anOwnNameWithoutExamplesIsOfferedAsOwn()
    {
        QVERIFY(add({2, 1}, 1, at(0)));
        const auto found = suggest(at(0), {named({1, 5}, "cup"), named({2, 1}, "cup")});
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].named.ref, (ClassRef{1, 5}));
    }

    void hiddenAndUnknownClassesAreNotOffered()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(add({2, 2}, 3, at(10)));
        auto hidden = named({1, 1}, "cup");
        hidden.hidden = true;
        // {2, 2} was deleted, so the annotation database does not list it
        QVERIFY(offered(at(0), {hidden, named({2, 1}, "Cup")}).isEmpty());
        // Hidden in another project only
        QCOMPARE(offered(at(0), {hidden, named({2, 1}, "Cup")}, 2), QStringList({"Cup"}));
        // That the box is most like a hidden class speaks against the next name
        const auto next = suggest(at(0), {hidden, named({2, 2}, "mug")});
        QCOMPARE(names(next), QStringList({"mug"}));
        QVERIFY(next[0].chance < 0.5);
    }

    void anotherModelsExamplesAreNotCompared()
    {
        QVERIFY(store->add({1, 1}, photo(1), box, otherModel, at(0), &error));
        QVERIFY(offered(at(0), {named({1, 1}, "cup")}).isEmpty());
    }

    void namesComeFromTheAnnotationDatabase()
    {
        const QString connection = QStringLiteral("annotations");
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dir->filePath(QStringLiteral("app.db")));
            QVERIFY(db.open());
            openAnnotations(db);
            const auto kitchen = ProjectStore::createProject(db, QStringLiteral("Kitchen"), {}, &error, {"cup", "fork", "#2"});
            const auto garden = ProjectStore::createProject(db, QStringLiteral("Garden"), {}, &error, {"rake"});
            QVERIFY2(kitchen && garden, qPrintable(error));
            QVERIFY(ProjectStore::deleteClass(db, *kitchen, 1, std::nullopt, &error));
            QStringList list;
            for (const auto &known : ExampleMatch::namedClasses(db))
                list.append(known.projectName + QLatin1Char('/') + known.name);
            QCOMPARE(list, QStringList({"Kitchen/cup", "Garden/rake"}));
        }
        QSqlDatabase::removeDatabase(connection);
    }

    void linkedClassesAreOneObject()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(60)));
        QVERIFY2(store->link({1, 1}, {2, 1}, &error), qPrintable(error));
        QVERIFY(store->link({2, 1}, {1, 1}, &error)); // said twice
        reopen();
        QCOMPARE(store->objectOf({1, 1}), store->objectOf({2, 1}));
        QCOMPARE(linked({1, 1}), QList<ClassRef>({{2, 1}}));
        // Each project sees its own name for what either of them remembers
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({2, 1}, "mug")};
        QCOMPARE(offered(at(60), known, 1), QStringList({"cup"}));
        QCOMPARE(offered(at(0), known, 2), QStringList({"mug"}));
        QCOMPARE(offered(at(0), known, 3), QStringList({"cup"}));
        QCOMPARE(offered(at(60), known, 3), QStringList({"mug"}));
    }

    void aClassWithoutExamplesUsesThoseOfItsLink()
    {
        QVERIFY(add({2, 1}, 1, at(0)));
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        const auto found = suggest(at(0), {named({1, 1}, "cup"), named({2, 1}, "mug")});
        QCOMPARE(names(found), QStringList({"cup"}));
        QCOMPARE(found[0].named.ref, (ClassRef{1, 1}));
    }

    void undoingALinkGivesEachItsOwnExamplesBack()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(90)));
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        QVERIFY(store->link({3, 1}, {1, 1}, &error));
        QVERIFY(store->unlink({1, 1}, &error));
        QVERIFY(linked({1, 1}).isEmpty());
        QCOMPARE(linked({2, 1}), QList<ClassRef>({{3, 1}}));
        QCOMPARE(examples().size(), 2);
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({2, 1}, "fork")};
        QCOMPARE(offered(at(0), known), QStringList({"cup"}));
        QCOMPARE(offered(at(90), known), QStringList({"fork"}));
        QVERIFY(store->unlink({1, 1}, &error)); // nothing to undo
        // The person can change their mind
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        QCOMPARE(linked({1, 1}), QList<ClassRef>({{2, 1}, {3, 1}}));
        QVERIFY(!store->areDifferent({1, 1}, {2, 1}));
        QVERIFY(!store->areDifferent({1, 1}, {3, 1}));
    }

    void linksThatCouldNotBeUndoneAreRefused()
    {
        QVERIFY(!store->link({1, 1}, {1, 2}, &error)); // two classes of one project
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        QVERIFY(!store->link({2, 2}, {1, 1}, &error)); // project 2 has a class there
        QVERIFY(!store->link({1, 1}, {2, 2}, &error));
        QVERIFY(store->link({3, 1}, {4, 1}, &error));
        QVERIFY(!store->link({1, 1}, {3, 1}, &error)); // both have links of their own
        QVERIFY(!store->setDifferent({1, 1}, {2, 1}, &error));
        QCOMPARE(linked({1, 1}), QList<ClassRef>({{2, 1}}));
        QCOMPARE(linked({3, 1}), QList<ClassRef>({{4, 1}}));
        QVERIFY(!store->objectOf({2, 2}));
    }

    void deletingALinkedClassLeavesTheOthersAlone()
    {
        QVERIFY(add({1, 1}, 1, at(0)));
        QVERIFY(add({2, 1}, 2, at(0)));
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        QVERIFY(store->forgetClass({1, 1}, 5, &error));
        QCOMPARE(owners(), QList<ClassRef>({{2, 1}, {1, 5}}));
        QVERIFY(linked({2, 1}).isEmpty());
        // The class its boxes went to is not linked: nobody said it is the same object
        QVERIFY(linked({1, 5}).isEmpty());
    }

    void sameNameElsewhereIsAskedAboutOnce()
    {
        QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({1, 2}, "fork"), named({2, 1}, "Cup "),
                                              named({3, 1}, "cup"), named({4, 1}, "cup"), named({4, 2}, "fork")};
        QVERIFY(store->link({3, 1}, {4, 1}, &error));
        // 3 and 4 are one object: one question for both
        QCOMPARE(asked({1, 1}, known), QList<ClassRef>({{2, 1}, {3, 1}}));
        QCOMPARE(asked({1, 2}, known), QList<ClassRef>({{4, 2}}));
        QVERIFY(asked({9, 9}, known).isEmpty());

        // "No" for one of them is a no for the object
        QVERIFY(store->setDifferent({4, 1}, {1, 1}, &error));
        QCOMPARE(asked({1, 1}, known), QList<ClassRef>({{2, 1}}));
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        QVERIFY(asked({1, 1}, known).isEmpty());
        // An undone link is not asked about again
        QVERIFY(store->unlink({1, 1}, &error));
        QVERIFY(asked({1, 1}, known).isEmpty());

        // Asking links nothing
        QVERIFY(linked({1, 2}).isEmpty());
        // A renamed class is asked about under its new name, and its links stay
        known[5].name = QStringLiteral("cup");
        QVERIFY(asked({1, 2}, known).isEmpty());
        QCOMPARE(linked({3, 1}), QList<ClassRef>({{4, 1}}));
    }

    void takingASuggestionFromAnotherProjectLinksIt()
    {
        const QString connection = QStringLiteral("annotations");
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dir->filePath(QStringLiteral("app.db")));
            QVERIFY(db.open());
            openAnnotations(db);
            const auto a = ProjectStore::createProject(db, QStringLiteral("A"), {}, &error, {"cup", "fork"});
            const auto b = ProjectStore::createProject(db, QStringLiteral("B"), {}, &error, {"spoon"});
            const auto c = ProjectStore::createProject(db, QStringLiteral("C"), {}, &error, {"cup"});
            QVERIFY2(a && b && c, qPrintable(error));
            const ClassRef cupOfA{*a, 0};
            const ClassRef cupOfC{*c, 0};
            QVERIFY(add(cupOfA, 1, at(0)));

            auto found = suggest(at(0), ExampleMatch::namedClasses(db), *b);
            QCOMPARE(names(found), QStringList({"cup"}));
            const auto taken = ObjectLinks::take(*store, db, *b, found[0].named, &error);
            QVERIFY2(taken, qPrintable(error));
            const ClassRef cupOfB{*b, *taken};
            QCOMPARE(ProjectStore::classes(db, *b).size(), 2);
            QCOMPARE(linked(cupOfB), QList<ClassRef>({cupOfA}));

            // From now on it is a class of the project, and taking it changes nothing
            found = suggest(at(0), ExampleMatch::namedClasses(db), *b);
            QCOMPARE(found[0].named.ref, cupOfB);
            QCOMPARE(ObjectLinks::take(*store, db, *b, found[0].named, &error), taken);
            QCOMPARE(ProjectStore::classes(db, *b).size(), 2);

            // Renamed in one project, the link and the other name stay
            QVERIFY(ProjectStore::renameClass(db, *a, 0, QStringLiteral("mug"), &error));
            QCOMPARE(offered(at(0), ExampleMatch::namedClasses(db), *b), QStringList({"cup"}));
            QCOMPARE(offered(at(0), ExampleMatch::namedClasses(db), *a), QStringList({"mug"}));

            // The project's cup has a link of its own that rules this one out: a class, no link
            QVERIFY(store->link(cupOfC, {99, 1}, &error));
            QCOMPARE(ObjectLinks::take(*store, db, *c, {cupOfB, QStringLiteral("cup"), QStringLiteral("B"), false}, &error),
                     std::optional<int>(0));
            QCOMPARE(linked(cupOfC), QList<ClassRef>({{99, 1}}));
        }
        QSqlDatabase::removeDatabase(connection);
    }

    void aNoHoldsForTheWholeObject()
    {
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({2, 1}, "cup"), named({3, 1}, "cup")};
        QVERIFY(store->setDifferent({1, 1}, {3, 1}, &error));
        QVERIFY(store->link({1, 1}, {2, 1}, &error));
        // 2 is one object with 1, which is not the object of 3
        QVERIFY(asked({2, 1}, known).isEmpty());
        QVERIFY(asked({3, 1}, known).isEmpty());
        QVERIFY(!store->link({2, 1}, {3, 1}, &error));
        QVERIFY(!store->link({3, 1}, {2, 1}, &error));
        QVERIFY(linked({3, 1}).isEmpty());
        // Once the link between 1 and 2 is undone, 2 is free
        QVERIFY(store->unlink({2, 1}, &error));
        QCOMPARE(asked({2, 1}, known), QList<ClassRef>({{3, 1}}));
        QVERIFY(store->link({2, 1}, {3, 1}, &error));
    }

    void aNoOutlivesTheClassItWasSaidAbout()
    {
        const QList<ExampleMatch::NamedClass> known{named({1, 1}, "cup"), named({3, 1}, "cup"), named({4, 1}, "cup")};
        QVERIFY(store->link({3, 1}, {4, 1}, &error));
        QVERIFY(store->setDifferent({1, 1}, {3, 1}, &error));
        QVERIFY(store->forgetClass({3, 1}, std::nullopt, &error));
        QVERIFY(store->areDifferent({1, 1}, {4, 1}));
        QVERIFY(store->areDifferent({4, 1}, {1, 1}));
        QVERIFY(!store->areDifferent({1, 1}, {3, 1}));
        QVERIFY(asked({1, 1}, {known[0], known[2]}).isEmpty());
    }

    void anAnswerThatCannotBeReadIsNoChangeOfMind()
    {
        QVERIFY(store->canLink({1, 1}, {2, 1}));
        edit(QStringLiteral("DROP TABLE DifferentClasses"));
        QVERIFY(store->linkedTo({1, 1}, &error));
        QVERIFY(!store->canLink({1, 1}, {2, 1}));
        QVERIFY(!store->link({1, 1}, {2, 1}, &error));
    }

    void aFileThatBreaksWhileInUseIsAnError()
    {
        // More than SQLite keeps in memory, so that it reads the file again
        const auto large = [](int number) {
            Fingerprint fingerprint(50000, 0.0f);
            fingerprint[number] = 1;
            return fingerprint;
        };
        const int most = ExampleStore::maxExamplesPerClass;
        for (int i = 0; i < most; ++i)
            QVERIFY(store->add({1, 1}, photo(i), box, model, large(i), &error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        // Two pages in the middle of one fingerprint: the examples before it can still be read
        const qint64 page = 4096;
        file.seek(file.size() / page / 2 * page);
        file.write(QByteArray(int(2 * page), 'x'));
        file.close();
        error.clear();
        QVERIFY(!store->add({1, 1}, photo(most), box, model, large(most), &error));
        QVERIFY(!error.isEmpty());
    }

    void takingANameDoesNotOverruleANo()
    {
        const QString connection = QStringLiteral("annotations");
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dir->filePath(QStringLiteral("app.db")));
            QVERIFY(db.open());
            openAnnotations(db);
            const auto a = ProjectStore::createProject(db, QStringLiteral("A"), {}, &error, {"cup"});
            const auto b = ProjectStore::createProject(db, QStringLiteral("B"), {}, &error, {"cup"});
            QVERIFY2(a && b, qPrintable(error));
            QVERIFY(add({*a, 0}, 1, at(0)));
            QVERIFY(add({*b, 0}, 2, at(90)));
            QVERIFY(store->setDifferent({*a, 0}, {*b, 0}, &error));
            const auto found = suggest(at(90), ExampleMatch::namedClasses(db), *a);
            QCOMPARE(found.size(), 1);
            QCOMPARE(found[0].named.ref, (ClassRef{*a, 0}));
            // Offered before project A had a cup, taken after
            QCOMPARE(ObjectLinks::take(*store, db, *a, named({*b, 0}, "cup"), &error), std::optional<int>(0));
            QVERIFY(linked({*a, 0}).isEmpty());
            QVERIFY(store->areDifferent({*a, 0}, {*b, 0}));
        }
        QSqlDatabase::removeDatabase(connection);
    }

    void aMemoryThatCannotBeReadLinksNothing()
    {
        ExampleStore closed;
        QVERIFY(!closed.linkedTo({1, 1}, &error));
        QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(!closed.unlink({1, 1}, &error));
        QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(!closed.link({1, 1}, {2, 1}, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!closed.canLink({1, 1}, {2, 1}));
        QVERIFY(!closed.setDifferent({1, 1}, {2, 1}, &error));
        QVERIFY(!closed.add({1, 1}, photo(1), box, model, at(0), &error));
    }

private:
    QList<ClassRef> linked(const ClassRef &ref)
    {
        const auto others = store->linkedTo(ref, &error);
        return others ? *others : QList<ClassRef>({{-1, -1}});
    }

    QList<ClassRef> asked(const ClassRef &ref, const QList<ExampleMatch::NamedClass> &known)
    {
        QList<ClassRef> refs;
        for (const auto &named : ObjectLinks::sameNameElsewhere(*store, ref, known))
            refs.append(named.ref);
        return refs;
    }

    static ExampleMatch::NamedClass named(const ClassRef &ref, const char *name)
    {
        return {ref, QString::fromUtf8(name), QStringLiteral("project %1").arg(ref.projectId), false};
    }

    QList<ExampleMatch::Suggestion> suggest(const Fingerprint &fingerprint,
                                            const QList<ExampleMatch::NamedClass> &known, int projectId = 1,
                                            const ExampleMatch::Scale &scale = measured)
    {
        const auto objects = store->classObjects(&error);
        return ExampleMatch::suggest(fingerprint, examples(), objects ? *objects : QHash<ClassRef, int>(),
                                     known, projectId, scale);
    }

    static QStringList names(const QList<ExampleMatch::Suggestion> &suggestions)
    {
        QStringList list;
        for (const auto &suggestion : suggestions)
            list.append(suggestion.named.name);
        return list;
    }

    QStringList offered(const Fingerprint &fingerprint, const QList<ExampleMatch::NamedClass> &known,
                        int projectId = 1)
    {
        return names(suggest(fingerprint, known, projectId));
    }

    void openAnnotations(const QSqlDatabase &db)
    {
        QVERIFY(QSqlQuery(db).exec(QStringLiteral(
            "CREATE TABLE Annotations (AnnotationID INTEGER PRIMARY KEY AUTOINCREMENT, UserID INTEGER, "
            "FileID INTEGER, AnnotationXML TEXT, PackID TEXT, UpdateDate DATETIME)")));
        const ProjectStore::Packs packs{QString(), QStringLiteral("Klamsy"),
                                        [](const QString &) { return QString(); },
                                        [](const QString &) { return QMap<int, QString>(); }};
        QVERIFY2(ProjectStore::migrate(db, packs, dir->filePath(QStringLiteral("backup")), &error),
                 qPrintable(error));
    }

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

    void setVersion(int version) { edit(QStringLiteral("PRAGMA user_version = %1").arg(version)); }

    void edit(const QString &statement)
    {
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("version"));
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec(statement));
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
