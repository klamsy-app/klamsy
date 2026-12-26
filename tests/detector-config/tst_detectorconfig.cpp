#include "detectorconfig.h"
#include "detectionselect.h"
#include "detectionmerge.h"
#include "tightbox.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

namespace {

using Config = DetectorConfig;

QJsonObject json(const char *text)
{
    return QJsonDocument::fromJson(QByteArray(text)).object();
}

Config parse(const char *manifest)
{
    QString error;
    const std::optional<Config> config = Config::fromManifest(json(manifest), &error);
    if (!config)
        qWarning() << "unexpected error:" << error;
    return config.value_or(Config());
}

}

class TestDetectorConfig : public QObject
{
    Q_OBJECT

private slots:
    void twoModelsSeeingOneObjectGiveOneBox()
    {
        const auto box = [](const char *source, const char *classNumber, double x, double confidence) {
            return QVariantMap{{"source", source}, {"class", classNumber}, {"confidence", confidence},
                               {"x", x}, {"y", 100}, {"width", 100}, {"height", 100}};
        };
        // Same class, same place, two models: the surer box stays
        QList<QVariantMap> out = DetectionMerge::merged({box("a", "1", 100, 0.6), box("b", "1", 110, 0.9)});
        QCOMPARE(out.size(), 1);
        QCOMPARE(out.first().value("source").toString(), QStringLiteral("b"));
        // Another class, or somewhere else: both stay
        QCOMPARE(DetectionMerge::merged({box("a", "1", 100, 0.6), box("b", "2", 100, 0.9)}).size(), 2);
        QCOMPARE(DetectionMerge::merged({box("a", "1", 100, 0.6), box("b", "1", 400, 0.9)}).size(), 2);
        // Two objects side by side that each model tells apart stay two
        out = DetectionMerge::merged({box("a", "1", 100, 0.9), box("a", "1", 130, 0.8),
                                      box("b", "1", 102, 0.7), box("b", "1", 132, 0.6)});
        QCOMPARE(out.size(), 2);
        QCOMPARE(out.at(1).value("x").toDouble(), 130.0);
        // A person's box wins over a model that is as sure: it has no source
        out = DetectionMerge::merged({box("a", "1", 100, 1.0), box("", "1", 110, 1.0)});
        QCOMPARE(out.size(), 1);
        QCOMPARE(out.first().value("x").toDouble(), 110.0);
    }

    void theObjectInsideADrawnBoxIsChosen()
    {
        const QRectF drawn(100, 100, 200, 200);
        const QRectF object(120, 130, 150, 140);
        const QRectF part(150, 150, 40, 40);     // too small to be what was drawn around
        const QRectF neighbour(250, 100, 200, 200); // mostly outside
        QCOMPARE(TightBox::choose(drawn, {part, neighbour, object}), std::optional<QRectF>(object));
        QVERIFY(!TightBox::choose(drawn, {part, neighbour}));
        QVERIFY(!TightBox::choose(drawn, {drawn.adjusted(1, 0, 0, 0)}));
        QVERIFY(!TightBox::choose(drawn, {}));

        // Drawn with a wide margin: the object fills about a third of the box
        const QRectF wide(0, 0, 100, 100);
        const QRectF middle(22, 20, 56, 58);
        const QRectF aside(2, 2, 56, 58);
        const QRectF speck(45, 45, 10, 10);
        QCOMPARE(TightBox::choose(wide, {speck, aside, middle}), std::optional<QRectF>(middle));
        // Neither a neighbour in the corner nor a small thing in the middle is what was meant
        QVERIFY(!TightBox::choose(wide, {aside}));
        QVERIFY(!TightBox::choose(wide, {speck}));

        // Seen with less confidence: only near the middle, and only when nothing sure fits
        const QRectF smallMiddle(34, 33, 34, 34);
        QCOMPARE(TightBox::choose(wide, {}, {smallMiddle}), std::optional<QRectF>(smallMiddle));
        QCOMPARE(TightBox::choose(wide, {middle}, {smallMiddle}), std::optional<QRectF>(middle));
        QVERIFY(!TightBox::choose(wide, {}, {QRectF(10, 30, 34, 34)}));
    }

