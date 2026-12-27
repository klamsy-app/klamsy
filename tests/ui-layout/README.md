# UI layout test

Shows the Settings, pack edit, class properties and cloud-wizard pages offscreen, in three window sizes
(portrait, landscape, a narrow 360x640 phone), and checks the geometry. Also loads brand-profile
guard rows (`ProfileGuardScene`) and send-menu rows.

## What `problems()` / the harness check

`tst_uilayout` fails a row when:

- `problems()` cannot be invoked, throws, returns an invalid value, or returns something that is
  not a list (QML array / string list);
- a QML logic warning was emitted for the scene (`TypeError`, `Error:`, `Unable to assign`,
  `width of null`) — collected from `QQmlEngine::warnings` and the message handler;
- the scene’s `problems()` list is non-empty;
- the scene has a `pixelChecks()` function and a point of the window does not have the colour it
  lists (`{ what, x, y, color }`), as in `SelectedBoxZoomScene`.

Geometry scenes use `Checks.js`: a dialog stays inside the window and is centred; every button is
inside its dialog, not wider than its scrolling area, and reachable by scrolling. The checks are
numbers, not pixels, so they give the same answer on every machine. Pages get fixed answers from
`mocks/Mocks.qml` instead of the real `PackManager`.

## Profile guard (`ProfileGuardScene`)

Rows: `profile-full`, `profile-simple`, `profile-simple-nocloud` (cloud off). The scene binds
`AppFeatures` (never profile name strings) and checks:

- Actions menu entries via `itemAt` + `it.text` / `it.subMenu` (Service, Sync, Send images, Send
  Log, and Export annotations — Service submenu when `serviceMenu`, else a top-level export item
  when `localExport`);
- no submenu is already `opened` when the actions menu opens;
- "Sync with server" lists only the services of the brand's cloud (`profile-full-classes-only`,
  `profile-full-no-services`);
- no two adjacent separators;
- Settings: Models and classes for Edit/Delete (`packEditing`, user-installed rows) and Add pack
  buttons (`packAdding`); Diagnostics for Enable Logging (`logging`) and the service actions.

## Run

```
cmake -S tests/ui-layout -B build-tests/ui-layout -DCMAKE_PREFIX_PATH=<Qt 6.7.3 for the desktop>
cmake --build build-tests/ui-layout
build-tests/ui-layout/tst_uilayout
```

On macOS with only the Command Line Tools, also pass `-DCMAKE_OSX_SYSROOT=<SDK>` and
`-DCMAKE_CXX_FLAGS="-nostdinc++ -isystem <SDK>/usr/include/c++/v1"`, as for `tests/cloud-model`.

## Screenshots

`UI_LAYOUT_GOLDEN=update` writes reference images to `golden/`; `UI_LAYOUT_GOLDEN=compare` fails when more
than a small share of pixels differ from them. Pixels depend on fonts and the machine, so compare only
on the machine that made the references.

A build and this test prove the layout in an offscreen window, not on a device: check a phone after a layout change.
