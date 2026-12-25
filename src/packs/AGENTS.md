# Agent notes: src/packs

Installing, listing, switching and deleting model packs. The manifest format itself is in
[docs/reference/pack-manifest.md](../../docs/reference/pack-manifest.md); the detector that runs a
pack is in `src/detection` (its own AGENTS.md). Tests: `tests/pack-library`, `tests/pack-manager`.

## Zip import (`zipextract.*`, `packlibrary.*`)

- The zip holds `manifest.json` and the files it names, at its root or inside one folder.
- Caps, checked from the central directory and again while writing each entry: at most 256
  entries; per entry and in total at most 512 MB unpacked on Android and 2 GB on desktop
  (1024-based; messages show MB/GB with one decimal when not whole, KB under 1 MiB, never
  "0 MB"). An entry that expands past its declared size is refused as damaged. Symlinks and
  paths with `..` are refused (`isSafeRelativePath`).
- `id`: 1 to 64 letters, digits, `.`, `_` or `-`, not starting with `.` (`isValidId`). An added
  pack with the same id replaces the old one; the built-in pack's id is refused.
- The manifest is checked as the built-in one is; an invalid one is not installed. A model that
  does not fit its manifest (wrong tensor name, two inputs) installs, and recognition then reports
  why it is off.
- Added packs live in `<app data>/packs/<id>/`; on Android they go with the app.

## Settings → Models and classes

- Lists packs, switches the active one (kept across restarts), deletes added packs. The built-in
  pack cannot be deleted.
- **Edit** (`qml/packs/PackEditDialog.qml`) on any installed pack: class names (the same text as
  the cloud wizard's Class names field, including names a server already returned) and, for a
  cloud pack, consent and API key. Saving rewrites the pack's `labels` and drops the remembered
  server names for that pack, so an alias cannot leave a duplicate entry.
- Class names text: one class per line, `16 = helmet` (id, then name) or a bare name, which gets
  the next id 0, 1, 2, ... in order. A line is `id = name` when it starts with a whole number and
  `=`; a line starting with `#` is a comment. A cloud endpoint only names classes it has seen, so
  on Edit write every line as `id = name`; a bare name would become a new id.
- A cloud server that names a class with a whole number (Roboflow classes called `16`, `17`):
  that number is the class id, not the model's index (`class_id` 9), and it is not remembered as
  a name.

## Annotations and packs

- Each annotation stores the pack it was made with (`Annotations.PackID`); older annotations
  count as the built-in pack. Editing keeps that pack. A photo from another pack shows that
  pack's names, notice and info links, with a line naming the pack; the active pack's notice is
  shown too.
- Export writes only the photos of the pack in use and says how many it left out.
- With the bundled cloud backend, photos annotated with a pack other than the built-in one are
  not sent.

## Rules

- Class ids are fixed: a new version of a pack with the same `id` keeps every id meaning the same
  object. Never renumber or reuse; a pack whose classes change meaning needs a new `id`.
