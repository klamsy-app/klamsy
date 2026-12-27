# Brand reference

Everything a brand folder can hold and every `brand.cmake` variable. To make a brand step by
step, follow the lab in [Make your own app](../own-build.md).

## Brand directory (`-DBRAND_DIR`)

Point CMake at a brand folder:

```sh
cmake -B build -S . -DBRAND_DIR=/path/to/my-brand ...
```

`BRAND_DIR` is a `CACHE STRING`. A relative value is resolved against the source directory
(`CMAKE_SOURCE_DIR` / the app root), not the process working directory. The resolved absolute
path is stored in the build directory; configuring the same build dir with a different brand
stops with `FATAL_ERROR` — use a fresh build directory to switch brands.

The default brand is [brand/klamsy](../../brand/klamsy) (application id `org.klamsy.app`).
Pass `-DBRAND_DIR=brand/example-cats` for the sample brand. Loading and validation live in
[cmake/Brand.cmake](../../cmake/Brand.cmake).

| Path under `BRAND_DIR` | Role |
|---|---|
| `brand.cmake` | Required. Sets `BRAND_APP_NAME`, `BRAND_APPLICATION_ID`, gallery folder, database tag, settings group, CMake target name, translations basename, organization name, and `BRAND_DEFAULT_PROFILE` (`full` or `simple`). |
| `lupdate_marker.cpp` | Required. Tracked `QT_TRANSLATE_NOOP("Brand", "<app name>")` so lupdate keeps the Brand entry without recording build-tree paths. |
| `res/mipmap-*/ic_launcher.png` | Required for Android. Launcher icons (mdpi…xxxhdpi); missing icons fail configure. |
| `packs/` | Optional. Built-in model pack (`manifest.json` + ONNX + labels). Copied to `assets/pack/` in the Android package and next to the desktop binary. A brand without `packs/manifest.json` ships no pack. |
| `cloud-config.json` | Optional. Bundled as `:/config/cloud-config.json`. Without it the app builds offline (no cloud endpoints); uploads to the person's own server, Roboflow and Hugging Face still work. Settings → Diagnostics lists only the sync actions that have an address: `database` (Send backup), `objectsList` (Sync Data), `userSettings` (Sync Settings), `uploadLog` (Send Log). |
| `translations/*.ts` | Optional. Every `.ts` under this folder is picked up at configure. A `_en` file only holds the plural forms of the English source text. |
| `qml/*.qml` | Optional. Extra QML files merged into the app module (e.g. `ResultsPanel.qml` for a brand results panel). |

Shared templates stay in [brand/](../../brand/): `brand.h.in` and `AndroidManifest.xml.in`. The
generated `AndroidManifest.xml` and the assembled package dir (`android-package/` in the build
tree) are generated — edits there are overwritten on the next assemble. The Java package
(`org.klamsy.app`) is set in shared CMake, not in `brand.cmake`; `src/platform/javanativeutils.h` builds
JNI paths from `BRAND_JAVA_PACKAGE_PATH` in generated `brand.h`.

### Default (Klamsy)

```sh
cmake -B build-klamsy -S . \
    -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/macos
cmake --build build-klamsy --parallel
# Desktop binary: build-klamsy/bin/klamsy
```

### Example (cats)

```sh
cmake -B build-cats -S . \
    -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/macos \
    -DBRAND_DIR=brand/example-cats
cmake --build build-cats --parallel
# Desktop binary: build-cats/bin/examplecats
```

`brand/klamsy` and `brand/example-cats` ship launcher icons under `res/mipmap-*/`.


## brand.cmake

Edit `brand.cmake` in your brand dir (or start from `brand/example-cats/brand.cmake`):

