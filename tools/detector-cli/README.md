# detector-cli

Runs the app's on-device detector (`src/detection/onnxdetector.cpp`) on a desktop and prints the detections
as JSON. Use it to check that a change to the detector keeps the same boxes and classes: run
the CLI built from the base branch and from your branch on the same photos, then compare the
two outputs byte for byte.

## Build

You need the desktop Qt (6.5+) and ONNX Runtime for your platform, in a folder with `include/`
and `lib/`, the same version as the Android AAR in `android/libs/` (currently 1.16.3). The
desktop build of the app downloads exactly that into `build-desktop/_deps/` (see
[BUILDING.md](../../BUILDING.md#onnx-runtime-on-the-desktop)), so build the app once and point to it:

```sh
cmake -S tools/detector-cli -B build-detector-cli \
    -DCMAKE_PREFIX_PATH=$HOME/Qt/6.12.1/macos \
    -DONNXRUNTIME_ROOT=$PWD/build-desktop/_deps/onnxruntime-osx-arm64-1.16.3 \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build-detector-cli
```

On macOS 26 with Qt 6.7, linking fails with `framework 'AGL' not found`, because the macOS 26
SDK no longer has AGL. Build against an older SDK, for example
`-DCMAKE_OSX_SYSROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk`.

## Run

Pass a model pack folder (`manifest.json` plus the model it names, see `src/detection/modelpack.h`):

```sh
build-detector-cli/detector-cli --pack path/to/pack photo1.jpg photo2.jpg > detections.json
```

Without `--pack` the detector uses the app's default `assets:/pack`, which on a desktop is a
relative path: a folder named `assets:` in the current directory.

The output is one JSON array with an entry per photo: `image` (file name), `width`, `height`
and `detections`. Each detection has `x`, `y` (box centre), `width`, `height` in photo pixels,
`confidence` and `class`.
