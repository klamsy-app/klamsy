# Visual golden-screenshot suite (Klamsy)

The goldens were made with Qt 6.7.3. Builds now use Qt 6.12, which may render some text or
controls differently; regenerating goldens needs a human decision.

Klamsy UI screens, menus, sheets and dialogs are rendered inside an `ApplicationWindow` host
(`VisualHost.qml`) with the Qt software backend on `offscreen`, grabbed with
`QQuickWindow::grabWindow` (Overlay popups included), and compared to PNGs under
`golden/<platform>/`.

Cases come from `inventory.json` via `tools/generate_cases.py`: baseline screen goldens plus
**tap paths** (synthetic touch at a control’s visual centre) and known reopen chains. A coverage
gate walks each scene’s item tree and fails if an interactive `objectName` is missing from the
inventory or has no generated case.

## Settings pages (Qt 6.12)

`settings-cases.json` is a second list, with its own goldens under `golden/qt612/`: the pages of
Settings in both themes and languages, upright and turned. It leaves the 6.7.3 goldens alone.

```sh
scripts/visual-settings-test.sh                      # compare
scripts/visual-settings-test.sh --update <case-id>   # accept an intended change, after looking at it
```

The list is written by `tools/generate_settings_cases.py`.

## Run

```sh
# From the repo root. First time (or after inventory/case changes): create goldens.
scripts/visual-test.sh build-test-visual --update all

# Compare against goldens (fails on mismatch, missing golden, coverage, or determinism).
scripts/visual-test.sh build-test-visual

# One case or a glob:
scripts/visual-test.sh build-test-visual --only 'menu-root-r0-light'
scripts/visual-test.sh build-test-visual --only 'tap-camera-*'
scripts/visual-test.sh build-test-visual --only 'chain-*'

# Shard / parallel (also auto-enabled when the matrix is large):
scripts/visual-test.sh build-test-visual --shard 1/4
scripts/visual-test.sh build-test-visual --jobs 4
```

Optional Qt / SDK overrides: `CMAKE_PREFIX_PATH`, `CMAKE_OSX_SYSROOT` (same as other desktop tests).

The run writes `<build-dir>/visual-report/` (`report.json`, `index.html`, coverage table, and
per-failure `new.png` / `golden.png` / `diff.png` / `triptych.png`). Exit status is non-zero on
any failure, missing golden, failed coverage, or failed determinism check.

Text contrast: with `VISUAL_CONTRAST=report` every grab is also scanned for text that is hard
to read. Each visible text item is drawn once as is and once with its colour set to transparent;
the pixels that change are the text, and the most common pixel left in its rectangle is its
background. Text below `VISUAL_CONTRAST_MIN` (default 3.0:1) is listed in `contrast.json` and
`report.json`, with the case, step, text and ratio. `VISUAL_CONTRAST=fail` also fails the case.
The scan grabs the window once per text item, so run it on a subset (`--only`) or overnight:

```sh
VISUAL_CONTRAST=report scripts/visual-test.sh build-test-visual --only '*-r0-*'
```

Regenerate the case list after editing `inventory.json`:

```sh
python3 tests/visual/tools/generate_cases.py
```

## Platforms and goldens

Goldens are keyed by platform directory:

| Directory | When |
|---|---|
| `golden/offscreen/` | Default desktop software/offscreen suite (current set) |
| `golden/macos/` | Later: native macOS windowing |
| `golden/ios/` | Later: iOS device/simulator |
| `golden/windows/` | Later: Windows |

Select the set with `--platform <name>` or `VISUAL_GOLDEN_PLATFORM`. The case list is the same;
only the PNG root changes. Single-grab cases use `golden/<platform>/<id>.png`. Multi-step tap
paths use `golden/<platform>/<id>/<label>.png` (one PNG per `{"golden": "label"}` step).

### Running on another platform later

1. Build the visual test against that platform’s Qt (same sources; no Android-only harness code).
2. Run with the real QPA plugin, e.g. `QT_QPA_PLATFORM=cocoa` (macOS) or the iOS/Windows equivalent,
   and `--platform macos` (or `ios` / `windows`).
3. `--update all` once to seed `golden/<platform>/`, then commit those PNGs separately from
   `offscreen`.
4. Keep `inventory.json` and `cases.json` shared so coverage stays aligned across platforms.

## Reading the report