| Variable | Meaning |
|---|---|
| `BRAND_APPLICATION_ID` | Install / store id (`package=` in the manifest). Default brand: `org.klamsy.app`. |
| `BRAND_APP_NAME` | `QCoreApplication` name; settings and app-data paths depend on it, so keep it stable once released. |
| `BRAND_DISPLAY_NAME` | Optional. Label under the icon, window title, product name in texts. Defaults to `BRAND_APP_NAME`. Keep `lupdate_marker.cpp` in sync. |
| `BRAND_GALLERY_FOLDER` | Subfolder under `Pictures/` (default brand: `Klamsy`). |
| `BRAND_DATABASE_TAG` | `<database>` text in the annotation XML. |
| `BRAND_SETTINGS_GROUP` | `config.ini` group (keep a stable value for upgrades of an existing install). |
| `BRAND_DATABASE_FILE` | Optional SQLite file name (default `<settings-group-lower>.db`). |
| `BRAND_TARGET_NAME` | CMake/`project()` name and desktop executable name; must match `android.app.lib_name`. |
| `BRAND_TRANSLATIONS_BASENAME` | `.ts` / `.qm` basename of the Ukrainian file, such as `name_translation_ua`. The Polish and English files are `name_translation_pl` and `name_translation_en`. |
| `BRAND_TRANSLATIONS_TS` | Optional path to a `.ts` file relative to the source tree (in addition to `translations/*.ts` under the brand). If set, the file must exist or configure fails. |
| `BRAND_UPLOAD_TARGETS` | Optional list of the places annotated photos may be sent to: `gcp` (the brand's own cloud from `cloud-config.json`), `http` (the user's server), `roboflow-dataset`, `huggingface-dataset`. Not set: all of them. A target left out is not shown, and the app refuses to send to it even when an earlier version saved it. Recognition on a cloud pack (`BRAND_CLOUD_PACKS`) and the database backup to the brand's cloud (its address in `cloud-config.json`) are separate and not limited by this. |
| `BRAND_CLOUD_PACKS` | Optional, `ON` (default) or `OFF`. `OFF`: the app recognises only on the device. "Add a cloud model" is not shown, a pack that needs a server is refused, and one installed earlier is not listed. |
| `BRAND_VERSION` | Optional. The version of your app, `major.minor.patch` (minor and patch below 100). Not set: the version of Klamsy. Android installs an update only when its build number, `major * 10000 + minor * 100 + patch`, is not lower than the installed one, so never lower it. |
| `BRAND_DEFAULT_PROFILE` | Required in `brand.cmake`: `full` or `simple`. `full` shows every menu; `simple` keeps camera + result + send (pack editing for user-installed packs, local YOLO+COCO export) and turns off pack adding, the service actions (clear cache, internet check, backup), and logging. Override at configure with `-DBRAND_PROFILE_OVERRIDE=simple` (or `full`). The cache variable `BRAND_PROFILE_OVERRIDE` defaults to empty (= brand default); pass `-DBRAND_PROFILE_OVERRIDE=` to reset after an override. A legacy `BRAND_PROFILE` cache entry or `-DBRAND_PROFILE=` is migrated into `BRAND_PROFILE_OVERRIDE` (with a WARNING) when the override is empty, then removed. |

Re-run cmake after changing these: it regenerates `brand.h` and
`android-package/AndroidManifest.xml` in the build tree.

The Java sources live under `android/src/org/klamsy/app/`. That package is neutral and is **not**
the application id; C++ JNI paths come from `BRAND_JAVA_PACKAGE_PATH` in generated `brand.h`.

Edits under `android/` or the brand dir are picked up when the stamped `assemble_android_package`
command runs (Ninja rebuilds it when inputs change). After changing brand.cmake values, re-run
cmake so `brand.h` and the manifest regenerate. If an APK still looks stale, delete
`build-android/android-build/` and build again (see Troubleshooting in
[BUILDING.md](../../BUILDING.md#android-problems)).


## Icons

Put `ic_launcher.png` in each `res/mipmap-*/` folder of your brand dir (48, 72, 96, 144 and 192 px
square for mdpi to xxxhdpi). [brand/example-cats/res/](../../brand/example-cats/res/) has neutral
placeholders you can copy. Android configures fail if any density is missing.


## Cloud backend

Without a `cloud-config.json` in the brand dir, the app runs fully offline, which is the simplest
start. To use your own backend, see [BUILDING.md](../../BUILDING.md#cloud-backend-optional), or place
`cloud-config.json` in the brand dir (there is no fallback to `config/cloud-config.json`).
