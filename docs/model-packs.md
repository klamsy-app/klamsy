# Model packs

A model pack teaches Klamsy one subject. It is a small folder with a model and the names of what
the model finds. Klamsy comes with a [COCO demo pack](../packs/coco-demo/README.md) that knows
80 everyday things; you add any other subject as a pack.

![Settings, the models](images/settings-packs.png)

## Add a model on the phone

**Settings → Models**, then:

- **Add a model (.zip)** for a pack someone gave you, or one you made below.
- **Add a cloud model** for a model that runs on [Roboflow](https://roboflow.com) or on your own
  server. A short wizard asks for the model, the API key and your permission to send photos
  there. Details: [cloud packs](reference/cloud-packs.md).

![Add a cloud model, with the list of services open](images/cloud-wizard.png)

Klamsy then asks whether to add the model to the open project: press **Add to the project**. To use
a model from a `.zip` in another project too, open **Settings → Projects**, tap the pencil, then
**Add a model**. A cloud model joins only the project that is open when you add it, so open that
project first.

Add packs only from people you trust. A pack decides what the app calls each object, and its
model is run on your device.

## Make a pack from your model

Export your model to ONNX, then:

```sh
python tools/pack/make_pack.py best.onnx --format yolo11 --name "Garden birds"
```

You get `garden-birds.zip`, ready for **Add a model (.zip)**. `--names names.txt` gives the class
names, one per line, when the model does not carry them.

| Your model | `--format` |
|---|---|
| YOLOv8, YOLOv9, YOLO11, YOLO12, YOLO26 (`yolo export format=onnx`) | `yolov8`, `yolov9`, `yolo11`, `yolo12`, `yolo26` |
| YOLOv5, YOLOv7 | `yolov5` |
| YOLOv10, or any model that outputs its final boxes | `final` |
| RT-DETR exported by Ultralytics | `rtdetr` |
| [RF-DETR](https://github.com/roboflow/rf-detr) (add `--background-last` if you trained it on your own classes) | `rfdetr` |

Something else? The [manifest reference](reference/pack-manifest.md) has every setting: input
size, letterbox, thresholds, tensor layouts and more.

## Check a pack on a computer

`tools/detector-cli` runs the app's own detector on photos and prints the boxes, so you can
compare them with what your training tool finds: [detector-cli](../tools/detector-cli/README.md).

## Build a pack into your own app

Put the pack folder in your brand's `packs/` and rebuild: see [Make your own app](own-build.md).
