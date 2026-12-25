# AGENTS.md

Short guidance for coding agents on this Qt 6 (QML + C++) app. How-to detail lives in
[BUILDING.md](BUILDING.md), [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/](docs/).

## What this is

On-device (or cloud-pack) object recognition in photos, box correction, YOLO + COCO export.
Android builds use Qt 6.12.1, NDK r30, JDK 21 and API 28+ (Qt 6.12.1 verified on a phone via the CI APK; the built-in COCO pack recognises offline). Desktop builds take Qt 6.8 or newer. Windows / macOS desktop work; Linux
desktop builds and runs from the build directory. Default brand: Klamsy (`org.klamsy.app`). Other brands use
`-DBRAND_DIR=brand/<name>`.

## Build, test, install

Do not ask the human for toolchain paths — use the scripts (they detect `$HOME/Qt`,
`ANDROID_SDK_ROOT` / Homebrew commandlinetools, JDK 21, and KDAB `android_openssl`).

```sh
scripts/setup-and-build.sh desktop   # check, install after one confirmation, pack, build
scripts/bootstrap.sh                 # report deps; --install to fetch missing ones
scripts/build.sh desktop             # → build-desktop/bin/klamsy
scripts/build.sh android             # → debug APK path printed at the end
```

Windows: `.\scripts\bootstrap.ps1` / `.\scripts\build.ps1 desktop|android` from a VS Developer
shell (`cl` on PATH). Optional: `BRAND_DIR=brand/<name>`, `--release` / `-Release`. One build
directory keeps its cached brand; switching brand needs a fresh directory. Details:
[BUILDING.md](BUILDING.md). Presets: `CMakePresets.json` (`desktop`, `android`, `*-release`).

**Unit tests** (every `tests/*` suite except visual):

```sh
scripts/test-all.sh
```

On Windows run that script from Git Bash or WSL (there is no `test-all.ps1`).

| Suite | Build dir | Binary |
|---|---|---|
| annotation-export | build-test-annotation-export | tst_annotationexport |
| project-store | build-test-project-store | tst_projectstore |
| example-memory | build-test-example-memory | tst_examplememory |
| fingerprint-model | build-test-fingerprint-model | tst_fingerprintmodel |
| upload-destination | build-test-upload-destination | tst_uploaddestination |
| cloud-wizard | build-test-cloud-wizard | tst_cloudwizard |
| pack-library | build-test-pack-library | tst_packlibrary |
| pack-manager | build-test-pack-manager | tst_packmanager |
| cloud-model | build-test-cloud-model | tst_cloudmodel |
| detector-config | build-test-detector-config | tst_detectorconfig |
| ui-layout | build-test-ui-layout | tst_uilayout |
| app-features | build-test-app-features | tst_appfeatures |
| camera-resolution | build-test-camera-resolution | tst_cameraresolution |
| catalog-names | build-test-catalog-names | tst_catalognames |

**Visual suite** (desktop offscreen goldens): `scripts/visual-test.sh build-test-visual`.
Never regenerate goldens without a human decision (no `--update` unless asked).

**Install APK** (device connected; do not run `adb` unless the human asked for a device step):

```sh
adb install -r build-android/android-build/build/outputs/apk/debug/android-build-debug.apk
```

Other checks: `scripts/test-brand-config.sh` after brand/CMake brand changes; `qmllint` on
changed QML; detector changes → [tools/detector-cli](tools/detector-cli/README.md) before/after
JSON diff. A successful build is not a device test.

**Do not:** commit/push/stash/checkout unless asked; put secrets, weights, or personal paths in
docs/scripts; renumber pack class ids; regenerate visual goldens unilaterally; add
`brand/*/packs/` weights or brand `cloud-config.json` in a public tree.

## Map

C++ lives under `src/<area>/` (`app`, `camera`, `cloud`, `data`, `detection`, `memory`,
`packs`, `platform`, `upload`). Files include each other by file name; `cmake/SourceDirs.cmake` adds
every area to the include path of the app, the tests and the tools.

QML: `Main.qml` at the root, the rest in `qml/<area>/` (`camera`, `photo`, `sheets`, `packs`,
`settings`, `mascot`, `style`, `components`). A file in `qml/<area>/` imports `"../.."` (the app
module, which lists every type) and `".."` (`qml/qmldir`, which the tests use when they load QML
from the source tree). A new QML type goes in `CMakeLists.txt` and in `qml/qmldir`.

- `src/app/main.cpp` — controllers as QML context properties (`dataController`, `SettingsManager`,
  `cameraController`, `packManager`, `AppFeatures`, …).
