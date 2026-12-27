# Pack manifest reference

Every key a model pack's `manifest.json` can hold. For what a pack is and how to make one, start
with [Model packs](../model-packs.md). Cloud packs: [cloud-packs.md](cloud-packs.md).

A pack is a folder (or a zip of that folder):

```
my-pack/
  manifest.json
  model.onnx
  labels.json        (optional)
```

## manifest.json

```json
{
    "id": "street-objects",
    "name": "Street objects",
    "version": "1",
    "task": "detect",
    "format": "yolov8",
    "model": "model.onnx",
    "input": { "width": 640, "height": 640 },
    "postprocess": { "confidence": 0.5, "iou": 0.5 },
    "labels": "labels.json",
    "infoUrl": "https://example.org/catalog",
    "notice": "Check every result yourself."
}
```

| Field | Required | Default | Meaning |
|---|---|---|---|
| `model` | `model` or `cloud` | | ONNX file inside the pack |
| `cloud` | `model` or `cloud` | | a model that runs on a server instead, see [Cloud packs](cloud-packs.md) |
| `id` | yes | | 1 to 64 letters, digits, `.`, `_` or `-`, not starting with `.`; saved boxes remember it, see [Class ids](#class-ids) |
| `name`, `version` | no | | shown to people and in logs |
| `task` | no | `detect` | only `detect` is supported |
| `format` | no | `yolov8` | a preset for `input`, `output` and `postprocess`, see [Formats](#formats) |
| `input`, `output`, `postprocess` | no | from `format` | how the model is run, see [Detector settings](#detector-settings) |
| `labels` | no | | a file in the pack, or the same object inline (see below) |
| `infoUrl` | no | | http(s) page the info button opens when a class has no link of its own |
| `notice` | no | | text shown under every photo while the pack is used |

`translations` (optional) gives the pack's `name` and `notice` in another language, keyed by the
two-letter code of the language the app is in: `{"uk": {"name": "…", "notice": "…"}}`. A missing
entry falls back to the values above. Class names are not translated: they go into the export.

A pack that fails to load turns recognition off, and the app says why when you open a photo.

## Formats

`format` picks a preset; `input`, `output` and `postprocess` then change any part of it. A model
that one of the presets fits needs nothing else.

| `format` | For | What the preset sets |
|---|---|---|
| `yolov8` (default), `yolov9`, `yolo11`, `yolo12`, `yolo26` | `yolo export format=onnx` of YOLOv8, YOLOv9, YOLO11, YOLO12 and YOLO26 detection models | photo stretched to the input size, RGB 0..1, decoder `yolo`, non-maximum suppression |
| `yolov5` | YOLOv5 and YOLOv7 exports, with an objectness column | as `yolov8`, plus `output.attributesFirst: false`, `output.objectness: true` |
| `rfdetr` | `export()` of the [rfdetr](https://github.com/roboflow/rf-detr) package | bilinear resize without antialiasing, ImageNet mean and standard deviation, decoder `detr` with outputs `dets` and `labels`, selection `topk` |
| `final` (also `yolov10`) | models with the selection built in and one `[1, boxes, 6]` output of x1, y1, x2, y2 in pixels, score, class: YOLOv10, and YOLO26 exported with `end2end=True` or `nms=True` (both checked) | decoder `final`, selection `none` |
| `rtdetr` | RT-DETR exported by Ultralytics (`[1, 300, 6]` of centre x, y, width, height as fractions of the input, score, class) | decoder `final` with `output.box: centre`, `output.units: fractions`, bilinear resize, Ultralytics' per-class NMS at IoU 0.7 |

## Detector settings

All keys are optional; a key a section does not have is an error, so a typo is caught. The tests in
`tests/detector-config` read each key and each of its values.

### input

| Key | Values | Default | Meaning |
|---|---|---|---|
| `tensor` | name | the model's only input | the name of the input the photo goes to; the model must have just one input, so this can only confirm it |
| `layout` | `nchw`, `nhwc` | `nchw` | `[1, 3, H, W]` or `[1, H, W, 3]` |
| `width`, `height` | 1–4096 | 640 | input size; used only when the model's own size is dynamic |
| `resize` | `stretch`, `letterbox` | `stretch` | `letterbox` keeps the aspect ratio and pads the rest, as Ultralytics does |
| `interpolation` | `smooth`, `bilinear` | `smooth` | `bilinear` is without antialiasing at half-pixel centres, as torchvision's `resize(antialias=False)` and OpenCV's `INTER_LINEAR` |
| `padValue` | 0–255 | 114 | the grey a letterboxed photo is padded with |
| `channels` | `rgb`, `bgr` | `rgb` | colour order in the tensor |
| `mean`, `std` | 3 numbers each | 0, 0, 0 and 1, 1, 1 | each value is `(pixel / 255 - mean) / std`, in the order of `channels` |

### output

| Key | Values | Default | Meaning |
|---|---|---|---|
| `decoder` | `yolo`, `detr`, `final` | `yolo` | how the output is read, see below |
| `boxes` | name | the model's first output | the output with the boxes (`yolo`, `final`) or the box output (`detr`) |
| `logits` | name | | `detr`: the class logits output |
| `attributesFirst` | true, false | true | `yolo`: `[1, 4 + classes, boxes]` (Ultralytics) or `[1, boxes, 4 + classes]` (YOLOv5/v7) |
| `objectness` | true, false | false | `yolo`: a score column after the box; the class score is multiplied by it |
| `backgroundClass` | integer | | `detr`: a logit slot that is not a class, `-1` for the last (see below) |
| `box` | `corners`, `centre` | `corners` | `final`: the four numbers are x1, y1, x2, y2, or centre x, y, width, height |
| `units` | `pixels`, `fractions` | `pixels` | `final`: of the input, or 0..1 fractions of it |

The decoders:

- **`yolo`**: one row per box: centre x, y, width, height in input pixels, then (with
  `objectness`) an objectness score, then one score per class. A box keeps its best class and is a
  candidate when that score is at or above the confidence threshold.
- **`detr`**: boxes `[1, queries, 4]` (centre x, y, width, height as fractions of the input) and
  logits `[1, queries, classes]`; the score is the logit's sigmoid. As in rfdetr, every (query,
  class) pair scoring above the threshold is a candidate.
- **`final`**: one output `[1, boxes, 6]`: four box numbers (`output.box`, `output.units`: by default
  x1, y1, x2, y2 in input pixels), score, class index. A box is a candidate when its score is at or
  above the threshold.

A model whose output fits none of these needs a new decoder in `src/detection/onnxdetector.cpp`. Exporting it
with the selection built in, so that it fits `final`, avoids that. The app feeds the model one input,
the photo: a model with more inputs (the stock RT-DETR and D-FINE exports take the image size too)
is refused when the pack loads.

### postprocess

| Key | Values | Default | Meaning |
|---|---|---|---|
| `confidence` | (0, 1] | 0.5 | the score a box needs |
| `selection` | `nms`, `topk`, `none` | `nms` | `nms`: greedy non-maximum suppression; `topk`: the best boxes, at most as many as the model has queries; `none`: every candidate |
| `iou` | (0, 1] | 0.5 | `nms`: the overlap at which a box suppresses another |
| `classAgnostic` | true, false | true | `nms`: a box suppresses boxes of every class, or only of its own class (Ultralytics' default is per class) |
| `maxDetections` | 0 or more | 0 | at most this many boxes; 0 is no limit, or the number of queries for `topk` |
| `containment` | [0, 1] | 0.8 | `nms`: a lower-scoring box with at least this share of its own area inside a kept box of its own class is dropped (never across classes, even with `classAgnostic`); 0 turns this off |

These are set in the manifest only. **Duplicate boxes** changes `iou` for one installed on-device
pack (not a cloud pack): **Settings → Projects**, the pencil, **Photos and boxes**; the app has no
setting for `confidence`.

`thresholds.confidence` and `thresholds.iou`, and a `backgroundClass` at the top of the manifest,
are older spellings that still work; `postprocess` and `output` win when both are given. A key that
`input`, `output`, `postprocess` or `thresholds` does not have is an error.

A decoder that does not fit the model's output is reported when recognition starts, not in the
dark: a `final` or `yolo` pack whose output holds a score above 1, or a `final` class that is not a
small whole number, is refused with a message naming the setting to check.

Boxes are mapped back from the input to the photo, undoing the stretch or the letterbox, and a box that
reaches past the photo (into a letterbox's padding, say) is cut at its edge.

### Examples

A YOLO11 model, run the way Ultralytics runs it (letterbox, OpenCV-style resize, NMS per class):

```json
{ "id": "my-yolo11", "format": "yolo11", "model": "model.onnx",
  "input": { "resize": "letterbox", "interpolation": "bilinear" },
  "postprocess": { "confidence": 0.25, "iou": 0.7, "classAgnostic": false } }
```

A YOLOv10 model, or YOLO26 exported with `end2end=True`, whose output is already the final boxes:

```json
{ "id": "my-yolov10", "format": "final", "model": "model.onnx",
  "input": { "resize": "letterbox", "interpolation": "bilinear" } }
```

An RF-DETR model fine-tuned on your own classes, with a background logit:

```json
{ "id": "my-rfdetr", "format": "rfdetr", "model": "model.onnx", "output": { "backgroundClass": -1 } }
```

A model fine-tuned with rfdetr usually has one more logit than classes, the last one for
"background"; `backgroundClass: -1` keeps that slot from being reported as a class. RF-DETR's
COCO checkpoints have no such slot (their last logit is COCO class 90); leave it out for them.

The first example uses Ultralytics' own `predict` defaults (confidence 0.25, IoU 0.7).

## Class ids

Boxes carry a class id. If the model's `names` metadata maps output indices to numbers, for
example `{0: '12', 1: '3'}`, the number is the class id; otherwise the output index is.

Saved annotations keep only the class id and the pack's `id`. So a new version of a pack, with
the same `id`, must keep every class id meaning the same object: add new ids, never renumber
or reuse one. A pack whose classes mean something else needs a new `id`.

## labels.json

Keyed by class id. A value is a name, or an object with a name, a description and a link:

```json
{
    "0": "person",
    "2": { "name": "car", "description": "Any passenger car", "infoUrl": "https://example.org/car" }
}
```

A box shows its class name and score. The info button next to it opens the class's `infoUrl`,
else the pack's `infoUrl`; with neither, there is no info button. When the optional cloud
backend has synced class names, those names win over the built-in pack's. A class the pack does
not name is shown by its number.

## Zip file

**Settings → Models → Add a model (.zip)** installs a pack from a zip.

- The zip holds `manifest.json` and the files it names, at its root or inside one folder.
- `id` is 1 to 64 letters, digits, `.`, `_` or `-`, not starting with `.`. A pack with the id of
  an added pack replaces it; the built-in pack's id is refused.
- At most 256 entries and 512 MB unpacked on Android (2 GB on a computer). Symlinks and paths
  with `..` are refused.
- An invalid manifest is not installed. A model that does not fit its manifest installs, and
  recognition then says why it is off.

## Checking a pack on a desktop

`tools/detector-cli` runs the same detector code on a desktop and prints the boxes as JSON, see
its [README](../../tools/detector-cli/README.md).
