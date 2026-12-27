# Release Checklist

Use this checklist before publishing a new release (tag, APK, or any package).

## Pre-release

- [ ] `VERSION` in `CMakeLists.txt` is higher than the last release tag
      (`git describe --tags --abbrev=0`): [which part to raise](../CONTRIBUTING.md#version)
- [ ] All unit tests pass: `scripts/test-all.sh`
- [ ] Before a build is given to a person, the app check passes in both styles:
      `scripts/test-app-start.sh` and `QT_QUICK_CONTROLS_STYLE=Material scripts/test-app-start.sh`
- [ ] Slow tests pass: `scripts/run-slow.sh` ([what they check](testing.md#slow-tests))
- [ ] UI layout tests pass (excluding goldens that don't match on the test machine)
- [ ] Visual suite: goldens match expected output (if changed, user decision required)
- [ ] Desktop builds on macOS, Linux, Windows
- [ ] Android APK builds successfully
- [ ] Android APK includes COCO pack (if this is a COCO release)
- [ ] No secrets or keys in the repository
- [ ] Git status clean (no uncommitted changes)

## Android Device Testing

Use a real phone for these checks (emulator is not sufficient).

### Camera

- [ ] Front camera: portrait orientation correct (not upside down)
- [ ] Front camera: landscape orientation correct
- [ ] Back camera: portrait orientation correct
- [ ] Back camera: landscape orientation correct
- [ ] Photo capture works from both cameras
- [ ] Saved photo orientation matches preview
- [ ] Flash button works (on supported devices)

### Settings

- [ ] ⋮ opens Settings, from the photo and from the camera, upright and turned
- [ ] Turned, the first row of Settings names the project and model and opens their panel
- [ ] Send images, Export, Projects and About (the last row and the i) open over Settings; Back returns there
- [ ] Classes open from the page of a project; Back returns to that page
- [ ] With the keyboard open, the field with the cursor stands above it, upright and turned, and the
  page scrolls to its last row
- [ ] On a real phone, a copied key goes into each key field with its **Paste** button, and the
  send that follows succeeds
- [ ] Export saves a zip
- [ ] Settings → Diagnostics: clear cache, check internet and backup close Settings and run
- [ ] Settings → Diagnostics lists the sync actions (brands with a cloud)
- [ ] Android Back in a page of Settings returns to its rows, then to the photo

### Tap-through

- [ ] Tapping empty camera chrome does NOT open file picker
- [ ] Tapping near flash button does NOT open file picker
- [ ] Tapping top camera buttons (shutter, switch) still works
- [ ] Tapping bottom chrome buttons still works
- [ ] Photo screen buttons still work when not in camera mode

### General

- [ ] App launches without crash
- [ ] App starts in camera mode
- [ ] Switching between cameras works
- [ ] Taking a photo works
- [ ] Photo annotation screen loads
- [ ] Drawing boxes works
- [ ] Recognition works (if pack is installed)
- [ ] Clearing cache works (Settings → Diagnostics)
- [ ] Settings open
- [ ] About screen opens (Settings → About)

## Desktop Testing

- [ ] App launches on macOS
- [ ] App launches on Linux
- [ ] App launches on Windows
- [ ] Photo opens from gallery
- [ ] Recognition works
- [ ] Export to YOLO works
- [ ] Export to COCO works

## Documentation

- [ ] BUILDING.md reflects current Qt version
- [ ] AGENTS.md reflects any new patterns
- [ ] Release notes prepared (for GitHub Releases / CHANGELOG.md)

## Signing and Packaging

- [ ] Release APK signed with correct keystore
- [ ] Signed APK installs over previous release without uninstall
- [ ] Debug APK signed with debug key (for testing)
- [ ] Desktop packages signed (macOS dmg, Windows exe)
- [ ] Package names include version number

## Final Verification

- [ ] Install fresh APK on clean device (or uninstall first)
- [ ] Run through full user flow: camera → photo → annotation → export
- [ ] No crashes or critical bugs found
- [ ] All checklist items complete

## Post-release

- [ ] Tag pushed to repository, and it matches `VERSION` (0.2.0 → `v0.2.0`)
- [ ] GitHub Release created with notes
- [ ] APK uploaded to distribution channel
