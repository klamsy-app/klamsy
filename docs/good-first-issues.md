# Good first issues

Self-contained tasks for a first contribution. Each one names where to start.

## Model packs and detection

1. **Guess the format when the manifest has none,** from the shapes of the model's inputs and
   outputs (see [Formats](reference/pack-manifest.md#formats)). The manifest's settings must still win.
2. **More decoders:** YOLOX, and RT-DETR and D-FINE exports with two inputs (the image and its
   size). Keep the existing outputs byte-identical
   ([tools/detector-cli](../tools/detector-cli/README.md)).
3. **Use the model's `names` metadata as labels** when a pack has no `labels.json`.

## Annotation and export

4. **Export only the opened photos,** or a date range, instead of every annotated photo
   (`DataController::exportAnnotations`).
5. **Train/validation split** in the exported `data.yaml`.
6. **Roboflow dataset split at send (and later per photo).** Today Settings has one split
   (`train` / `valid` / `test`) for the whole Roboflow destination
   (`UploadManager::roboflowSplit`, `qml/settings/DestinationSettings.qml`). That is enough to ship and learn
   from users. Cheap next step: when **Send images** runs with destination `roboflow-dataset`,
   let the user pick the split once for that batch (default = the Settings value). Later, if
   people ask: a per-photo chip on the viewer (default `train`, change before send), the way
   Roboflow's own annotate UI does — store the choice with the photo and pass it into the
   upload request. Do not build the per-photo path until there is feedback that the Settings
   (or batch) choice is not enough. Start in `src/upload/uploadmanager.*`, `src/upload/uploaddestination.*` (Roboflow
   upload query) and `qml/sheets/SendSheet.qml`.

## Platforms and tooling

7. **iOS build.** QML and the C++ core are shared; the Java calls (`src/platform/javanativeutils.h`,
   `android/src/`) and the gallery permission need iOS counterparts. Needs an Apple developer
   account to sign and run on a device. Acceptance: a Debug build installs on a physical iPhone
   or iPad, camera permission works, and one photo can be annotated and exported.
8. **Desktop packages:** CI packs a Windows zip, a macOS dmg and a Linux AppImage
   (`.github/workflows/build.yml`), but releases do not carry them yet. Try one on a clean machine
   and fix what is missing.
9. **CI:** build `tools/detector-cli` on Linux and run it on a few photos.
10. **Translations:** the UI has Ukrainian and Polish translations; a new language is one file
    ([brand/klamsy/README.md](../brand/klamsy/README.md#translations)).

## Camera and photo layout (after 0.1)

11. **One placement function for viewfinder ↔ photo.** Replace the special cases in `Main.qml`
    (and the shared `CameraFrame` inputs) with a single function driven by: the shot is what you
    saw (photo sits where the viewfinder was, same size); turning the phone rotates the photo
    about its centre; 1:1 never moves; the same result whether the photo was shot in portrait or
    landscape. Acceptance: a `tests/ui-layout` scene per aspect × shot-orientation case that
    fails before the change and passes after.

12. **16:9 landscape side bands.** In landscape 16:9 the photo should stay full width and may
    run under the thumbnail strip, instead of pulling in from the right and leaving dark side
    bands. Acceptance: ui-layout (or device) check that the photo's left and right edges match
    the viewfinder's in landscape 16:9.

13. **Camera stops as soon as the still arrives.** Today the camera can keep running after the
    capture preview is on screen (`qml/camera/CameraScreen.qml`). Stop it when the still (or freeze
    frame) is ready so the sensor and preview pipeline do not stay hot. Acceptance: after one
    successful capture, the camera is stopped before the annotate screen settles; a second
    capture still works when returning to the camera.

14. **A timeout for still-capture precapture wait.** Qt's Android still path can wait forever for a
    precapture / AE state on some devices; add a timeout fallback (upstream or app-side) so the
    shutter cannot stick grey. Acceptance: a hung precapture recovers within a bounded time and
    the next shot works.

## Settings

15. **Long model-name truncation.** Long pack names must elide or wrap in the pack chip,
    Settings list and send UI without pushing other chrome off-screen. Acceptance: a name longer
    than the chip width stays inside its layout bounds in portrait and landscape (ui-layout or
    visual check).
