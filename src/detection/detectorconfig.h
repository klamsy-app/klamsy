#ifndef DETECTORCONFIG_H
#define DETECTORCONFIG_H

#include <QJsonObject>
#include <QString>

#include <array>
#include <optional>

// How the detector runs a model pack's model: how a photo becomes the input tensor, how the
// output tensors become boxes, and which boxes are kept. Read from the pack's manifest.json, so
// a model the app has a decoder for runs without rebuilding the app (docs/reference/pack-manifest.md).
//
// The manifest's "format" picks a preset (formatPreset()); "input", "output" and "postprocess"
// then override any part of it.
struct DetectorConfig {
    // Pixel values are read as 0..pixelRange before "normalize" is applied
    static constexpr float pixelRange = 255.f;
    static constexpr int colorChannels = 3;
    // The size YOLOv8 and YOLO11 are trained and exported at by default
    static constexpr int defaultInputSize = 640;
    // The grey Ultralytics pads a letterboxed photo with, in 0..pixelRange
    static constexpr float defaultPadValue = 114.f;
    static constexpr float defaultConfidence = 0.5f;
    static constexpr float defaultIou = 0.5f;
    static constexpr float defaultContainment = 0.8f;
    // Upper bound on any configured input side; far above what a phone can run
    static constexpr int maxInputSize = 4096;
    // Class indices run from 0 below this: far above any dataset (LVIS has about 1200 classes), and a
    // bound so that a corrupt "names" entry, output column or class name list cannot ask for a huge table
    static constexpr int maxClassIndex = 1 << 16;

    enum class Resize {
        Stretch,   // scale to the input size, ignoring the aspect ratio
        Letterbox, // keep the aspect ratio, centre, pad the rest with padValue
    };
    enum class Interpolation {
        Smooth,            // Qt's smooth scaling (QImage::scaled with Qt::SmoothTransformation)
        BilinearHalfPixel, // bilinear without antialiasing, as torchvision's resize(antialias=False)
    };
    enum class Layout {
        Nchw, // [batch, channel, height, width]
        Nhwc, // [batch, height, width, channel]
    };
    enum class ChannelOrder { Rgb, Bgr };

    enum class Decoder {
        // One tensor with a row per box: centre x, y, width, height in input pixels, then
        // [objectness,] one score per class. YOLOv5/v7/v8/v9/YOLO11 exported without NMS.
        Yolo,
        // DETR-style models exported with raw outputs, as rfdetr's export() does: a boxes tensor
        // [1, queries, 4] of centre x, y, width, height as fractions of the input, and a logits
        // tensor [1, queries, classes].
        Detr,
        // Post-processing done inside the model (YOLOv10, YOLO26 end-to-end exports, RT-DETR
        // exported by Ultralytics): one tensor [1, boxes, 6] of four box numbers (output.box and
        // output.units say how they are laid out), score, class. Other NMS exports with a different
        // column order (YOLOv7 end2end) do not fit.
        Final,
    };
    // Where a box's four numbers are, for the Final decoder
    enum class BoxLayout {
        Corners, // x1, y1, x2, y2
        Centre,  // centre x, y, width, height
    };
    enum class BoxUnits {
        Pixels,    // of the input
        Fractions, // 0..1 of the input
    };
    enum class Selection {
        Nms,  // greedy non-maximum suppression at postprocess.iou
        TopK, // the best (box, class) pairs, at most maxDetections; for DETR models
        None, // every box above the confidence threshold; for models that already selected
    };

    struct Input {
        QString tensor; // empty: the model's first input
        Layout layout = Layout::Nchw;
        // Used only when the model's input size is dynamic; a fixed size in the model wins
        int width = defaultInputSize;
        int height = defaultInputSize;
        Resize resize = Resize::Stretch;
        Interpolation interpolation = Interpolation::Smooth;
        float padValue = defaultPadValue;
        ChannelOrder channels = ChannelOrder::Rgb;
        // value = (pixel / pixelRange - mean) / std, per channel in `channels` order
        std::array<float, colorChannels> mean{0.f, 0.f, 0.f};
        std::array<float, colorChannels> std{1.f, 1.f, 1.f};
    };

    struct Output {
        Decoder decoder = Decoder::Yolo;
        // Yolo: the box tensor; empty: the model's first output.
        // Detr: the boxes tensor. Final: the detections tensor.
        QString boxes;
        QString logits; // Detr: the class logits tensor
        // Yolo: rows are [4 + classes, boxes] (Ultralytics) when true, [boxes, 4 + classes]
        // (YOLOv5/v7) when false
        bool attributesFirst = true;
        bool objectness = false; // Yolo: a score column before the class scores (YOLOv5/v7)
        // Final: how the first four numbers of a row are laid out
        BoxLayout box = BoxLayout::Corners;
        BoxUnits units = BoxUnits::Pixels;
        // Detr: a logit slot that is not a class; negative counts from the end
        std::optional<int> backgroundClass;
    };

    struct Postprocess {
        float confidence = defaultConfidence;
        Selection selection = Selection::Nms;
        float iou = defaultIou;
        // Nms: a box suppresses overlapping boxes of every class (true), or only of its own
        // class (false, as Ultralytics does by default)
        bool classAgnostic = true;
        int maxDetections = 0; // 0: no limit, or for TopK the model's number of queries
        // Nms: a lower-scoring box with at least this share of its area inside a kept box of
        // its own class is dropped, whatever classAgnostic says; 0 turns this off
        float containment = defaultContainment;
    };

    Input input;
    Output output;
    Postprocess postprocess;

    // The preset for a manifest "format": "yolov8" (also "yolov9", "yolo11", "yolo12", "yolo26"),
    // "yolov5", "rfdetr", "rtdetr" (the Ultralytics export), "final" (also "yolov10") or
    // "final". std::nullopt for an unknown format.
    static std::optional<DetectorConfig> formatPreset(const QString &format);

    // Reads "format", "input", "output", "postprocess", and the older "thresholds" and
    // "backgroundClass", from a manifest. std::nullopt and *error when a value is invalid.
    static std::optional<DetectorConfig> fromManifest(const QJsonObject &manifest, QString *error);
};

#endif // DETECTORCONFIG_H
