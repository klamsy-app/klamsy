#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "devicefiledeleter.h"

// The Java side of a delete on Android answers with the files that are still there. Here that
// answer is stood in for by a list, or by none at all, as when the call fails.
class TestDeviceFileDeleter : public QObject
{
    Q_OBJECT

private slots:
    // Nothing is forgotten about a photo unless the system said its file is gone
    void noAnswerFromJavaKeepsEveryPhoto()
    {
        const QStringList paths{"/a.jpg", "/b.jpg", "content://media/external/images/media/3"};
        QCOMPARE(DeviceFileDeleter::notDeletedAfter(paths, nullptr), paths);
        QCOMPARE(DeviceFileDeleter::notDeletedAfter({}, nullptr), QStringList());
    }

    void anEmptyAnswerFromJavaMeansEveryFileIsGone()
    {
        const QStringList none;
        QCOMPARE(DeviceFileDeleter::notDeletedAfter({"/a.jpg", "/b.jpg"}, &none), QStringList());
    }

    void theFilesJavaNamesStayAndNoOtherDoes()
    {
        const QStringList still{"/b.jpg", "/unknown-to-us.jpg"};
        QCOMPARE(DeviceFileDeleter::notDeletedAfter({"/a.jpg", "/b.jpg", "/c.jpg"}, &still), QStringList{"/b.jpg"});
    }

    // Desktop: a file that is already gone is not a failure, and is forgotten like a deleted one
    void aFileAlreadyGoneCountsAsDeleted()
    {
#if defined(Q_OS_ANDROID)
        QSKIP("desktop branch");
#endif
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString missing = dir.filePath("gone.jpg");
        const QString asUrl = QUrl::fromLocalFile(dir.filePath("gone-too.jpg")).toString();
        DeviceFileDeleter deleter;
        QSignalSpy spy(&deleter, &DeviceFileDeleter::finished);
        deleter.deleteFiles({missing, asUrl});
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.first().at(0).toStringList(), (QStringList{missing, asUrl}));
        QCOMPARE(spy.first().at(1).toInt(), 0);
        QVERIFY(!deleter.busy());
    }

    // Desktop, a disk without a trash: the file stays until it is asked to be deleted for good.
    // The trash is stood in for, so nothing is moved into a real one
    void aFileTheTrashRefusesStaysUntilDeletedForGood()
    {
#if defined(Q_OS_ANDROID)
        QSKIP("desktop branch");
#endif
        QTemporaryDir dir;
        const QString refused = dir.filePath("refused.jpg");
        const QString taken = dir.filePath("taken.jpg");
        for (const QString &path : {refused, taken}) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("photo") > 0);
        }
        DeviceFileDeleter deleter(nullptr, [&taken](const QString &path) {
            return path == taken && QFile::remove(path);
        });
        QSignalSpy spy(&deleter, &DeviceFileDeleter::finished);

        // Nothing was refused yet: there is nothing to delete for good
        deleter.deleteRefusedForGood();
        QCOMPARE(spy.size(), 0);

        const QString url = QUrl::fromLocalFile(refused).toString();
        deleter.deleteFiles({url, taken});
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.last().at(0).toStringList(), QStringList{taken});
        QCOMPARE(spy.last().at(1).toInt(), 1);
        QCOMPARE(spy.last().at(2).toStringList(), QStringList{url});
        QVERIFY(QFile::exists(refused));

        deleter.deleteRefusedForGood();
        QCOMPARE(spy.size(), 2);
        QCOMPARE(spy.last().at(0).toStringList(), QStringList{url});
        QCOMPARE(spy.last().at(1).toInt(), 0);
        QCOMPARE(spy.last().at(2).toStringList(), QStringList());
        QVERIFY(!QFile::exists(refused));

        // Once only
        deleter.deleteRefusedForGood();
        QCOMPARE(spy.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TestDeviceFileDeleter)
#include "tst_devicefiledeleter.moc"
