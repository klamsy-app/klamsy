---
name: brand-design
description: >
  Design a visual brand for this Qt/QML object-recognition app. Use when creating or
  revising brand/<name>/theme.json, mascot SVGs, tour copy, or a Design canvas that
  should drop into the app without changing QML layouts.
---

# Brand design for this app

Produce a **drop-in brand**: tokens, optional mascot, optional tour copy. Do **not** invent
new screens, rearrange chrome, or add web-only visual effects. Layouts and components are
fixed in QML; only the theme and brand assets change.

## Inputs to read first

1. `design/theme.schema.json` — required shape of `brand/<name>/theme.json`.
2. `design/reference/*.dc.html` — Klamsy system and screens (Main, mascot, Tour, Camera,
   Preview, Edit, Send, Settings). Treat them as the layout contract.
3. An existing public example: `brand/example-cats/theme.json` (and Klamsy under
   `brand/klamsy/` if present in the checkout).

## What you may change

| Allowed | Not allowed |
|---|---|
| Colours (light + dark), radii, font family + files | New screens, nav structure, control placement |
| `mascot: true\|false` and optional mascot SVGs | Blur, glass, shadows beyond flat fills, CSS filters |
| Tour step titles/body (EN; UK via brand `.ts` later) | Hard-coded hex in QML (tokens only in theme.json) |
| 12 detection colours | More or fewer than 12 detection colours |

## theme.json contract

Required top-level keys: `font`, `mascot`, `radii`, `colors`, `detectionColors`.

- **font.family** — PostScript/family name the app will request (e.g. `Nunito`, `Inter`).
- **font.files** — paths relative to the brand directory (TTF/OTF; put OFL fonts under
  `brand/<name>/fonts/` and note them in `THIRD_PARTY_NOTICES.md` when shipping).
- **mascot** — `true` shows the mascot tour and empty-state poses; `false` skips mascot UI.
- **radii** — integers dp: `small`, `control`, `card`, `sheet` (Klamsy 8/14/20/28;
  tighter brands often use 8/12/16/24).
- **colors.light / colors.dark** — each needs:
  `background`, `surface`, `surface2`, `outline`, `ink`, `ink2`, `primary`, `onPrimary`,
  `bracket`, `danger`, `photoChrome`. Hex only: `#RRGGBB`.
- **detectionColors** — exactly **12** `#RRGGBB` values, used in order for class boxes.

`photoChrome` is the shared camera/photo media stage (near-black). Keep it dark in both
schemes so the photo plane stays consistent.

## Contrast and detection palette rules

Run `scripts/check-theme.py brand/<name>/theme.json` before shipping. It enforces WCAG AA:

- `ink` and `ink2` on `background` and on `surface` (≥ 4.5:1)
- `onPrimary` on `primary` (≥ 4.5:1)
- Label ink `#1A120C` on **each** of the 12 detection colours (≥ 4.5:1)

Detection palette guidance (beyond the checker):

- Colours must be **light enough** for dark label text `#1A120C`.
- Prefer distinct **lightness**, not only hue — boxes stay separable in greyscale and for
  colour-vision deficiency.
- Avoid near-duplicates; reserve very light neutrals carefully (white is allowed only if
  stroke/halo still reads on the photo).

## Touch and QML limits

- Minimum interactive height/width **48 dp** (buttons, chips, handles’ touch area).
- Flat shapes only: filled rects/rounded rects, 1–3 dp strokes, no blur, no backdrop-filter,
  no multi-layer drop shadows, no animated gradients as chrome.
- Type sizes in the app are fixed (28/20/16/14/12); pick a font that covers Latin + Cyrillic
  if you ship Ukrainian.

## Optional mascot (8 poses)

Only when `mascot: true`. Flat SVG, **viewBox `0 0 200 240`**, no filters/blur. Pose file
names (under `qml/mascot/` for the default brand, or brand-documented paths matching the
Mascot helper):

`hello`, `camera`, `drawing`, `oops`, `backpack`, `parcel`, `searching`, `yay`

Match the silhouette language of the mascot mockup under `design/reference/`: simple fills,
readable at ~96 dp height on a phone.

## Optional first-launch tour

When `mascot: true`, the app shows a 7-step coach-mark tour once (replayable from Settings).
Copy goes through `qsTr` / brand translation files — supply English titles and one-sentence
bodies aligned to the steps in `design/reference/Tour.dc.html`. Do not invent extra steps or
coordinate-based highlights; QML finds targets by `objectName`.

When `mascot: false`, skip mascot art and tour assets; safety/notice copy belongs in the
brand pack/`notice` and translations, not in theme.json.

## Deliverables

1. `brand/<name>/theme.json` valid against the schema and `check-theme.py`.
2. Optional: eight pose SVGs + tour EN strings for translators.
3. Optional Design canvas: system sheet (tokens + components) + the same screens as the
   reference mockups — same layout, new tokens.

Do **not** emit QML, C++, or CMake changes unless the human explicitly asks for app code.

## Ready-to-paste prompt (Claude → Design)

Copy everything in the block below into a Design chat, then attach
`design/reference/Main.dc.html` (and other reference screens as needed):

```text
You are designing a visual brand for a phone app that recognises objects in photos
(Qt/QML). Layouts and components are fixed — change only colour tokens, typeface, radii,
optional flat mascot, and tour copy.

Read design/theme.schema.json and the attached design/reference/*.dc.html mockups
(390×844). Keep the same screens and control placement as those mockups.

Output:
1) A Design canvas: system (colours light/dark, type, radii, 12 detection colours,
   components) plus Camera, Preview, Edit, Send, Settings, and optional Tour.
2) A complete theme.json matching the schema (font, mascot true/false, radii, colors
   light/dark, detectionColors length 12).
3) If mascot is true: 8 flat SVG mascot poses (viewBox 0 0 200 240) named hello, camera,
   drawing, oops, backpack, parcel, searching, yay — and EN tour step titles/bodies
   matching the reference Tour steps.

Rules: WCAG AA for ink/ink2 on background/surface, onPrimary on primary, and #1A120C on
every detection colour; detection colours distinct in lightness; touch targets 48 dp;
flat shapes only (no blur, glass, or web-only effects). photoChrome stays near-black.

After drafting theme.json, mentally apply scripts/check-theme.py — fix any contrast
failures before finishing.
```

## Verify

```sh
python3 scripts/check-theme.py brand/<name>/theme.json
```

Then build with `-DBRAND_DIR=brand/<name>` (see `docs/own-build.md` and
`docs/design-your-brand.md`).
