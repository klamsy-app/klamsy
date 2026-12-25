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
    "minConfidence": 0.46,
    "minOtherConfidence": 0.30,
    "otherProjectLead": 0.10,
    "chances": [[0.475, 0.50], [0.525, 0.53], [0.575, 0.60], [0.65, 0.68], [0.75, 0.76], [1.0, 0.82]],
    "otherChances": [[0.275, 0.05], [0.375, 0.10], [0.475, 0.17], [0.575, 0.23], [0.675, 0.35]]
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
| `matching.minConfidence` | When the first name has less, no name is offered. |
| `matching.minOtherConfidence` | A second or third name with less is left out. |
| `matching.otherProjectLead` | The open project's third name gives way to the best name of another project when that one's chance is higher by at least this much. |
| `matching.chances` | For the first name: pairs of confidence and the measured chance that such a name is right, both rising. Between the points the chance is interpolated; outside them it is that of the nearest point. |
| `matching.otherChances` | The same for the names after the first. |

**Confidence:** an object scores the mean cosine similarity of its three closest examples, or of all
when it has fewer. The confidence in the first name is the similarity of the closest example of all
plus its lead over the second name's score (no lead when there is only one name); in another name, the
same similarity less how far it is behind the first.

The numbers in `matching` belong to one model: measure them again for another. Those above are for
DINOv2-small with registers, measured on 200 photos of everyday objects with 40 classes: 80 % of the
right first names are kept, 30 % of the first names shown are wrong, and 27 % of the objects the memory
does not know get a name (5 examples a class; 67, 33 and 19 % with one example). With 10 classes a
name is right more often than the chance shown.

`otherProjectLead` was measured by dividing the classes between two projects at random, and counting only
the boxes where the third place was contested (40 classes, 5 examples each). At 0.10 the right name is
shown 42 to 48 points more often when the object is one of the other project, and 1 to 4 points less often
when it is one of the open project. A larger lead costs the first and hardly changes the second.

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
