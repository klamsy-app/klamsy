# Agent notes: brand/

One folder per brand, chosen with `-DBRAND_DIR=brand/<name>` (default `brand/klamsy`). The
layout and every `brand.cmake` variable are in
[docs/reference/brand.md](../docs/reference/brand.md); the lab for people is
[docs/own-build.md](../docs/own-build.md). `scripts/new-brand.sh` makes a new folder from
`example-cats`. After a brand or CMake brand change run `scripts/test-brand-config.sh`.

- Templates here (`brand.h.in`, `AndroidManifest.xml.in`) generate into the build tree.
  Android `android-package/` is assembled from `android/` plus brand overlays; brand `packs/`
  becomes `assets/pack` when `packs/manifest.json` exists. The Java package is neutral
  (`org.klamsy.app`, set in shared CMake); the install id is separate.
- One build directory per brand: `build-desktop` / `build-android` for Klamsy,
  `build-<brand>-desktop` / `build-<brand>-android` for others (`bin/<BRAND_TARGET_NAME>`). A
  build directory keeps its cached brand; switching brand needs a new directory.
- `BRAND_DEFAULT_PROFILE` is `full` or `simple`; override with
  `-DBRAND_PROFILE_OVERRIDE=full|simple`, or pass it empty to reset to the brand default. What a
  profile shows is the feature table in `src/app/appfeatures.*`; QML binds `AppFeatures.*` and
  never compares profile names. A new control that depends on the profile needs a row in that
  table and a check in `tests/ui-layout/scenes/ProfileGuardScene.qml`.
- Only a brand meant to stay private may add `packs/` weights or `cloud-config.json`; see the root
  agent notes on what a public tree may hold.
