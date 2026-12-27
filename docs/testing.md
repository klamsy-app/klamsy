# Testing

How to run every check, what each one proves, and what only a real phone can show. The commands
are for macOS and Linux; on Windows run the scripts from Git Bash or WSL.

The tests write every SQLite change to the disk, so build and run them on an internal disk: on an
external hard disk one suite takes minutes instead of seconds.

On Windows an offscreen run finds no fonts by itself: set `QT_QPA_FONTDIR` to the system's font
folder (`C:\Windows\Fonts`), or texts are measured wrong.

## Commands

| When | Command | Takes |
|---|---|---|
| Every change | `scripts/test-all.sh` | a few minutes |
| After a change to QML or to `main.cpp` | `scripts/test-app-start.sh` (also part of `test-all.sh`) | a few minutes |
| After a change to how a screen looks | `scripts/visual-test.sh build-test-visual` and `scripts/visual-settings-test.sh` | long |
| Before a release | `scripts/run-slow.sh` | about a minute, plus the first build |
| Before a release | [the release checklist](RELEASE_CHECKLIST.md), on a phone and on each desktop | by hand |

The same build takes pictures of the app's screens at a phone's size, from the real `Main.qml` with
made-up photos: run it with `KLAMSY_APP_CHECK_PICTURES=<folder>`, `QT_QUICK_CONTROLS_STYLE=Material`,
`QT_QPA_PLATFORM=offscreen`, `QT_QUICK_BACKEND=software` and an empty `HOME`, from an empty folder.
An offscreen run prints `QPainter ... engine == 0` and `Painter not active` warnings while dialogs
open; they come from Qt's software renderer and are expected.

`test-all.sh` prints a table and exits with 0 only when every suite passes. The tests use no real
account or key and talk to no server but their own on `localhost`; a first build may still download
dependencies.

## The suites of `test-all.sh`

Before the suites it checks two things: no QML property is named like a signal handler
(`check-qml-names.sh`), and every `qsTr()` string has a translation, and every "(s)" an English plural (`check-translations.py`).

| Suite in `tests/` | What it proves |
|---|---|
| `project-store` | An older database is updated without losing or changing a box; projects, classes, copy and move |
| `project-switch` | Each project keeps its own boxes, classes and models; remove, undo and delete; which models recognise |
| `upload-destination` | What the Send screen counts is what is sent, against servers on `localhost`; refusals, lost network, keys |
| `annotation-export` | YOLO and COCO archives, and no location or camera data in exported photos |
| `pack-library`, `pack-manager` | Adding, replacing and deleting model packs; a bad archive is refused |
| `cloud-wizard`, `cloud-model` | The answers of the add-a-server steps and of the servers; where a photo may be sent |
| `detector-config` | Model manifests are read or refused; boxes of several models are merged |
| `ui-layout` | Screens lay out at several sizes and rotations; text has glyphs |
| `app-features` | What a brand may switch on or off; secrets are left out of what is synced |
| `camera-resolution` | The camera resolution chosen for each quality setting |
| `device-file-deleter` | A photo is reported deleted only when its file is gone |
| app start (`tests/app`) | The app starts in every language it has a translation file for, with its real `Main.qml`, and the main flows work in it |

The app start check is the only one that loads `Main.qml`. It also checks that Back closes every
sheet (`check-back-closes-sheets.py`). Without a model pack in the brand it uses a stand-in model,
so it recognises nothing.

The other suites replace recognition and some of the platform with stand-ins. A pass says that the
app's own logic holds, not that a model finds anything.

## Slow tests

`scripts/run-slow.sh` runs the tests that an ordinary run skips and prints how long each took:

- a project of 20 000 photos starts and copies a photo quickly;
- a strip of 1 000 photos is read from the database at once.

A slow test skips itself unless `KLAMSY_SLOW_TESTS=1`. To add one, make it skip that way and add it
to the list in the script. Set its time limit from a measured time, with room for a busy computer.

## Screenshots

The visual suites compare offscreen screenshots with the pictures in `tests/visual/golden/`, made
on macOS: `golden/offscreen/` with Qt 6.7.3 (`scripts/visual-test.sh`), and `golden/qt612/`, the
pages of Settings, with Qt 6.12 (`scripts/visual-settings-test.sh`). With a current Qt the older set
differs in many cases for that reason alone: to see what a change did, run the same Qt on the
previous release as well and compare the two. Do not update pictures to make a run pass: a changed
picture is a finding until a person has looked at it. See
[tests/visual/README.md](../tests/visual/README.md).

## Other checks

| Script | Run it after a change to |
|---|---|
| `scripts/test-brand-config.sh` | brands or their CMake code |
| `scripts/test-qml-types.sh <build-dir>` | QML types or singletons |
| `scripts/test-qml-no-hex.sh`, `scripts/check-theme.py` | colours and themes |
| `scripts/check-jni-classes-in-apk.sh <apk>` | JNI or Java code |
| `scripts/check-android-release-not-debuggable.sh <apk>` | how a release is packaged |

## What only a phone can show

No desktop check covers these, so try them on a device and say which one in the pull request:

- the camera: preview and saved photo upright from both cameras in every orientation, the flash;
- recognition with a real model: what it finds, how long it takes, how much memory it needs;
- touch: taps do not pass through a panel, boxes can be drawn and moved with a finger;
- the system Back gesture, the keyboard, and turning the phone with a panel open;
- system dialogs: permissions, deleting photos from the device, choosing files, sharing;
- installing over the previous release: photos, boxes and settings are still there;
- sending over a mobile network, and what happens when the app goes to the background.

Never uninstall the app or clear its data on a phone that holds real photos.
