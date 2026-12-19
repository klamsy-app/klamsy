# Agent notes: src/detection

The on-device detector and the pack manifest parser. Every manifest key is in
[docs/reference/pack-manifest.md](../../docs/reference/pack-manifest.md); keep that page in step
with `detectorconfig.cpp` and `modelpack.cpp`. Tests: `tests/detector-config`.

## Rules

- Nothing about a model is hard-coded: sizes, thresholds, layouts and names come from the pack.
  The manifest's settings always win over a format preset.
- A change to the detector needs a before/after run of `tools/detector-cli` on the same photos
  and pack, compared byte for byte (see its README).
- A new output layout gets a decoder in `onnxdetector.cpp` and a `format` preset with a test.

## How the presets were checked

Checked with `tools/detector-cli` on COCO photos at confidence 0.5 and IoU 0.5. The first
example in the reference uses Ultralytics' own `predict` defaults (confidence 0.25, IoU 0.7).

- YOLO11 with the first example's input and per-class NMS against Ultralytics' own predictions:
  the same 36 boxes, within 0.6 pixels.
- YOLOv10 with the second: 33 of Ultralytics' 34 boxes, within 1.8 pixels; the missing one scored
  0.545, at the threshold, where the small difference in resizing decides.
- YOLO12 and YOLOv9 (`yolo12n`, `yolov9t`), against Ultralytics running the same ONNX file: the same 34
  and 33 boxes, within 0.02 pixels.
- RT-DETR (`rtdetr-l`, format `rtdetr`), against Ultralytics running the same ONNX file: 55 of its 57 boxes,
  within 4.2 pixels; the other two score 0.50 and 0.51, at the threshold. The photo is resized slightly
  differently, which a DETR model feels more than a YOLO one.
- YOLO26 (Ultralytics 8.4), both exports, against Ultralytics running the same ONNX file: the plain
  export with `yolo26` and per-class NMS gives the same 35 boxes, and the `end2end` export with
  `final` the same 33, within 0.03 pixels and with the same scores. (Ultralytics' own `.pt` model
  differs from either ONNX by up to 34 pixels, because it pads photos to a rectangle, not to the
  640 square the ONNX file takes.)
- `yolov5`, `nhwc` and `bgr`: YOLO11 wrapped so that its output has the YOLOv5 layout with an
  objectness column of 1, or its input is NHWC, or BGR; each gives byte-identical boxes to the
  plain model.