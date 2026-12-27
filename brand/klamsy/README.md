# Klamsy (public default brand)

Public product brand for `-DBRAND_DIR=brand/klamsy` (also the default when `BRAND_DIR` is
omitted). Values are in `brand.cmake`. Application id: `org.klamsy.app`.

Launcher icons live under `res/mipmap-*/ic_launcher.png` (required for Android configure;
see `icon.svg` and `scripts/render-brand-icons.sh`). Adaptive icon layers (API 26+) and the
Android 13+ monochrome paw mark live under `res/mipmap-anydpi-v26/` and `res/drawable-*`;
`icon-dark.svg` is the night tile (not wired into the build yet). `ic_stat_notify` is the
paw mark for a future notification/small icon — the app does not post notifications today.
It ships **no** `cloud-config.json` and **no** built-in packs: the public app runs offline
for accounts/sync, and recognition is off until a pack is installed or built in.

## Built-in pack (optional)

To put the COCO demo in this brand's `packs/` and rebuild:

```sh
# Python 3.10+ (see packs/coco-demo/README.md for the pinned pip install line)
python packs/coco-demo/make_pack.py brand/klamsy/packs --force
```

Without `packs/manifest.json` the app builds and runs; annotation and export work; recognition
stays off until the user adds a pack in Settings.

## Translations

UI strings live in `translations/klamsy_translation_<language>.ts`: `uk`, `pl`, and `en` for the
English plural forms (every file there is picked up at configure).

To add a language, add one file, named with its two-letter code. No code changes: the build puts it
in the app, in the list under Settings and among the Android languages.

```sh
lupdate -recursive . -target-language de_DE -ts brand/klamsy/translations/klamsy_translation_de.ts
```

Translate it (Qt Linguist opens it), then build. `python3 scripts/check-translations.py` says which
texts are still missing.

See [docs/own-build.md](../../docs/own-build.md).
