# Example Cats (sample brand dir)

Placeholder brand for `-DBRAND_DIR=brand/example-cats`. Values are in `brand.cmake`.
Sample brand for experiments. The public default is `brand/klamsy`.

This folder ships neutral placeholder launcher icons under `res/mipmap-*/ic_launcher.png`
(required for Android configure). It ships no packs, cloud-config or translations. Optionally add:

- `packs/` (built-in model pack: `manifest.json` + ONNX + labels)
- `cloud-config.json` (without it the app builds offline)
- `translations/*.ts` (every `.ts` under that folder is picked up at configure)

`BRAND_TRANSLATIONS_TS` in `brand.cmake` may also name a `.ts` file relative to the source
tree; if set, that file must exist or configure fails.

See [docs/own-build.md](../../docs/own-build.md).
