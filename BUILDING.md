# Building Klamsy

One Qt 6 source tree, four apps: Android, Windows, macOS and Linux.

## Quick start

One command checks the toolchain, shows what is missing and where it would go, installs it after
you confirm, builds the model pack and then the app:

```sh
scripts/setup-and-build.sh desktop        # or: android (macOS, Linux)
```

```powershell
.\scripts\setup-and-build.ps1 desktop     # or: android (Windows, VS Developer PowerShell)
```

The same steps one by one:

```sh
scripts/bootstrap.sh --install    # macOS, Linux: check and fetch what is missing, model pack too
scripts/build.sh desktop          # or: scripts/build.sh android
```

```powershell
.\scripts\bootstrap.ps1 -Install  # Windows, from a VS Developer PowerShell
.\scripts\build.ps1 desktop       # or: .\scripts\build.ps1 android
```

The desktop app is `build-desktop/bin/klamsy`. The repository has no model weights. On macOS
and Linux, `bootstrap.sh --install` or `build.sh … --with-pack` builds the COCO demo pack
(Python 3.10+, about 350 MB to download). Without a pack the scripts and CMake warn, and the app
works except recognition until you [add one](#model-pack).

## Platforms

| Build for | Build on | Checked with | Go to |
|---|---|---|---|
| Android | macOS, Linux, Windows | Qt 6.7.3, Galaxy A53 (Android 16) | [Android](#android) |
| Windows | Windows | MSVC, Qt 6.7.3 | [Windows](#windows) |
| macOS | macOS | Apple silicon, Qt 6.7.3 | [macOS](#macos) |
| Linux | Linux | Debian 13, Qt 6.8.2 | [Linux](#linux) |
| iPhone, iPad | | not available yet | [iPhone and iPad](#iphone-and-ipad) |

Every platform needs **Qt 6.5+**, **CMake 3.18+** (3.20 for the presets) and **Ninja**. Turn on
the secret check before your first commit (needs [gitleaks](https://github.com/gitleaks/gitleaks)):

```sh
git config core.hooksPath .githooks
```

---

## Android

**You need:** Qt 6.7.3 for Android and the desktop Qt of the same version, Android SDK (API 36)
and NDK r26, JDK 17, and [android_openssl](https://github.com/KDAB/android_openssl) cloned to
`~/android_openssl`. `scripts/bootstrap.sh --install` fetches what it can.

```sh
scripts/build.sh android            # debug APK; the path is printed at the end
scripts/build.sh android --release  # unsigned release APK
```

<details>
<summary>Versions and manual install</summary>

| Component | Required | Checked |
|---|---|---|
| Qt for Android | 6.5+ | 6.7.3 |
| Desktop Qt (`QT_HOST_PATH`) | same as above | 6.7.3 |
| CMake | 3.18+ (3.20 for presets) | 4.4.2 |
| Android NDK | Qt 6.5 → r25b, Qt 6.6+ → r26 | 26.1.10909125 |
| Android SDK | min API 24, target API 36 | build-tools 36.0.0 |
| JDK | 11+ | 17 |
| ONNX Runtime | in the repository | 1.16.3 (`android/libs/`) |

Qt modules: Quick, Xml, Multimedia, Sql, Core, Concurrent, Network, LinguistTools, Svg,
QuickShapesPrivate. Target API 36 is what
[Google Play requires](https://developer.android.com/google/play/requirements/target-sdk) from
2026-08-31.

```sh
python3 -m pip install aqtinstall
aqt install-qt mac desktop 6.7.3 clang_64 -O "$QT_ROOT" -m qtmultimedia qtsvg
aqt install-qt mac android 6.7.3 android_arm64_v8a -O "$QT_ROOT" -m qtmultimedia qtsvg
sdkmanager "platform-tools" "platforms;android-36" "build-tools;36.0.0" "ndk;26.1.10909125"
git clone https://github.com/KDAB/android_openssl.git "$HOME/android_openssl"
```

On a Linux host the desktop Qt is `linux desktop 6.7.3 linux_gcc_64`; on Windows,
`windows desktop 6.7.3 win64_msvc2019_64`. On macOS, JDK 17 from Homebrew:

```sh
brew install openjdk@17
export JAVA_HOME="$(brew --prefix openjdk@17)/libexec/openjdk.jdk/Contents/Home"
export PATH="$JAVA_HOME/bin:$PATH"
```

</details>

<details>
<summary>Build by hand with CMake</summary>

```sh
QT_HOST_PATH=${QT_HOST_PATH:-$HOME/Qt/6.7.3/macos}          # gcc_64 on Linux, msvc2019_64 on Windows
QT_ANDROID_PATH=${QT_ANDROID_PATH:-$HOME/Qt/6.7.3/android_arm64_v8a}
SDK_PATH=${ANDROID_SDK_ROOT:-${ANDROID_HOME:?set ANDROID_SDK_ROOT}}
NDK_PATH=${ANDROID_NDK:-$SDK_PATH/ndk/26.1.10909125}
ANDROID_OPENSSL_DIR=${ANDROID_OPENSSL_DIR:-$HOME/android_openssl}

cmake -B build-android -S . \
    -DCMAKE_TOOLCHAIN_FILE=$NDK_PATH/build/cmake/android.toolchain.cmake \
    -DANDROID_PLATFORM=android-24 \
    -DANDROID_ABI=arm64-v8a \
    -DANDROID_SDK_ROOT=$SDK_PATH \
    -DCMAKE_PREFIX_PATH=$QT_ANDROID_PATH \
    -DQT_HOST_PATH=$QT_HOST_PATH \
    -DANDROID_OPENSSL_DIR=$ANDROID_OPENSSL_DIR \
    -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH \
    -DCMAKE_BUILD_TYPE=Debug              # Release for an APK to share

cmake --build build-android --parallel
cmake --build build-android --target apk
```

The debug APK is `build-android/android-build/build/outputs/apk/debug/android-build-debug.apk`.

</details>

### Release APK

Share a release APK, never a debug one. Check it, then sign it with your own key:

```sh
scripts/check-android-release-not-debuggable.sh \
    build-android/android-build/build/outputs/apk/release/android-build-release-unsigned.apk
apksigner sign --ks <your.keystore> <apk>
```

### Install on a phone

Turn on USB debugging, connect the phone, then:

```sh
adb install -r build-android/android-build/build/outputs/apk/debug/android-build-debug.apk
```

<details>
<summary>Five things to check on the phone</summary>

1. The camera preview starts, and the buttons stay clear of the system bars, upright and sideways.
2. Deny the camera: the app explains and can open settings. Allow it: the preview works.
3. Open photos from the gallery, with all photos and with "Selected photos" only (Android 14+).
4. Back from Settings, the Send sheet or the editor returns to the previous screen.
5. Take a photo, draw a box, export it.

</details>

### Android problems

<details>
<summary>Error messages and what they mean</summary>

| Symptom | Fix |
|---|---|
| `Unable to locate a Java Runtime` | Put JDK 17 on `PATH` and `JAVA_HOME` in this shell. |
| `ANDROID_OPENSSL_DIR is not set` | Pass `-DANDROID_OPENSSL_DIR=...` to cmake. |
| `Could not find a configuration file for package "Qt6"` | `CMAKE_PREFIX_PATH` must be the *Android* Qt, with `-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH`. |
| `Could not locate Android SDK build tools` | Pass `-DANDROID_SDK_ROOT=<Android SDK>` to cmake. |
| `INSTALL_FAILED_INSUFFICIENT_STORAGE` | The phone needs room for two copies of the APK (about 83 MB). `adb uninstall org.klamsy.app` also works, but deletes the app's data. |
| `class ImageSaver is public, should be declared in a file named ImageSaver.java` | `git mv -f android/src/org/klamsy/app/Imagesaver.java android/src/org/klamsy/app/ImageSaver.java` |
| A change under `android/` is not in the APK | Build again; if still stale, delete `build-android/android-build/`. |
| No app log in `adb logcat` | Logging is off by default: set `loggingEnabled=true` under `[Klamsy]` in the app's `files/settings/config.ini`. The log goes to `files/log.txt`. |

</details>

---

## Windows

**You need:** Visual Studio 2022 Build Tools ("Desktop development with C++"), CMake, Ninja and
Qt 6.7.3 `msvc2019_64`. Use an "x64 Native Tools" or VS Developer PowerShell.

```powershell
.\scripts\build.ps1 desktop          # add -Release for a release build
build-desktop\bin\klamsy.exe
```

`onnxruntime.dll` is copied next to the app. Run the tests from Git Bash or WSL. Releases get
their zip from the "Windows zip" job in [build.yml](.github/workflows/build.yml).

## macOS

**You need:** Xcode Command Line Tools, `brew install cmake ninja`, and Qt 6.7.3 `clang_64`.

```sh
scripts/build.sh desktop             # add --release for a release build
build-desktop/bin/klamsy
```

<details>
<summary><code>'cstddef' file not found</code></summary>

The Command Line Tools SDK lacks the C++ headers. `scripts/build.sh` fixes this itself; by hand:

```sh
SDK=${CMAKE_OSX_SYSROOT:-/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk}
cmake -B build-desktop -S . \
    -DCMAKE_PREFIX_PATH=$HOME/Qt/6.7.3/macos \
    -DCMAKE_OSX_SYSROOT=$SDK \
    -DCMAKE_CXX_FLAGS="-nostdinc++ -isystem $SDK/usr/include/c++/v1"
```

</details>

`scripts/package-macos.sh` makes a `.dmg` (ad-hoc signed, not notarized).

## Linux

**You need:** a C++17 compiler, CMake, Ninja and Qt 6.5+. The distribution's Qt works.

<details>
<summary>Packages for Debian 13</summary>

```sh
sudo apt install build-essential cmake ninja-build \
    qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-declarative-private-dev \
    qt6-multimedia-dev qt6-svg-dev qt6-svg-plugins qt6-tools-dev qt6-tools-dev-tools \
    qt6-l10n-tools libgl-dev \
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
    qml6-module-qtquick-window qml6-module-qtquick-dialogs qml6-module-qtmultimedia \
    qml6-module-qtqml-workerscript qml6-module-qtquick-templates \
    qml6-module-qt-labs-folderlistmodel qml6-module-qtcore libqt6sql6-sqlite qt6-qpa-plugins
```

Without `qt6-svg-plugins` the app builds but its icons are blank.

</details>

```sh
scripts/build.sh desktop
build-desktop/bin/klamsy
```

Releases get their AppImage from the "Linux AppImage" job in
[build.yml](.github/workflows/build.yml).

## iPhone and iPad

Not available yet: CMake, the scripts and CI build Android and desktop only. Qt supports iOS, but
nobody has tried this app there. Open an issue if you want to.

---

## Model pack

The app loads its pack from the brand's `packs/` folder (`manifest.json`, the ONNX model,
`labels.json`). The repository has no weights; to get the [COCO demo](packs/coco-demo/README.md)
pack, which knows 80 everyday objects:

```sh
python3 -m venv .venv-coco && source .venv-coco/bin/activate
pip install -r packs/coco-demo/requirements.txt
python packs/coco-demo/make_pack.py brand/<name>/packs --force
```

Or let the build do it: `scripts/build.sh desktop --with-pack` (also `android`).

Your own model: [Model packs](docs/model-packs.md). The format:
[pack-manifest.md](docs/reference/pack-manifest.md). Build again after changing a pack.

## Other brands

Your own name, icon and model: `BRAND_DIR=brand/<name> scripts/build.sh desktop` builds into
`build-<name>-desktop/`. Walk-through: [the lab](docs/own-build.md). Details:
[brand reference](docs/reference/brand.md).

<details>
<summary>Environment variables the scripts read</summary>

| Variable | Default |
|---|---|
| `QT_ROOT` | `$HOME/Qt` |
| `ANDROID_SDK_ROOT` | |
| `ANDROID_OPENSSL_DIR` | `$HOME/android_openssl` |
| `JAVA_HOME` | |
| `BRAND_DIR` | `brand/klamsy` |

CMake presets: `desktop`, `desktop-release`, `android`, `android-release` in
[CMakePresets.json](CMakePresets.json).

</details>

## Cloud backend (optional)

Accounts, sync and uploads need a backend that is not in this repository. Copy
`config/cloud-config.example.json` to `cloud-config.json` in the brand folder, fill in the URLs and
run CMake configure again. Without it the app works offline; recognition is not affected.

## ONNX Runtime on the desktop

CMake downloads ONNX Runtime 1.16.3 from Microsoft's NuGet package `Microsoft.ML.OnnxRuntime`,
checks its SHA-256 and unpacks it into `build-desktop/_deps/`. To build offline, pass
`-DONNXRUNTIME_ROOT=<folder with include/ and lib/>`.

## Tests and tools

| Command | What it does |
|---|---|
| `scripts/test-all.sh` | Builds and runs every unit test suite except the visual one. |
| `scripts/visual-test.sh build-test-visual` | Compares screenshots with the stored ones ([how](tests/visual/README.md)). Never update them without a human decision. |
| [tools/detector-cli](tools/detector-cli/README.md) | Runs the detector on photos and prints the boxes as JSON. |

## Troubleshooting

| Symptom | Fix |
|---|---|
| `Parse error` in `.qt/qml_imports/<brand>_conf.cmake` | Keep other Qt checkouts and test `.qml` folders outside this repository. |
| `Recognition is off: no model pack installed` | Add a [model pack](#model-pack). |
| The build refuses to switch brand | Use a new build directory for each brand. |
| A Java file fails on Linux but not on macOS | Name every Java file exactly after its public class: Linux file names are case-sensitive. |

Android errors: [Android problems](#android-problems).