    void yolov8IsTheDefault()
    {
        QString error;
        const auto config = Config::fromManifest(QJsonObject(), &error);
        QVERIFY2(config, qPrintable(error));
        QCOMPARE(config->input.width, Config::defaultInputSize);
        QCOMPARE(config->input.resize, Config::Resize::Stretch);
        QCOMPARE(config->input.interpolation, Config::Interpolation::Smooth);
        QCOMPARE(config->input.layout, Config::Layout::Nchw);
        QCOMPARE(config->input.channels, Config::ChannelOrder::Rgb);
        QCOMPARE(config->output.decoder, Config::Decoder::Yolo);
        QVERIFY(config->output.attributesFirst);
        QVERIFY(!config->output.objectness);
        QCOMPARE(config->postprocess.selection, Config::Selection::Nms);
        QVERIFY(config->postprocess.classAgnostic);
        QCOMPARE(config->postprocess.confidence, Config::defaultConfidence);
    }

    void presets()
    {
        const Config yolo11 = parse(R"({"format": "yolo11"})");
        QCOMPARE(yolo11.output.decoder, Config::Decoder::Yolo);
        for (const char *name : {"yolo12", "yolov9", "yolo26"}) {
            const Config c = parse(QByteArray("{\"format\": \"") + name + "\"}");
            QCOMPARE(c.output.decoder, Config::Decoder::Yolo);
            QCOMPARE(c.postprocess.selection, Config::Selection::Nms);
        }

        const Config rtdetr = parse(R"({"format": "rtdetr"})");
        QCOMPARE(rtdetr.output.decoder, Config::Decoder::Final);
        QCOMPARE(rtdetr.output.box, Config::BoxLayout::Centre);
        QCOMPARE(rtdetr.output.units, Config::BoxUnits::Fractions);
        QCOMPARE(rtdetr.postprocess.selection, Config::Selection::Nms);
        QCOMPARE(rtdetr.postprocess.iou, 0.7f);
        QVERIFY(!rtdetr.postprocess.classAgnostic);
        QCOMPARE(parse(R"({"format": "yolov10"})").output.decoder, Config::Decoder::Final);
        // a final model's box layout can be set directly
        const Config own = parse(R"({"format": "final", "output": {"box": "centre", "units": "fractions"}})");
        QCOMPARE(own.output.box, Config::BoxLayout::Centre);
        QCOMPARE(own.output.units, Config::BoxUnits::Fractions);
        QCOMPARE(parse(R"({"format": "final"})").output.box, Config::BoxLayout::Corners);
        QCOMPARE(parse(R"({"format": "final"})").output.units, Config::BoxUnits::Pixels);

        const Config yolov5 = parse(R"({"format": "yolov5"})");
        QVERIFY(!yolov5.output.attributesFirst);
        QVERIFY(yolov5.output.objectness);

        const Config rfdetr = parse(R"({"format": "rfdetr"})");
        QCOMPARE(rfdetr.output.decoder, Config::Decoder::Detr);
        QCOMPARE(rfdetr.output.boxes, QStringLiteral("dets"));
        QCOMPARE(rfdetr.output.logits, QStringLiteral("labels"));
        QCOMPARE(rfdetr.input.interpolation, Config::Interpolation::BilinearHalfPixel);
        QCOMPARE(rfdetr.input.mean[0], 0.485f);
        QCOMPARE(rfdetr.input.std[2], 0.225f);
        QCOMPARE(rfdetr.postprocess.selection, Config::Selection::TopK);

        const Config final = parse(R"({"format": "final"})");
        QCOMPARE(final.output.decoder, Config::Decoder::Final);
        QCOMPARE(final.postprocess.selection, Config::Selection::None);
    }

