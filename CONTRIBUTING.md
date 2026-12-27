# Contributing

Thank you for helping. Small, focused pull requests are the easiest to review. You do not need
to sign a separate contributor agreement: contributions are under this project's Apache License
2.0, and a short Developer Certificate of Origin sign-off on each commit is enough (see
[Licence](#licence) below).

## Getting started

1. Build and run the app as described in [BUILDING.md](BUILDING.md) (one command:
   `scripts/setup-and-build.sh desktop`, or `.\scripts\setup-and-build.ps1 desktop` on Windows).
2. Pick an item from [docs/good-first-issues.md](docs/good-first-issues.md), or open an issue
   describing what you want to change before starting on something large.
3. Coding agents: follow [AGENTS.md](AGENTS.md) for the same build, test and install steps.

## Pull requests

Anyone can contribute. You do not need to be added to this repository:

1. [Fork it](https://github.com/klamsy-app/klamsy/fork) on GitHub and clone your fork.
2. Make a branch and commit your change with a sign-off: `git commit -s` (see
   [Licence](#licence)).
3. Push the branch to your fork and open a pull request to `main` of this repository.

A maintainer reviews the pull request and decides on the merge.

- One topic per pull request, on its own branch.
- Describe what changed and how you checked it: which build you ran, on which device, which
  photos.
- Match the style of the code around your change. Comments, docs and commit messages are in
  English.
- Names carry no prefix, except `m_` on class members. Constants are `lowerCamelCase`
  (`maxSentSide`), not `kMaxSentSide`; a group of indices or ids is a namespace of an enum
  (`outputAxis::rows`). A variable shared by the whole file is a member of a named object, so its use
  shows it is shared (`queue.mutex`, not `g_requestMutex`).
- No bare numbers in code: a size, a threshold, a count or a layout is a named constant, an enum or a
  setting of the model pack.
- Do not commit secrets, API keys, personal data, model weights or photos you do not have the
  right to share. Run `gitleaks dir .` (https://github.com/gitleaks/gitleaks) before you push.

## Checking your change

Klamsy targets macOS, Linux, Windows and Android; iOS is planned. A pull request to `main` is built by CI
(`.github/workflows/build.yml`: Linux AppImage, Windows zip, macOS dmg, unsigned Android APK) and
`scripts/test-all.sh` runs on Linux. CI runs no device, no screenshots and no tests on the other
systems, so check on your own machine, and say in the pull request which platforms you built and
ran.

| Platform | Build | Tests | Not automated yet |
|---|---|---|---|
| macOS | `scripts/build.sh desktop` | `scripts/test-all.sh`, `scripts/visual-test.sh build-test-visual` | Tests in CI |
| Linux | `scripts/build.sh desktop` | `scripts/test-all.sh` | Visual goldens are made on macOS, so Linux renders can differ |
| Windows | `.\scripts\build.ps1 desktop` (VS Developer shell) | `scripts/test-all.sh` from Git Bash or WSL | Tests in CI; no `test-all.ps1` |
| Android | `scripts/build.sh android` (or `.\scripts\build.ps1 android`) | `scripts/check-jni-classes-in-apk.sh <apk>` after JNI or Java changes; then try it on a phone | Device runs are manual |
| iOS | Not supported yet | — | No iOS build exists |

- **What each check proves**, and what only a phone can show: [docs/testing.md](docs/testing.md).
- **Every change:** build for desktop and run `scripts/test-all.sh`. Also build for Android when
  the change touches Android packaging, JNI, camera, permissions or anything under `android/`.
- **Brand or CMake brand changes:** `scripts/test-brand-config.sh`.
- **Detector changes** (`src/detection/onnxdetector.cpp`, `src/detection/modelpack.cpp`,
  `src/detection/detectorconfig.*`): build [tools/detector-cli](tools/detector-cli/README.md) from
  the base branch and from yours, run both on the same photos and model pack, and compare the
  JSON outputs. A refactoring should give byte-identical output; say in the pull request what
  changed if it does not.
- **Annotation export** (`src/data/annotationexport.cpp`): covered by `scripts/test-all.sh`
  (suite `tests/annotation-export` → `tst_annotationexport`).
- **UI changes:** say on which device and Android version you tried them. Also run the desktop
  golden-screenshot suite and update only the goldens you intentionally changed:
  ```sh
  scripts/visual-test.sh build-test-visual
  # After a deliberate look at a failure triptych:
  scripts/visual-test.sh build-test-visual --update <case-id>
  ```
  Details: [tests/visual/README.md](tests/visual/README.md).

## Version

Pull requests leave the version alone. A maintainer raises `VERSION` in the `project()` line of
[CMakeLists.txt](CMakeLists.txt) once, before a release, by the largest change since the last one.
Android and macOS build numbers follow from it: major × 10000 + minor × 100 + patch.

| Largest change since the last release | Raise | Example |
|---|---|---|
| Fix | patch | 0.1.1 → 0.1.2 |
| New feature | minor | 0.1.2 → 0.2.0 |
| Breaks data, settings or pack compatibility | major | 0.2.0 → 1.0.0 |

## Licence

This project is Apache License 2.0 ([LICENSE](LICENSE), [NOTICE](NOTICE); copyright CollectiveSight
inc.). By contributing, you agree that your contribution is submitted under that licence, as
section 5 of Apache-2.0 describes — the same terms that already cover the code you are changing.
There is no separate CLA to sign.

Sign off every commit (`git commit -s`) to certify the
[Developer Certificate of Origin](https://developercertificate.org/): you wrote the change, or
you have the right to submit it under this licence. That is the whole contributor process.
