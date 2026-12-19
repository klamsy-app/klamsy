#include "cameraresolution.h"

#include <QImage>
#include <QTest>
#include <QTransform>

namespace {

QVector<QSize> phoneResolutions()
{
    // Shape taken from a real phone JPEG list (sensor-native landscape sizes).
    return {
            QSize(3456, 3456),
            QSize(4000, 3000),
            QSize(4000, 2252),
            QSize(3000, 3000),
            QSize(1920, 1080),
            QSize(1440, 1080),
            QSize(1080, 1080),
    };
}

QSize pick(const QString &aspect, const QString &quality)
{
    return CameraResolution::pickPreferredResolution(
            phoneResolutions(), CameraResolution::maxLongSideForQuality(quality), aspect);
}

} // namespace

class TestCameraResolution : public QObject
{
    Q_OBJECT

private slots:
    void qualityCaps()
    {
        QCOMPARE(CameraResolution::maxLongSideForQuality(QStringLiteral("High")), -1);
        QCOMPARE(CameraResolution::maxLongSideForQuality(QStringLiteral("Medium")), 2560);
        QCOMPARE(CameraResolution::maxLongSideForQuality(QStringLiteral("Low")), 1280);
        QCOMPARE(CameraResolution::maxLongSideForQuality(QStringLiteral("medium")), 2560);
    }

    void picker_4_3_eachQuality()
    {
        QCOMPARE(pick(QStringLiteral("4:3"), QStringLiteral("High")), QSize(4000, 3000));
        QCOMPARE(pick(QStringLiteral("4:3"), QStringLiteral("Medium")), QSize(1440, 1080));
        // Only 1080x1080 fits Low; no 4:3 under the cap, so the largest capped size wins.
        QCOMPARE(pick(QStringLiteral("4:3"), QStringLiteral("Low")), QSize(1080, 1080));
    }

    void picker_16_9_eachQuality()
    {
        QCOMPARE(pick(QStringLiteral("16:9"), QStringLiteral("High")), QSize(4000, 2252));
        QCOMPARE(pick(QStringLiteral("16:9"), QStringLiteral("Medium")), QSize(1920, 1080));
        QCOMPARE(pick(QStringLiteral("16:9"), QStringLiteral("Low")), QSize(1080, 1080));
    }

    void picker_1_1_usesLargest4_3()
    {
        QCOMPARE(pick(QStringLiteral("1:1"), QStringLiteral("High")), QSize(4000, 3000));
        QCOMPARE(pick(QStringLiteral("1:1"), QStringLiteral("Medium")), QSize(1440, 1080));
        QCOMPARE(pick(QStringLiteral("1:1"), QStringLiteral("Low")), QSize(1080, 1080));
    }

    void picker_full_largestUnderCap()
    {
        QCOMPARE(pick(QStringLiteral("full"), QStringLiteral("High")), QSize(4000, 3000));
        QCOMPARE(pick(QStringLiteral("full"), QStringLiteral("Medium")), QSize(1920, 1080));
        QCOMPARE(pick(QStringLiteral("full"), QStringLiteral("Low")), QSize(1080, 1080));
    }

    void picker_matchesPortraitListing()
    {
        // JNI conversion stores JPEG sizes swapped; long/short matching stays the same.
        const QVector<QSize> portraitList = {
                QSize(3456, 3456),
                QSize(3000, 4000),
                QSize(2252, 4000),
                QSize(1080, 1440),
                QSize(1080, 1920),
                QSize(1080, 1080),
        };
        QCOMPARE(CameraResolution::pickPreferredResolution(
                         portraitList, -1, QStringLiteral("4:3")),
                 QSize(3000, 4000));
        QCOMPARE(CameraResolution::pickPreferredResolution(
                         portraitList, -1, QStringLiteral("16:9")),
                 QSize(2252, 4000));
    }

    void legacyPrefersSquare()
    {
        QCOMPARE(CameraResolution::pickPreferredResolutionLegacy(phoneResolutions(), -1),
                 QSize(3456, 3456));
        QCOMPARE(CameraResolution::pickPreferredResolutionLegacy(phoneResolutions(), 2560),
                 QSize(1080, 1080));
    }

    void crop_4_3_buffer_with_4_3_frame_isNoOp()
    {
        // Landscape 4:3 still with a landscape 4:3 target (after orientation handling).
        const auto crop =
                CameraResolution::cropSizeForAspect(4000, 3000, 4.0 / 3.0, 0);
        QCOMPARE(crop.imageWidth, 4000);
        QCOMPARE(crop.imageHeight, 3000);
        QVERIFY(std::abs(crop.width - 4000) <= 1);
        QVERIFY(std::abs(crop.height - 3000) <= 1);
    }