Open `build-test-visual/visual-report/index.html`. The coverage table summarises screen × rotation
× theme. Each case row is a path or baseline; failures include a side-by-side triptych
(new | golden | diff). `report.json` is the machine-readable summary (includes `totalTimeSec`,
`coverage`, `platform`).

A pixel counts as changed when any RGB channel differs by more than **16**. A case fails when
changed pixels exceed **0.1%** of compared pixels (per-case `maxDiffShare` and `masks` in
`cases.json` may override).

### Alt goldens

Some grabs settle into a few byte-stable font/AA attractors across process starts (CoreText /
Nunito under software offscreen). When the primary golden is not close enough, the harness also
tries sibling **alt** PNGs next to it:

| Layout | Pattern |
|---|---|
| Single-grab case | `golden/<platform>/<caseId>.alt.png`, `.alt2.png`, … |
| Labeled grab | `golden/<platform>/<caseId>/<label>.alt.png`, … |

Alts are allowed only as extra known-good grabs for the same case/label. An alt uses the same
`channelTolerance` and `maxDiffShare` as the primary (a stricter maxDiffShare 0 for alts was
flaky under software/offscreen across full suite runs). Create an alt by copying a stable grab
that differs from the primary but is still a correct UI shot (do not raise the case tolerance
instead).

`--update <case-id>` rewrites each grab’s primary PNG and **deletes** that stem’s `.alt*.png`
siblings so stale attractors do not linger after an intentional UI change.

## Accepting an intended change

1. Look at the failure triptych in the report.
2. If the new image is correct:
   ```sh
   scripts/visual-test.sh build-test-visual --update <case-id>
   ```
3. Re-run without `--update` and confirm the case passes.
4. Commit the updated PNG(s) under `tests/visual/golden/<platform>/` with the UI change.

`--update all` rewrites every golden; only use it when the whole suite’s look is intentionally new.

### expectedFail and goldens

A case that **fails to run** compares no picture. It is a failure of its own, `not compared: …`
(`notCompared` in the report), listed under `inventory.json` → `expectedFail` or not, and never
mixed with a picture that differs. A listed case that **runs cleanly** compares every grab that has
a golden:

- all present goldens match → **XPASS** (passed; remove the expectedFail when stable)
- any grab lacks a golden → **XPASS-UNCOMPARED** (not passed; capture with
  `--update <case-id>`, never `--update all`)
- a present golden differs → ordinary FAIL

The wrapper fails on not-passed cases (including XPASS-UNCOMPARED) and on coverage/determinism;
it does not treat a passed XPASS row as a missing-golden failure.

## Inventory and taps

`inventory.json` lists every screen state and each interactive control’s stable `objectName`, what
tapping it opens, how to close it (`back`, `tapOutside`, or `tap:<name>`), and visibility
(`always` / `portraitOnly` / `rotatedOnly`). The generator emits, for each control × rotation ×
theme: open → golden → close → assert start → reopen (unless `tapOnly`).

Harness steps deliver **synthetic touch events** at the control centre (mapped through item
rotation). A blocking overlay or dead control fails the case. Known chains (⋮ → Clear → Cancel → ⋮,
Settings close → ⋮, pack chip → picker, rotate while a sheet is open) live under `chains` in the
inventory.

If a reopen/close check fails because the app is broken, mark the case in
`inventory.json` → `expectedFail` with an `id` and `reason` (do not silently “fix” product UI).

## Adding a control or case

1. Give the QML control a stable `objectName`.
2. Add it under the right screen in `inventory.json`.
3. `python3 tests/visual/tools/generate_cases.py`
4. `scripts/visual-test.sh build-test-visual --update <new-case-id-or-glob>`
5. Open the new PNG(s) and check for cut text, overlap, flush edges, wrong colours.

Manifest fields: `id`, `group`, `scene`, `width`, `height`, `rotation`, `theme` (`light`/`dark`),
`variant`, `steps`, optional `target`, `requireFields`, `maxDiffShare`, `masks`, `props`,
`expectedFail`, `coverageControl`, `coverageScreen` (baseline/chain only; taps use
`coverageControl`). Reviewed controls that cannot get a working case yet live in
`coverage-uncovered.json` (screen + control + reason) so the coverage gate can see the gap.

## Determinism

Animations use `VisualMotion.qml` (0 ms). Fixtures are synthetic gradients generated by the runner
(no real photos, no network). The bundled Nunito font is loaded. Device rotation comes from a stub.
Date strings in photo info use a fixed timestamp.
