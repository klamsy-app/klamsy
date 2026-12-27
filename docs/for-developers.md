# Klamsy for developers

One Qt 6 app (QML + C++) for Android, Windows, macOS and Linux. Build it, run the tests, and find
your way around in five minutes.

## Build and test

```sh
# Check, install, build the pack, build; without "android" it builds for this computer:
scripts/setup-and-build.sh android
scripts/run.sh android               # install on the connected phone; without "android", start
```

```sh
# Or step by step:
scripts/bootstrap.sh --install  # check and fetch what is missing, model pack too
scripts/build.sh desktop        # or: scripts/build.sh android [--release]
scripts/test-all.sh             # every unit test suite
```

`setup-and-build.sh` and `bootstrap.sh --install` also build the
[COCO demo pack](../packs/coco-demo/README.md) (Python 3.10 to 3.13, about 350 MB to download).
`build.sh` alone does not: without a pack recognition is off.

Windows: `.\scripts\bootstrap.ps1 -Install` and `.\scripts\build.ps1 desktop` from a VS Developer shell.
Everything else, including signing and troubleshooting: [BUILDING.md](../BUILDING.md).

## How a photo moves through the app

![Camera or gallery to DataController, then on-device or cloud recognition, boxes and edits, then export or upload](images/developer-flow.png)

| Folder | What lives there |
|---|---|
| `src/app` | `main.cpp`, the objects QML sees, the feature table per brand profile |
| `src/camera` | camera and capture |
| `src/data` | photos, annotations, SQLite, settings, export |
| `src/detection` | the ONNX detector and the pack manifest parser |
| `src/packs` | installing and switching packs |
| `src/cloud` | cloud packs and the "Add a cloud model" wizard |
| `src/upload` | sending annotated photos to a server, Roboflow or Hugging Face |
| `src/platform` | Android-only code (JNI, permissions) behind `Q_OS_ANDROID` |
| `qml/` | the screens: `Main.qml` at the root, the rest by area |
| `brand/` | names, icons, theme and built-in pack per app; see [Make your own app](own-build.md) |
| `tests/` | one folder per suite; `tests/visual` compares screenshots |

## Reference

- [Pack manifest](reference/pack-manifest.md), [cloud packs](reference/cloud-packs.md),
  [export format](reference/export-format.md)
- [Brand directory](reference/brand.md)
- [Contributing](../CONTRIBUTING.md) and [good first issues](good-first-issues.md)

Working with an AI coding agent? [AGENTS.md](../AGENTS.md) is the start; each source folder has
its own `AGENTS.md` that the agent reads only when it works there.
