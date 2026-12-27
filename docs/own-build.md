# Make your own app (lab)

In about an hour you will have your own app, with its own name, icon, colours and model, built
from this code. The code is under the Apache License 2.0; the name **Klamsy** is not, so an app
you publish needs its own name, icon and application id.

You need a Mac, Windows or Linux computer. Steps 1 to 4 build a desktop app on any of them.
Step 5 makes the Android app and needs an Android phone with USB debugging; skip it if you only
want the desktop app. There is no iPhone build yet. The example makes **Bird Spot**; use your own
name.

## Step 1. Build Klamsy as it is

```sh
scripts/bootstrap.sh --install
scripts/build.sh desktop
build-desktop/bin/klamsy
```

On Windows: `.\scripts\bootstrap.ps1 -Install` and `.\scripts\build.ps1 desktop`. If this step
fails, see [BUILDING.md](../BUILDING.md#troubleshooting) before going on.

## Step 2. Make your brand

```sh
scripts/new-brand.sh birdspot "Bird Spot" org.example.birdspot
BRAND_DIR=brand/birdspot scripts/build.sh desktop
build-birdspot-desktop/bin/birdspot
```

The first command copies the sample brand to `brand/birdspot/` and fills in the name and the
application id. The app now opens as Bird Spot.

On Windows run the first command in Git Bash. Wherever this page has `BRAND_DIR=… scripts/build.sh`,
use PowerShell instead: `$env:BRAND_DIR = "brand/birdspot"`, then `.\scripts\build.ps1 desktop` (or
`android`).

## Step 3. Your colours

Open `brand/birdspot/theme.json` and change the colours, then build again (the last two commands
of step 2). Want a whole new look, a mascot or your own tour? [Design your brand](design-your-brand.md)
does it with Claude.

## Step 4. Your model

Make a pack from your model (see [Model packs](model-packs.md)) and put its files in the brand:

```sh
python tools/pack/make_pack.py best.onnx --format yolo11 --name "Garden birds" --out /tmp
mkdir -p brand/birdspot/packs && cp /tmp/garden-birds/* brand/birdspot/packs/
BRAND_DIR=brand/birdspot scripts/build.sh desktop
```

No model yet? On macOS and Linux add `--with-pack` to the last command to use the
[COCO demo pack](../packs/coco-demo/README.md): it needs Python 3.10 to 3.13 and downloads about
350 MB.

## Step 5. Your icon and the phone (Android)

Replace `ic_launcher.png` in each `brand/birdspot/res/mipmap-*/` folder (48, 72, 96, 144 and
192 px squares), then:

```sh
BRAND_DIR=brand/birdspot scripts/build.sh android
adb install -r <the APK path the build prints>
```

Desktop only: your app is `build-birdspot-desktop/bin/birdspot` (`.exe` on Windows). The
packaging for a desktop download ([scripts/package-macos.sh](../scripts/package-macos.sh) and the
Windows and Linux jobs in [.github/workflows/build.yml](../.github/workflows/build.yml)) is written
for Klamsy; copy it and change the names for your brand.

## Step 6. Publish

Sign the release with your own key: [release APKs](../BUILDING.md#release-apk). Before you publish,
check the licence of your model and of the data it was trained on, and that
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) still covers what you ship.

## Going further

Every brand setting (profiles `full` and `simple`, translations, extra QML, a cloud backend) is
in the [brand reference](reference/brand.md).