    void overridesEveryPartOfAPreset()
    {
        const Config config = parse(R"({
            "format": "rfdetr",
            "input": {"tensor": "images", "layout": "nhwc", "width": 320, "height": 256,
                      "resize": "letterbox", "interpolation": "smooth", "padValue": 0,
                      "channels": "bgr", "mean": [0, 0, 0], "std": [1, 1, 1]},
            "output": {"boxes": "boxes", "logits": "scores", "backgroundClass": -1},
            "postprocess": {"confidence": 0.3, "selection": "nms", "iou": 0.6,
                            "classAgnostic": false, "maxDetections": 50}
        })");
        QCOMPARE(config.input.tensor, QStringLiteral("images"));
        QCOMPARE(config.input.layout, Config::Layout::Nhwc);
        QCOMPARE(config.input.width, 320);
        QCOMPARE(config.input.height, 256);
        QCOMPARE(config.input.resize, Config::Resize::Letterbox);
        QCOMPARE(config.input.interpolation, Config::Interpolation::Smooth);
        QCOMPARE(config.input.padValue, 0.f);
        QCOMPARE(config.input.channels, Config::ChannelOrder::Bgr);
        QCOMPARE(config.input.mean[0], 0.f);
        QCOMPARE(config.output.decoder, Config::Decoder::Detr);
        QCOMPARE(config.output.boxes, QStringLiteral("boxes"));
        QCOMPARE(config.output.logits, QStringLiteral("scores"));
        QCOMPARE(config.output.backgroundClass, std::optional<int>(-1));
        QCOMPARE(config.postprocess.confidence, 0.3f);
        QCOMPARE(config.postprocess.selection, Config::Selection::Nms);
        QCOMPARE(config.postprocess.iou, 0.6f);
        QVERIFY(!config.postprocess.classAgnostic);
        QCOMPARE(config.postprocess.maxDetections, 50);
    }

    void readsEveryValueOfEveryChoice()
    {
        const Config a = parse(R"({"input": {"layout": "nchw", "resize": "stretch", "interpolation": "bilinear", "channels": "rgb"},
                                   "output": {"decoder": "yolo", "attributesFirst": false, "objectness": true},
                                   "postprocess": {"selection": "topk"}})");
        QCOMPARE(a.input.layout, Config::Layout::Nchw);
        QCOMPARE(a.input.resize, Config::Resize::Stretch);
        QCOMPARE(a.input.interpolation, Config::Interpolation::BilinearHalfPixel);
        QCOMPARE(a.input.channels, Config::ChannelOrder::Rgb);
        QCOMPARE(a.output.decoder, Config::Decoder::Yolo);
        QVERIFY(!a.output.attributesFirst);
        QVERIFY(a.output.objectness);
        QCOMPARE(a.postprocess.selection, Config::Selection::TopK);

        const Config b = parse(R"({"output": {"decoder": "final"}, "postprocess": {"selection": "none"}})");
        QCOMPARE(b.output.decoder, Config::Decoder::Final);
        QCOMPARE(b.postprocess.selection, Config::Selection::None);

        const Config c = parse(R"({"output": {"decoder": "detr", "boxes": "b", "logits": "l", "backgroundClass": 5000}})");
        QCOMPARE(c.output.backgroundClass, std::optional<int>(5000));
    }

    void aPresetsTensorNamesDoNotFollowAnotherDecoder()
    {
        // rfdetr names "dets" and "labels"; a manifest that asks for the final decoder gets neither
        const Config config = parse(R"({"format": "rfdetr", "output": {"decoder": "final"}})");
        QCOMPARE(config.output.decoder, Config::Decoder::Final);
        QVERIFY(config.output.boxes.isEmpty());
        QVERIFY(config.output.logits.isEmpty());
        // unless it names them itself
        const Config named = parse(R"({"format": "rfdetr", "output": {"decoder": "final", "boxes": "out"}})");
        QCOMPARE(named.output.boxes, QStringLiteral("out"));
    }

    void olderSpellingsStillWork()
    {
        // "thresholds" and a top-level "backgroundClass" predate "postprocess" and "output"
        const Config config = parse(R"({"format": "rfdetr", "thresholds": {"confidence": 0.4, "iou": 0.7},
                                        "backgroundClass": 90})");
        QCOMPARE(config.postprocess.confidence, 0.4f);
        QCOMPARE(config.postprocess.iou, 0.7f);
        QCOMPARE(config.output.backgroundClass, std::optional<int>(90));
    }

    void postprocessWinsOverThresholds()
    {
        const Config config = parse(R"({"thresholds": {"confidence": 0.4}, "postprocess": {"confidence": 0.6}})");
        QCOMPARE(config.postprocess.confidence, 0.6f);
    }

    void refusesInvalidManifests_data()
    {
        QTest::addColumn<QString>("manifest");
        QTest::addColumn<QString>("error");

        QTest::newRow("unknown format") << R"({"format": "ssd"})" << "unsupported format \"ssd\"";
        QTest::newRow("input not an object") << R"({"input": 640})" << "\"input\" must be an object";
        QTest::newRow("unknown layout") << R"({"input": {"layout": "chw"}})" << "input.layout must be one of";
        QTest::newRow("zero width") << R"({"input": {"width": 0}})" << "input.width must be an integer from 1";
        QTest::newRow("fractional height") << R"({"input": {"height": 1.5}})" << "input.height must be an integer";
        QTest::newRow("too large") << R"({"input": {"width": 100000}})" << "input.width must be an integer from 1 to 4096";
        QTest::newRow("pad above range") << R"({"input": {"padValue": 300}})" << "input.padValue must be a number";
        QTest::newRow("two means") << R"({"input": {"mean": [0.5, 0.5]}})" << "input.mean must be 3 numbers";
        QTest::newRow("zero std") << R"({"input": {"std": [1, 0, 1]}})" << "input.std must be 3 positive numbers";
        QTest::newRow("empty tensor name") << R"({"input": {"tensor": ""}})" << "input.tensor must be a non-empty string";
        QTest::newRow("unknown decoder") << R"({"output": {"decoder": "ssd"}})" << "output.decoder must be one of";
        QTest::newRow("objectness not a bool") << R"({"output": {"objectness": 1}})" << "output.objectness must be true or false";
        QTest::newRow("confidence zero") << R"({"postprocess": {"confidence": 0}})" << "postprocess.confidence must be a number in (0";
        QTest::newRow("confidence above one") << R"({"thresholds": {"confidence": 1.5}})" << "thresholds.confidence must be a number";
        QTest::newRow("unknown selection") << R"({"postprocess": {"selection": "all"}})" << "postprocess.selection must be one of";
        QTest::newRow("negative max") << R"({"postprocess": {"maxDetections": -1}})" << "postprocess.maxDetections must be an integer";
        QTest::newRow("detr without logits") << R"({"output": {"decoder": "detr", "boxes": "dets"}})"
                                              << "a \"detr\" decoder needs output.boxes and output.logits";
        QTest::newRow("background on yolo") << R"({"backgroundClass": -1})" << "only a \"detr\" decoder has a backgroundClass";
        QTest::newRow("confidence is zero as a float") << R"({"postprocess": {"confidence": 1e-50}})"
                                                        << "postprocess.confidence must be a number in (0";
        QTest::newRow("iou is zero as a float") << R"({"postprocess": {"iou": 1e-50}})" << "postprocess.iou must be a number in (0";
        QTest::newRow("std is zero as a float") << R"({"input": {"std": [1e-50, 1, 1]}})" << "input.std must be 3 positive numbers";
        QTest::newRow("mean is infinite as a float") << R"({"input": {"mean": [1e40, 0, 0]}})" << "input.mean must be 3 numbers";
        QTest::newRow("format is a number") << R"({"format": 5})" << "\"format\" must be a string";
        QTest::newRow("box on yolo") << R"({"output": {"box": "centre"}})" << "only a \"final\" decoder has output.box";
        QTest::newRow("units on detr") << R"({"format": "rfdetr", "output": {"units": "fractions"}})" << "only a \"final\" decoder has output.box";
        QTest::newRow("unknown box layout") << R"({"format": "final", "output": {"box": "xywh"}})" << "output.box must be one of";
        QTest::newRow("unknown units") << R"({"format": "final", "output": {"units": "mm"}})" << "output.units must be one of";
        QTest::newRow("typo in postprocess") << R"({"postprocess": {"confidance": 0.3}})"
                                              << "postprocess.confidance is not a setting; postprocess has confidence, selection";
        QTest::newRow("typo in input") << R"({"input": {"widht": 320}})" << "input.widht is not a setting";
        QTest::newRow("typo in output") << R"({"output": {"logit": "x"}})" << "output.logit is not a setting";
        QTest::newRow("unknown in thresholds") << R"({"thresholds": {"selection": "nms"}})" << "thresholds.selection is not a setting";
        QTest::newRow("objectness on final") << R"({"format": "final", "output": {"objectness": true}})"
                                              << "only a \"yolo\" decoder has output.objectness";
    }

    void refusesInvalidManifests()
    {
        QFETCH(QString, manifest);
        QFETCH(QString, error);
        QString message;
        QVERIFY(!Config::fromManifest(QJsonDocument::fromJson(manifest.toUtf8()).object(), &message));
        QVERIFY2(message.contains(error), qPrintable(message));
    }

    void containmentSuppressesSameClassPartialBox()
    {
        Config::Postprocess post;
        post.selection = Config::Selection::Nms;
        post.iou = 0.5f;
        post.classAgnostic = false;

        // Full-width bed and a partial bed mostly inside it; IoU is low so NMS alone keeps both.
        DetectorBox full{100.f, 50.f, 200.f, 80.f, 0.64f, 1, 1};
        DetectorBox partial{60.f, 50.f, 80.f, 70.f, 0.59f, 1, 1};
        QCOMPARE_GT(detectorBoxContainment(partial, full), 0.8f);
        QCOMPARE_LT(detectorBoxIou(partial, full), 0.5f);

        const auto kept = selectDetections({full, partial}, 2, post);
        QCOMPARE(kept.size(), size_t(1));
        QCOMPARE(kept.front().confidence, 0.64f);
    }

    void containmentDoesNotCrossClasses()
    {
        Config::Postprocess post;
        post.selection = Config::Selection::Nms;
        post.iou = 0.5f;
        post.classAgnostic = false;

        DetectorBox bed{100.f, 50.f, 200.f, 80.f, 0.64f, 1, 1};
        DetectorBox pillow{100.f, 50.f, 60.f, 40.f, 0.55f, 2, 2};
        QVERIFY(detectorBoxContainment(pillow, bed) >= 0.8f);

        const auto kept = selectDetections({bed, pillow}, 2, post);
        QCOMPARE(kept.size(), size_t(2));

        // A small object of another class inside a larger box is a separate find, also when
        // the pack's NMS is class-agnostic.
        post.classAgnostic = true;
        const auto agnostic = selectDetections({bed, pillow}, 2, post);
        QCOMPARE(agnostic.size(), size_t(2));

        DetectorBox partialBed{100.f, 50.f, 60.f, 40.f, 0.55f, 1, 1};
        const auto sameClass = selectDetections({bed, partialBed}, 2, post);
        QCOMPARE(sameClass.size(), size_t(1));
        QCOMPARE(sameClass.front().confidence, 0.64f);
    }

    void containmentKeepsLargerBoxAroundStrongerSmallOne()
    {
        Config::Postprocess post;
        post.selection = Config::Selection::Nms;
        post.iou = 0.5f;
        post.classAgnostic = true;

        // A small box scores higher than the large box that contains it; the large box is not
        // inside the small one, so both stay.
        DetectorBox large{100.f, 50.f, 200.f, 80.f, 0.6f, 1, 1};
        DetectorBox small{100.f, 50.f, 40.f, 30.f, 0.9f, 1, 1};
        QVERIFY(detectorBoxContainment(small, large) >= 0.8f);
        QVERIFY(detectorBoxContainment(large, small) < 0.8f);

        const auto kept = selectDetections({large, small}, 2, post);
        QCOMPARE(kept.size(), size_t(2));
    }

    void containmentComesFromTheManifest()
    {
        QString error;
        QJsonObject manifest{{"postprocess", QJsonObject{{"containment", 0}}}};
        auto config = DetectorConfig::fromManifest(manifest, &error);
        QVERIFY2(config, qPrintable(error));
        QCOMPARE(config->postprocess.containment, 0.f);

        Config::Postprocess post = config->postprocess;
        post.classAgnostic = false;
        DetectorBox full{100.f, 50.f, 200.f, 80.f, 0.64f, 1, 1};
        DetectorBox partial{60.f, 50.f, 80.f, 70.f, 0.59f, 1, 1};
        QCOMPARE(selectDetections({full, partial}, 2, post).size(), size_t(2));

        manifest = QJsonObject{{"postprocess", QJsonObject{{"containment", 1.5}}}};
        QVERIFY(!DetectorConfig::fromManifest(manifest, &error));

        QVERIFY(DetectorConfig::fromManifest(QJsonObject{}, &error));
        QCOMPARE(DetectorConfig::fromManifest(QJsonObject{}, &error)->postprocess.containment,
                 DetectorConfig::defaultContainment);
    }

    void iouOverrideMergesMoreThanPackDefault()
    {
        Config::Postprocess post;
        post.selection = Config::Selection::Nms;
        post.iou = 0.5f;
        post.classAgnostic = false;

        DetectorBox a{100.f, 100.f, 100.f, 100.f, 0.9f, 0, 0};
        DetectorBox b{140.f, 100.f, 100.f, 100.f, 0.8f, 0, 0};
        const float overlap = detectorBoxIou(a, b);
        QVERIFY(overlap > 0.2f);
        QVERIFY(overlap < 0.5f);

        post.containment = 0.f;
        const auto atPack = selectDetections({a, b}, 2, post);
        QCOMPARE(atPack.size(), size_t(2));

        const auto atUser = selectDetections({a, b}, 2, post, 0.2f);
        QCOMPARE(atUser.size(), size_t(1));
        QCOMPARE(atUser.front().confidence, 0.9f);
    }
};

QTEST_GUILESS_MAIN(TestDetectorConfig)
#include "tst_detectorconfig.moc"
