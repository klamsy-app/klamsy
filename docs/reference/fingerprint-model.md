# Fingerprint model

The memory of examples suggests names for a box by comparing its fingerprint with those of boxes
named before. The model that makes fingerprints is a folder with two files: the ONNX file and
`fingerprint.json`, which holds everything the app needs to know about it. Another model means other
files, not other code. Without a usable folder the memory is off.

```json
{
  "model": "model.onnx",
  "sha256": "<checksum of model.onnx>",
  "input": {
    "size": 224,
    "mean": [0.485, 0.456, 0.406],
    "std": [0.229, 0.224, 0.225],
    "pad": [124, 116, 104]
  },
  "output": "embedding",
  "matching": {
    "minSimilarity": 0.40,
    "chances": [[0.40, 0.30], [0.45, 0.36], [0.55, 0.54], [0.65, 0.70]]
  }
}
```

| Key | Meaning |
|---|---|
| `model` | The ONNX file, in the same folder. |
| `sha256` | Its checksum. A file with another one is not used. |
| `input.size` | The model takes a square of this many pixels. |
| `input.mean`, `input.std` | Red, green, blue, for colours from 0 to 1. |
| `input.pad` | The colour around a box that is not square, from 0 to 255. |
| `output` | The output to read. Optional: the first one. |
| `matching.minSimilarity` | Below this cosine similarity no name is offered. |
| `matching.chances` | Pairs of similarity and the measured chance that such a name is right, both rising. Between the points the chance is interpolated; outside them it is that of the nearest point. |

The numbers in `matching` belong to one model: measure them again for another.

**The ONNX file** must load in the ONNX Runtime the app ships (1.16.3) and have one input, a float
tensor `[1, 3, size, size]`, and an output of one row of floats, such as `[1, 384]`. A model that
returns a row for every patch has to be exported with the row or the average that is to be used.

**What the model sees:** the photo inside the box, padded to a square, resized with a bicubic filter
that averages when it makes the picture smaller, as Pillow does.

**Changing the model:** fingerprints are kept with an id made from the checksum, `input` and
`output`. Those of another model stay in the file unused, and count again if that model returns.

## Checking a model

`tests/fingerprint-model` compares the app with fingerprints made elsewhere, for example in Python:

```sh
KLAMSY_FINGERPRINT_REFERENCE=<folder> build-test-fingerprint-model/tst_fingerprintmodel
```

The folder has the model, `fingerprint.json`, the photos and `reference.json`, a list of
`{"photo": "a.png", "box": [x, y, width, height], "fingerprint": [...]}`. Every cosine similarity
must be 0.99 or more. Without the variable the comparison is skipped.