    void crop_4_3_buffer_portraitFrame_rotations()
    {
        // Portrait-upright 4:3 buffer (long/short = 4:3) and a portrait-locked 3:4 frame.
        constexpr int bufferW = 3000;
        constexpr int bufferH = 4000;
        constexpr qreal frameAspect = 3.0 / 4.0;

        const auto upright = CameraResolution::cropSizeForAspect(bufferW, bufferH, frameAspect, 0);
        QCOMPARE(upright.imageWidth, 3000);
        QCOMPARE(upright.imageHeight, 4000);
        QVERIFY(std::abs(upright.width - 3000) <= 1);
        QVERIFY(std::abs(upright.height - 4000) <= 1);

        const auto rot90 = CameraResolution::cropSizeForAspect(bufferW, bufferH, frameAspect, 90);
        QCOMPARE(rot90.imageWidth, 4000);
        QCOMPARE(rot90.imageHeight, 3000);
        QVERIFY(std::abs(rot90.width - 4000) <= 1);
        QVERIFY(std::abs(rot90.height - 3000) <= 1);
        QCOMPARE(rot90.width > rot90.height, true); // landscape 4:3

        const auto rot270 = CameraResolution::cropSizeForAspect(bufferW, bufferH, frameAspect, 270);
        QCOMPARE(rot270.imageWidth, 4000);
        QCOMPARE(rot270.imageHeight, 3000);
        QVERIFY(std::abs(rot270.width - 4000) <= 1);
        QVERIFY(std::abs(rot270.height - 3000) <= 1);
        QCOMPARE(rot270.width > rot270.height, true);
    }

    void cropKeepsWholeImage_matchingAspect()
    {
        QVERIFY(CameraResolution::cropKeepsWholeImage(
                CameraResolution::cropSizeForAspect(3000, 4000, 3.0 / 4.0, 0)));
        // Viewfinder aspect a hair off 3:4 rounds back to the whole still.
        QVERIFY(CameraResolution::cropKeepsWholeImage(
                CameraResolution::cropSizeForAspect(3000, 4000, 0.7499, 0)));
    }

    void cropKeepsWholeImage_otherAspectCrops()
    {
        QVERIFY(!CameraResolution::cropKeepsWholeImage(
                CameraResolution::cropSizeForAspect(3000, 4000, 9.0 / 16.0, 0)));
        QVERIFY(!CameraResolution::cropKeepsWholeImage(
                CameraResolution::cropSizeForAspect(3000, 4000, 1.0, 0)));
    }

    // Asymmetric synthetic: bright L-shape so 0/90/180/270 (and mirror) are distinct.
    QImage makeAsymmetricSource() const
    {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(QColor(20, 20, 20));
        for (int y = 0; y < 48; ++y) {
            for (int x = 0; x < 10; ++x)
                image.setPixelColor(x, y, QColor(220, 40, 40));
        }
        for (int x = 0; x < 40; ++x)
            image.setPixelColor(x, 0, QColor(40, 220, 40));
        image.setPixelColor(63, 47, QColor(40, 40, 220));
        return image;
    }

    void orientationPicker_picksEachRotation()
    {
        const QImage source = makeAsymmetricSource();
        constexpr int rotations[] = {0, 90, 180, 270};
        for (int rotationDegrees : rotations) {
            const QImage grab = CameraResolution::applyRotationAndMirror(
                    source, rotationDegrees, false);
            const auto pick = CameraResolution::pickOrientationByGrab(source, grab, false);
            QCOMPARE(pick.rotationDegrees, rotationDegrees);
            QCOMPARE(pick.mirrored, false);
            QVERIFY2(!pick.scoresLog.isEmpty(), qPrintable(pick.scoresLog));
        }
    }

    void orientationPicker_picksMirrored()
    {
        const QImage source = makeAsymmetricSource();
        constexpr int rotations[] = {0, 90, 180, 270};
        for (int rotationDegrees : rotations) {
            const QImage grab = CameraResolution::applyRotationAndMirror(
                    source, rotationDegrees, true);
            const auto pick = CameraResolution::pickOrientationByGrab(source, grab, true);
            QCOMPARE(pick.rotationDegrees, rotationDegrees);
            QCOMPARE(pick.mirrored, true);
        }
    }

    void orientationPicker_coverCropMatchesGrabAspect()
    {
        const QImage source = makeAsymmetricSource();
        const QImage oriented = CameraResolution::applyRotationAndMirror(source, 90, false);
        const QImage grab = CameraResolution::coverCentreCrop(oriented, QSize(30, 40));
        QCOMPARE(grab.size(), QSize(30, 40));
        const auto pick = CameraResolution::pickOrientationByGrab(source, grab, false);
        QCOMPARE(pick.rotationDegrees, 90);
        QCOMPARE(pick.mirrored, false);
    }

    void orientationPicker_plainSceneKeepsPreferredRotation()
    {
        QImage source(64, 48, QImage::Format_RGB32);
        source.fill(QColor(200, 200, 200));
        source.setPixelColor(5, 5, QColor(210, 200, 200));
        const QImage grab = CameraResolution::applyRotationAndMirror(source, 90, false);
        const auto pick = CameraResolution::pickOrientationByGrab(source, grab, false, 90, false);
        QCOMPARE(pick.rotationDegrees, 90);
        QCOMPARE(pick.mirrored, false);
    }

    void orientationPicker_clearMatchOverridesPreferredRotation()
    {
        const QImage source = makeAsymmetricSource();
        const QImage grab = CameraResolution::applyRotationAndMirror(source, 270, false);
        const auto pick = CameraResolution::pickOrientationByGrab(source, grab, false, 90, false);
        QCOMPARE(pick.rotationDegrees, 270);
        QCOMPARE(pick.mirrored, false);
    }
};

QTEST_MAIN(TestCameraResolution)
#include "tst_cameraresolution.moc"
