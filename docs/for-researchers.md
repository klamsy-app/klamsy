# Klamsy for researchers

Label photos in the field, take a dataset home, train, and bring the model back to the phone.
Everything below is a phone tap or one Python command (Python 3.9+, no extra packages).

![Photos in the field, Klamsy recognizes and you draw or fix, export a YOLO and COCO dataset, train, then make_pack.py returns a pack zip to Klamsy](images/researcher-flow.png)

## 1. Collect and label

Take photos with Klamsy or open them from the gallery. Fix the boxes it suggests and add your
own: [Using Klamsy](use-the-app.md).

## 2. Export the dataset

**Settings → Export (YOLO + COCO)**, then send the zip to your computer. The
photos are upright and carry no GPS, camera or time.

```sh
python tools/dataset/summary.py annotations.zip --extract my-dataset
# 120 photos, 97 with boxes, 311 boxes
#   robin    180
#   sparrow  131
```

`my-dataset/` has `data.yaml` and `labels/` for YOLO and `annotations.json` for COCO.
Layout: [export format](reference/export-format.md).

![Export finished: 22 photos with 41 boxes](images/export-zip.png)

## 3. Train

Use the tool you already know. For example, with Ultralytics:

```sh
yolo train model=yolo11n.pt data=my-dataset/data.yaml epochs=100
yolo export model=runs/detect/train/weights/best.pt format=onnx
```

Or upload the zip to Roboflow, or fine-tune [RF-DETR](https://github.com/roboflow/rf-detr).

## 4. Put the model on the phone

```sh
python tools/pack/make_pack.py runs/detect/train/weights/best.onnx --format yolo11 --name "Garden birds"
```

This writes `garden-birds.zip`. Send it to the phone and add it with **Settings → Models →
Add a model (.zip)**, then **Add to the project**. Class names are read from an Ultralytics model when the `onnx`
package is installed; otherwise pass `--names names.txt`, one name per line.

Supported models and every manifest setting: [Model packs](model-packs.md) and the
[manifest reference](reference/pack-manifest.md).

## Keep your class ids

A saved box remembers its class *number*. When you train a new version, keep each number
meaning the same thing and only add new ones. Give the pack a new `--id` if the classes change
meaning.
