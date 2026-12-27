# Building Klamsy

One Qt 6 source tree, four apps: Android, Windows, macOS and Linux.

## Quick start

**Most people don't build at all.** Take the ready APK from
[Releases](../../releases) (check it is genuine: [SECURITY.md](SECURITY.md#check-that-your-copy-is-genuine)).
A Play Market listing is planned.

**Build it yourself: three lines** (macOS, Linux). This builds for the computer you are on:

```sh
git clone https://github.com/klamsy-app/klamsy.git && cd klamsy
scripts/setup-and-build.sh            # checks, asks before installing, builds
scripts/run.sh                        # starts the app
```

For an Android phone connected with USB debugging on:

```sh
git clone https://github.com/klamsy-app/klamsy.git && cd klamsy
scripts/setup-and-build.sh android
scripts/run.sh android                # installs the APK and opens it
```

Without a signing key at `~/keys/klamsy-release.jks` (`KLAMSY_KEYSTORE`) you get a debug APK.
With one you get a release APK, and the script asks for the password to sign it.
**Your APK does not install over the official one from Releases:** uninstall that one first,
which erases the app's data.

Windows has its own script, from a VS Developer PowerShell (sign an Android release by hand,
see [docs/android-release-apk.md](docs/android-release-apk.md)):

```powershell
git clone https://github.com/klamsy-app/klamsy.git; cd klamsy
.\scripts\setup-and-build.ps1 desktop
build-desktop\bin\klamsy.exe
```

(`--yes` skips the install prompt, meant for CI. Any JDK 17+ runs the signing tools; the
Android build itself wants JDK 21.)

The same steps one by one, and every detail below:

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
(Python 3.10 to 3.13, 3.12 recommended; about 350 MB to download). Without a pack the scripts and CMake warn, and the app
works except recognition until you [add one](#model-pack).

## Platforms

| Build for | Build on | Checked with | Go to |
|---|---|---|---|
| Android | macOS, Linux, Windows | Qt 6.12.1 in CI and on a phone (CI APK; the built-in COCO pack recognises offline) | [Android](#android) |
| Windows | Windows | MSVC 2022 x64, Qt 6.12.1 in CI | [Windows](#windows) |
| macOS | macOS | Apple silicon, Qt 6.12.1 in CI | [macOS](#macos) |
| Linux | Linux | Ubuntu 22.04, Qt 6.12.1 and 6.8.3 in CI; Debian 13, Qt 6.8.2 | [Linux](#linux) |
| iPhone, iPad | | not available yet | [iPhone and iPad](#iphone-and-ipad) |

Desktop builds need **Qt 6.8 or newer** (the previous LTS; any later Qt 6 works). Android and
release builds use exactly **Qt 6.12.1**, the current LTS. Every platform needs **CMake 3.18+**
(3.20 for the presets) and **Ninja**; a newer Qt
asks for a newer CMake (Qt 6.12 for 3.25, and Qt 6.11 does not configure with 3.23). Turn on
the secret check before your first commit (needs [gitleaks](https://github.com/gitleaks/gitleaks)):

```sh
git config core.hooksPath .githooks
```

---

## Android

**You need:** Qt 6.12.1 for Android and the desktop Qt of the same version, Android SDK (API 36)
and NDK r30 (30.0.16248370), JDK 21 (JDK 17+ is enough for the signing tools), and
[android_openssl](https://github.com/KDAB/android_openssl) cloned to
`~/android_openssl`. `scripts/bootstrap.sh --install` fetches what it can.

```sh
scripts/build.sh android            # debug APK; the path is printed at the end
scripts/build.sh android --release  # unsigned release APK
```

<details>
<summary>Versions and manual install</summary>

| Component | Required | Checked |
|---|---|---|
| Qt for Android | 6.12.1 (what the scripts and CI use) | 6.12.1 |
| Desktop Qt (`QT_HOST_PATH`) | same as above | 6.12.1 |
| CMake | 3.25+ (what Qt 6.12 asks for) | 4.4.2 |
| Android NDK | the one the Qt release names (Qt 6.12 → r30) | 30.0.16248370 |
| Android SDK | min API 28 (Android 9, the oldest Qt 6.12 runs on), target API 36 | build-tools 36.0.0 |
| JDK | 21 for the build (Qt 6.12); 17+ also runs apksigner | 21 |
| ONNX Runtime | in the repository | 1.16.3 (`android/libs/`) |

Qt modules: Quick, Xml, Multimedia, Sql, Core, Concurrent, Network, LinguistTools, Svg,
QuickShapesPrivate. Target API 36 is what
[Google Play requires](https://developer.android.com/google/play/requirements/target-sdk) from
2026-08-31.

```sh
# The aqtinstall 3.3.0 release cannot find Qt 6.11+ for Android or Windows; this main-branch commit can.
python3 -m pip install "git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4"
aqt install-qt mac desktop 6.12.1 clang_64 -O "$QT_ROOT" -m qtmultimedia
aqt install-qt all_os android 6.12.1 android_arm64_v8a -O "$QT_ROOT" -m qtmultimedia
sdkmanager "platform-tools" "platforms;android-36" "build-tools;36.0.0" "ndk;30.0.16248370"
git clone https://github.com/KDAB/android_openssl.git "$HOME/android_openssl"
```

On a Linux host the desktop Qt is `linux desktop 6.12.1 linux_gcc_64`; on Windows,
`windows desktop 6.12.1 win64_msvc2022_64`. On macOS, JDK 21 from Homebrew:

```sh
brew install openjdk@21
export JAVA_HOME="$(brew --prefix openjdk@21)/libexec/openjdk.jdk/Contents/Home"
export PATH="$JAVA_HOME/bin:$PATH"
```

</details>

<details>
<summary>Build by hand with CMake</summary>

```sh
QT_HOST_PATH=${QT_HOST_PATH:-$HOME/Qt/6.12.1/macos}          # gcc_64 on Linux, msvc2022_64 on Windows
QT_ANDROID_PATH=${QT_ANDROID_PATH:-$HOME/Qt/6.12.1/android_arm64_v8a}
SDK_PATH=${ANDROID_SDK_ROOT:-${ANDROID_HOME:?set ANDROID_SDK_ROOT}}
NDK_PATH=${ANDROID_NDK:-$SDK_PATH/ndk/30.0.16248370}
ANDROID_OPENSSL_DIR=${ANDROID_OPENSSL_DIR:-$HOME/android_openssl}

cmake -B build-android -S . \
    -DCMAKE_TOOLCHAIN_FILE=$NDK_PATH/build/cmake/android.toolchain.cmake \
    -DANDROID_PLATFORM=android-28 \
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

`scripts/setup-and-build.sh android` does the zipalign + sign step for you when
`KLAMSY_KEYSTORE` points at a keystore (default `~/keys/klamsy-release.jks`). With `--release`
and no keystore it leaves the unsigned APK and prints the manual commands. The CI-built unsigned
APK flow is in [docs/android-release-apk.md](docs/android-release-apk.md).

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
| `Unable to locate a Java Runtime` | Put JDK 21 on `PATH` and `JAVA_HOME` in this shell. |
| `ANDROID_OPENSSL_DIR is not set` | Pass `-DANDROID_OPENSSL_DIR=...` to cmake. |
| `Could not find a configuration file for package "Qt6"` | `CMAKE_PREFIX_PATH` must be the *Android* Qt, with `-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH`. |
| `Could not locate Android SDK build tools` | Pass `-DANDROID_SDK_ROOT=<Android SDK>` to cmake. |
| `INSTALL_FAILED_INSUFFICIENT_STORAGE` | The phone needs room for two copies of the APK (about 140 MB each). `adb uninstall org.klamsy.app` also works, but deletes the app's data. |
| `class ImageSaver is public, should be declared in a file named ImageSaver.java` | `git mv -f android/src/org/klamsy/app/Imagesaver.java android/src/org/klamsy/app/ImageSaver.java` |
| A change under `android/` is not in the APK | Build again; if still stale, delete `build-android/android-build/`. |
| No app log in `adb logcat` | Logging is off by default: set `loggingEnabled=true` under `[Klamsy]` in the app's `files/settings/config.ini`. The log goes to `files/log.txt`. |

</details>

---

## Windows

**You need:** Visual Studio 2022 Build Tools ("Desktop development with C++"), CMake, Ninja and
an MSVC x64 Qt 6.8 or newer (`msvc2022_64`; the scripts also look in `C:\Qt`). Use the
"x64 Native Tools Command Prompt for VS 2022", or in PowerShell
`Enter-VsDevShell -Arch amd64 -HostArch amd64`: a plain "Developer PowerShell" often puts the
32-bit compiler first, which the scripts reject. The model pack needs Python 3.12
(`winget install Python.Python.3.12`); PyTorch has no wheels for newer Python yet.

```powershell
.\scripts\build.ps1 desktop          # add -Release for a release build
build-desktop\bin\klamsy.exe
```

`onnxruntime.dll` is copied next to the app. Run the tests from Git Bash or WSL. The
"Windows zip" job in [build.yml](.github/workflows/build.yml) packs a zip; releases do not carry it
yet.

## macOS

**You need:** Xcode Command Line Tools, `brew install cmake ninja`, and Qt 6.8 or newer
(`clang_64` / `macos`).

```sh
scripts/build.sh desktop             # add --release for a release build
build-desktop/bin/klamsy
```

macOS asks for camera access only for an app bundle, so `build-desktop/bin/klamsy` started from
a terminal gets no camera ("Access to camera not granted"); everything else works. For the
camera, build with the model pack (`--with-pack`), then make the `.app` with
`scripts/package-macos.sh --build-dir build-desktop --keep-work` and open the `Klamsy.app` it
leaves, or open the `.dmg`.

<details>
<summary><code>'cstddef' file not found</code></summary>

The Command Line Tools SDK lacks the C++ headers. `scripts/build.sh` fixes this itself; by hand:

```sh
SDK=${CMAKE_OSX_SYSROOT:-/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk}
cmake -B build-desktop -S . \
    -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/macos \
    -DCMAKE_OSX_SYSROOT=$SDK \
    -DCMAKE_CXX_FLAGS="-nostdinc++ -isystem $SDK/usr/include/c++/v1"
```

</details>

`scripts/package-macos.sh` makes a `.dmg` (ad-hoc signed, not notarized).

## Linux

**You need:** a C++17 compiler, CMake, Ninja and Qt 6.8 or newer. The distribution's Qt works
when it is 6.8+ (Debian 13 has 6.8.2); where it is older, as on Ubuntu 24.04,
`scripts/bootstrap.sh --install` downloads Qt 6.12.1 instead.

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

The "Linux AppImage" job in [build.yml](.github/workflows/build.yml) packs an AppImage for pull
requests; releases do not carry it yet.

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

To ship without any built-in pack — smaller binary, the user installs a pack in the app —
configure with `-DKLAMSY_BUILTIN_PACK=OFF` (the brand's `packs/` is then ignored on every
platform: no `assets/pack` in the APK, no `pack/` next to the desktop executable).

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

Accounts and sync need a backend that is not in this repository; sending to Roboflow, Hugging Face
or your own server does not. Copy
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
