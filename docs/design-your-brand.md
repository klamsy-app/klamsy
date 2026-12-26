# Design your own brand

You can give a custom build its own colours, typeface, radii, and optional mascot without
editing QML. Layouts stay the same; only `brand/<name>/` assets change.

For application id, icons, packs, and CMake, see [the lab](own-build.md) and the
[brand reference](reference/brand.md).

## 1. Design in Claude

1. Open [claude.ai](https://claude.ai) → **Design**.
2. Paste the prompt from
   [`.claude/skills/brand-design/SKILL.md`](../.claude/skills/brand-design/SKILL.md)
   (the **Ready-to-paste prompt** block).
3. Attach or paste the Klamsy reference mockups under [`design/reference/`](../design/reference/)
   (`Main`, and the screens you care about: `Camera`, `Preview`, `Edit`, `Send`, `Settings`,
   plus `Mascot` / `Tour` if you want a mascot).
4. Ask for a canvas with the system sheet (tokens + components) and those screens, then a
   complete `theme.json` (and SVG poses if the mascot is on).

## 2. Drop assets into a brand folder

```sh
mkdir -p brand/mybrand/fonts
# save theme.json → brand/mybrand/theme.json
# put licensed font files under brand/mybrand/fonts/ and list paths in theme.json
# optional mascot SVGs: follow the pose names in the brand-design skill
```

Start from `brand/example-cats/` (or copy `brand.cmake` / icons from there) so CMake already
has an application id and launcher icons.

## 3. Validate and build

```sh
python3 scripts/check-theme.py brand/mybrand/theme.json
```

The checker validates against [`design/theme.schema.json`](../design/theme.schema.json) and
WCAG AA contrast (ink on surfaces, onPrimary on primary, label ink `#1A120C` on each of the
12 detection colours). Fix any listed pairs before shipping.

`danger` fills the buttons that delete. The optional `dangerText` is the red of warnings and of
red words on the app's own surfaces; without it `danger` is used, which on a dark theme is
usually too dim to read.

```sh
cmake -B build-mybrand -S . \
    -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/macos \
    -DBRAND_DIR=brand/mybrand
cmake --build build-mybrand --parallel
```

Use a **fresh** build directory when switching brands. Details: [own-build.md](own-build.md).
