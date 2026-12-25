# COCO demo pack (built-in)

The **built-in** model pack for the public app: it recognises the 80 everyday object classes of
the [COCO](https://cocodataset.org) dataset (people, cats, dogs, birds, cars, cups, chairs and so
on). The model is [RF-DETR](https://github.com/roboflow/rf-detr) Nano by Roboflow, pretrained on
COCO, with a 384 x 384 input.

The model is not in this repository. Build the pack with Python 3.10 or newer in a venv (on macOS
the system `python3` is often 3.9 — use `python3.12` or similar):

```sh
python3.12 -m venv .venv-coco && source .venv-coco/bin/activate
pip install -r packs/coco-demo/requirements.txt
python packs/coco-demo/make_pack.py brand/klamsy/packs --force
```

This downloads the checkpoint (about 350 MB), exports it to ONNX, and writes `model.onnx`
(about 120 MB), `manifest.json` and `labels.json` to `brand/klamsy/packs/`. The Android and
desktop builds take the built-in pack only from the active brand's `packs/` folder (not from
`android/assets/pack`). If that folder already holds a pack, pass `--force` to replace it (it
then lists the old pack's other files, which stay in the folder and would be packaged too).
Then build the app as usual (see [BUILDING.md](../../BUILDING.md)). If you had built before
adding the pack:

- desktop: run the CMake configure step again, which is when it finds the pack and sets up
  copying it next to the executable;
- Android: delete the brand's `android-build/` under the build directory before building the
  APK again, or the old assets may be packaged.

To add the pack to an app that is already installed instead, write it to a folder of its own
and zip that folder, then choose the zip in **Settings → Models and classes → Add a pack (.zip)**:

```sh
python packs/coco-demo/make_pack.py coco-demo --force
zip -r coco-demo.zip coco-demo
```

| File | |
|---|---|
| `manifest.json` | `"id": "coco-demo"`, `"format": "rfdetr"`, confidence 0.5 |
| `labels.json` | class names keyed by COCO category id (`1` person, `18` dog, ...) |
| `make_pack.py` | downloads, exports and copies the files above |

Packs for other subjects are not built in: make one with
[tools/pack/make_pack.py](../../tools/pack/make_pack.py) and add it from a zip in Settings → Model
packs.

## Licences

- RF-DETR code and the Nano weights: Apache 2.0, as stated by Roboflow in the
  [rf-detr README](https://github.com/roboflow/rf-detr). Its XL and 2XL models are under a
  different licence (PML 1.0); this pack does not use them.
- COCO annotations: CC BY 4.0. The class names in `labels.json` come from COCO. The COCO images
  themselves are not redistributed here.