- `src/data/dataobject.*` — photos, recognition, annotations, export.
- `src/detection/onnxdetector.*` / `src/detection/modelpack.*` / `src/detection/detectorconfig.*` — on-device detection from a pack
  (`manifest.json`); no sizes/thresholds/layouts hard-coded — see [docs/reference/pack-manifest.md](docs/reference/pack-manifest.md).
- `src/cloud/cloudmodel.*` / `src/cloud/cloudrecognizer.*` — cloud packs; `DataController::recognizeInBackground`
  picks device vs cloud by the active pack.
- `src/cloud/cloudwizard.*` + `qml/packs/CloudPackWizard.qml` — “Add a cloud pack”; `PackManager` create/test.
- `qml/packs/PackEditDialog.qml` — edit installed pack (labels; cloud consent/key).
- `src/upload/uploaddestination.*` / `src/upload/uploadmanager.*` — per-pack upload destinations (kind, key, size);
  consent per host; `AiModelController` posts what each pack's destination builds.
- `src/packs/packlibrary.*` / `src/packs/packmanager.*` — install packs; active pack for QML; annotations store
  `Annotations.PackID`.
- `src/data/sqldatamanager.*` — SQLite; `src/data/settingsmanager.*` — `config.ini`.
- `src/memory/` — memory of examples: names for a drawn box from the boxes named before. No screen uses
  it yet and the app ships no model for it. `examplestore.*`: fingerprints in an SQLite file of its own,
  shared by all projects. `examplematch.*`: at most three names. `objectlinks.*`: classes of different
  projects become one object only when a person says so. `onnxfingerprinter.*`: runs the model, off the
  UI thread through `fingerprintqueue.h`. Nothing about the model is in the code, its threshold
  included: [docs/reference/fingerprint-model.md](docs/reference/fingerprint-model.md).
- `src/cloud/cloudconfig.*` — optional cloud backend from bundled `cloud-config.json`; without it, offline.
- `src/data/annotationexport.*` — YOLO + COCO zip.
- `src/app/appfeatures.*` — feature table for the resolved brand profile (see `brand/AGENTS.md`).
- `src/platform/javanativeutils.h` + `android/src/org/klamsy/app/` — JNI (Android only).
- `brand/<name>/` — one folder per brand; see `brand/AGENTS.md`.

## Folder notes

Detail that only matters inside one folder lives next to it, in an `AGENTS.md` (with a
`CLAUDE.md` that includes it), so it loads only when you work there:

| Folder | Notes on |
|---|---|
| `src/packs/` | zip import limits, pack ids, the Edit page, which pack an annotation belongs to |
| `src/detection/` | detector rules, how each format preset was checked |
| `src/cloud/` | cloud packs, what is and is not tried against real servers |
| `src/upload/` | per-pack upload destinations, keys, consent |
| `brand/` | brand folder, profiles, one build directory per brand |
| `tests/visual/` | goldens: never regenerate without a human decision |

Reference pages for people: [docs/reference/](docs/reference/) (pack manifest, cloud packs,
export zip, brand).

## Rules

- **Version:** do not change `VERSION` in `CMakeLists.txt` in a pull request. A maintainer raises
  it before a release: [CONTRIBUTING.md](CONTRIBUTING.md#version).
- **No secrets or weights in a public clone.** Never add model weights under `brand/*/packs/`,
  `models/`, or a brand `cloud-config.json` / `config/cloud-config.json`. Keys and endpoints come
  from Settings or a local config (see `config/cloud-config.example.json`), never from committed
  source in a public tree. Do not commit private brand assets.
- **Naming:** no `k` constants, no `g_` / `s_` file-scope prefixes; only `m_` on class members.
  Constants are `lowerCamelCase`; shared file state lives on a named object (`queue.mutex`).
  No bare numbers — named constants, enums or pack settings.
- **Comments / tests:** English only. No history narrative in comments or test names (describe
  current behaviour, not “was X, now Y” or ticket stories). Small commits, one topic each.
- **Class ids are fixed** in the pack's `labels.json` (and the matching DB values) — never
  renumber or reuse.
- **JNI class paths** in `src/platform/javanativeutils.h` must match the Java packages (mismatch fails only
  at run time). Platform code outside `src/platform/javanativeutils.h` / `android/` stays behind
  `Q_OS_ANDROID` and must build for desktop.
- **Old product names** (`WhatsMine`, `Remine`, `whatsmine.db`, `mineeye.db`) appear only in the
  one-time migration in `src/data/settingsmanager.cpp` / `src/data/sqldatamanager.cpp` and in `.gitignore`.
