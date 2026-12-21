# Release APK from CI (unsigned artifact → signed install)

The `build` workflow's `android-apk` job uploads an **unsigned** release APK on every run
(tag `v*`, pull request to `main`, or `workflow_dispatch`). CI has no signing key — signing
is a maintainer step on a local machine. This page covers that flow end to end.

The built-in pack: since the fix on `chore/qt-6.12` (PR #15), the job builds the COCO pack
(`packs/coco-demo/make_pack.py`) into `brand/klamsy/packs`, and CMake bundles it as
`assets/pack/` in the APK. APKs built before that have `libonnxruntime.so` but **no**
`assets/pack/` — recognition does not work offline in them. Check any APK with:

```sh
unzip -l klamsy-release-unsigned.apk | grep "assets/pack"
# expect: assets/pack/manifest.json, assets/pack/model.onnx, assets/pack/labels.json
```

## 1. Download the artifact

```sh
gh workflow run build --repo klamsy-app/klamsy --ref <branch>   # if no fresh run exists
# optional: build a smaller APK without the COCO pack (~45 MB instead of ~145 MB):
#   gh workflow run build --repo klamsy-app/klamsy --ref <branch> -f with_coco_pack=false
gh run list --repo klamsy-app/klamsy --branch <branch> -L 3

RUN=<run-id>
gh run download "$RUN" --repo klamsy-app/klamsy -n klamsy-android-apk-unsigned
# → klamsy-release-unsigned.apk
```

## 2. zipalign

`zipalign` ships in Android SDK `build-tools`. On macOS with Homebrew command-line tools it is
`/opt/homebrew/share/android-commandlinetools/build-tools/<ver>/zipalign` (there is no
`~/Library/Android/sdk`):

```sh
BT=/opt/homebrew/share/android-commandlinetools/build-tools/36.0.0
"$BT/zipalign" -p -f 4 klamsy-release-unsigned.apk klamsy-aligned.apk
```

## 3. Sign

`apksigner` is a shell script that needs a JDK on `PATH` (or `JAVA_HOME`). Homebrew's
`openjdk@17` is keg-only:

```sh
brew install openjdk@17
export PATH="/opt/homebrew/opt/openjdk@17/bin:$PATH"   # add to ~/.zshrc once

"$BT/apksigner" sign --ks <release.keystore> \
    --out klamsy-X.Y.apk klamsy-aligned.apk
"$BT/apksigner" verify --print-certs klamsy-X.Y.apk
```

The certificate SHA-256 digest must match the previous release — a different key cannot
update an installed app.

## 4. Check what key the phone has BEFORE installing

```sh
adb shell pm path org.klamsy.app
adb pull "$(adb shell pm path org.klamsy.app | sed 's/package://' | tr -d '\r')" /tmp/phone.apk
"$BT/apksigner" verify --print-certs /tmp/phone.apk
```

- Same digest → `adb install -r klamsy-X.Y.apk` (app data survives).
- Different digest → `adb install -r` fails with `INSTALL_FAILED_UPDATE_INCOMPATIBLE`;
  `adb uninstall org.klamsy.app` first — **this erases app data**.

`adb uninstall` can print `Failure [INSTALL_FAILED_INVALID_APK: Split not found]` when there
is nothing to remove — harmless; check `install`'s own result.

## 5. Install and verify

```sh
adb install -r klamsy-X.Y.apk
adb shell dumpsys package org.klamsy.app | grep -E "versionName|versionCode|lastUpdateTime"
```

In the app, the built-in pack ("Everyday objects (COCO)") should be present and active;
recognition on photos works offline.

## Shell pitfalls (zsh is the macOS default)

- `VAR=(cmd)` array assignment and `$(cmd)` differ from bash; use `VAR=$(cmd)`.
- `{VAR:-default}` without `$` is literal; a quoted `*` does not glob.
