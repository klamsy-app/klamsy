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
   (`UploadManager::roboflowSplit`, `qml/settings/SettingsPage.qml`). That is enough to ship and learn
   from users. Cheap next step: when **Send images** runs with destination `roboflow-dataset`,
   let the user pick the split once for that batch (default = the Settings value). Later, if
   people ask: a per-photo chip on the viewer (default `train`, change before send), the way
   Roboflow's own annotate UI does — store the choice with the photo and pass it into the
   upload request. Do not build the per-photo path until there is feedback that the Settings
   (or batch) choice is not enough. Start in `src/upload/uploadmanager.*`, `src/upload/uploaddestination.*` (Roboflow
   upload query) and `qml/sheets/ActionsMenu.qml` / the sending popup.

## Platforms and tooling

7. **iOS build.** QML and the C++ core are shared; the Java calls (`src/platform/javanativeutils.h`,
   `android/src/`) and the gallery permission need iOS counterparts. Needs an Apple developer
   account to sign and run on a device. Acceptance: a Debug build installs on a physical iPhone
   or iPad, camera permission works, and one photo can be annotated and exported.
8. **Desktop packaging:** the desktop build runs from its build directory only. Package it with
   `qt_generate_deploy_qml_app_script` (or windeployqt / macdeployqt), including ONNX Runtime and
   the model pack.
9. **CI:** a Linux job that builds the APK and runs `tests/annotation-export`,
   `tests/pack-library`, `tests/detector-config`, `tests/cloud-model`, `tests/cloud-wizard` and `tools/detector-cli`.
10. **Translations:** the UI has a Ukrainian translation (`translations/`); add others.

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

14. **Qt ≥ 6.10 upgrade, and a timeout for still-capture precapture wait.** Qt 6.10 fixes the
    stale screen orientation after a portrait lock (QTBUG-132718). Separately, Qt's Android still
    path can wait forever for a precapture / AE state on some devices; add a timeout fallback
    (upstream or app-side) so the shutter cannot stick grey. Acceptance: build and run on Qt
    ≥ 6.10; orientation after portrait lock matches the device; a hung precapture recovers
    within a bounded time and the next shot works.

## Settings and tour (after 0.1)

15. **Packs list separate from Upload Destination.** Today the Model packs tab mixes pack
    switching with per-pack upload destination controls (`qml/settings/SettingsPage.qml`). Split them so
    choosing a pack and configuring where it uploads are distinct screens or clear sections.
    Acceptance: a new user can change the active pack without opening upload-destination fields.

16. **Gear next to the model dropdown.** Put a settings affordance beside the on-camera / toolbar
    pack chip (or dropdown) so pack options are one tap away, not only via the full Settings
    page. Acceptance: the control is visible when a pack is active and opens the pack's edit /
    destination UI.

17. **Tour step showing the model dropdown.** Extend `qml/mascot/MascotTour.qml` so a step highlights
    the model / pack control and explains that packs choose what the app recognises. Acceptance:
    replaying the tour shows that step when the control is visible; Simple profile still skips
    it when the control is hidden.

18. **Long model-name truncation.** Long pack names must elide or wrap in the pack chip,
    Settings list and send UI without pushing other chrome off-screen. Acceptance: a name longer
    than the chip width stays inside its layout bounds in portrait and landscape (ui-layout or
    visual check).
