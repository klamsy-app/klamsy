#!/usr/bin/env bash
# Package a Klamsy macOS .app with macdeployqt (COCO pack inside) and wrap it in a .dmg.
# Unsigned is fine for local use. Signing and notarization need an Apple Developer
# account — see docs/releasing.md (not done by this script).
#
# Usage:
#   scripts/package-macos.sh [--build-dir <dir>] [--out <dmg>] [--keep-work]
#
# Defaults: --build-dir build-desktop-klamsy, --out dist/Klamsy.dmg
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
QT_PREFIX=${QT_PREFIX:-${QT_HOST_PATH:-$HOME/Qt/6.12.1/macos}}
MACDEPLOYQT=${MACDEPLOYQT:-$QT_PREFIX/bin/macdeployqt}
BUILD_DIR=$ROOT/build-desktop-klamsy
OUT_DMG=$ROOT/dist/Klamsy.dmg
KEEP_WORK=0

while [[ $# -gt 0 ]]; do
    case $1 in
        --build-dir)
            BUILD_DIR=${2:?--build-dir needs a path}
            shift 2
            ;;
        --out)
            OUT_DMG=${2:?--out needs a path}
            shift 2
            ;;
        --keep-work|--keep-temp)
            KEEP_WORK=1
            shift
            ;;
        -h|--help)
            sed -n '2,12p' "$0"
            exit 0
            ;;
        *)
            echo "unknown argument: $1" >&2
            exit 2
            ;;
    esac
done

die() { echo "error: $*" >&2; exit 1; }

[[ -x $MACDEPLOYQT ]] || die "macdeployqt not found at $MACDEPLOYQT (set QT_PREFIX)"
BIN=$BUILD_DIR/bin/klamsy
# The version of this build, as CMake recorded it
APP_VERSION=$(sed -n 's/^CMAKE_PROJECT_VERSION:[A-Z]*=//p' "$BUILD_DIR/CMakeCache.txt" 2>/dev/null || true)
APP_VERSION_CODE=$(sed -n 's/^APP_VERSION_CODE:INTERNAL=//p' "$BUILD_DIR/CMakeCache.txt" 2>/dev/null || true)
[[ -x $BIN ]] || die "missing $BIN — build Klamsy first (see BUILDING.md)"
[[ -n $APP_VERSION && -n $APP_VERSION_CODE ]] || die "no app version in $BUILD_DIR/CMakeCache.txt — configure the build again"
PACK_SRC=
if [[ -f $BUILD_DIR/bin/pack/manifest.json ]]; then
    PACK_SRC=$BUILD_DIR/bin/pack
elif [[ -f $ROOT/brand/klamsy/packs/manifest.json ]]; then
    PACK_SRC=$ROOT/brand/klamsy/packs
else
    die "no COCO pack at $BUILD_DIR/bin/pack or brand/klamsy/packs"
fi

ONNX_LIB=
for c in \
    "$BUILD_DIR"/_deps/onnxruntime-*/lib/libonnxruntime.1.*.dylib \
    "$BUILD_DIR"/_deps/onnxruntime-*/lib/libonnxruntime.dylib
do
    if [[ -f $c ]]; then
        ONNX_LIB=$c
        break
    fi
done
[[ -n $ONNX_LIB ]] || die "libonnxruntime not found under $BUILD_DIR/_deps"

WORK=$(mktemp -d /tmp/klamsy-macos-pkg-XXXXXX)
cleanup() {
    if [[ $KEEP_WORK -eq 0 ]]; then
        rm -rf "$WORK"
    else
        echo "work directory kept: $WORK"
    fi
}
trap cleanup EXIT

APP=$WORK/Klamsy.app
MACOS=$APP/Contents/MacOS
RES=$APP/Contents/Resources
FW=$APP/Contents/Frameworks
mkdir -p "$MACOS" "$RES" "$FW"

cp "$BIN" "$MACOS/klamsy"
chmod +x "$MACOS/klamsy"

# Minimal Info.plist so Finder and Gatekeeper see a bundle id.
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>en</string>
    <key>CFBundleExecutable</key>
    <string>klamsy</string>
    <key>CFBundleIdentifier</key>
    <string>org.klamsy.app</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>Klamsy</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>$APP_VERSION</string>
    <key>CFBundleVersion</key>
    <string>$APP_VERSION_CODE</string>
    <key>LSMinimumSystemVersion</key>
    <string>12.0</string>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>NSCameraUsageDescription</key>
    <string>Klamsy uses the camera to take photos for recognition.</string>
</dict>
</plist>
PLIST

# Bundled pack lives next to the executable (ModelPack::defaultDir → applicationDirPath/pack).
mkdir -p "$MACOS/pack"
cp -R "$PACK_SRC/." "$MACOS/pack/"

# Seed Frameworks with ONNX Runtime so macdeployqt rewrites the binary to @loader_path.
ONNX_NAME=libonnxruntime.1.16.3.dylib
if [[ -f ${ONNX_LIB%/*}/$ONNX_NAME ]]; then
    cp "${ONNX_LIB%/*}/$ONNX_NAME" "$FW/$ONNX_NAME"
else
    cp "$ONNX_LIB" "$FW/$ONNX_NAME"
fi

echo "== macdeployqt"
"$MACDEPLOYQT" "$APP" \
    -qmldir="$ROOT/qml" \
    -libpath="$QT_PREFIX/lib" \
    -libpath="$(dirname "$ONNX_LIB")" \
    -executable="$MACOS/klamsy" || true
# macdeployqt prints ERROR lines for optional SQL client dylibs; require the binary still runs.

# Ad-hoc sign after any rewrite so macOS does not SIGKILL an invalid signature.
codesign --force --deep --sign - "$APP"

echo "== start smoke"
# Cocoa plugin is what macdeployqt ships; clear any offscreen override from the caller.
# On a headless agent the GUI may abort after init — treat SettingsManager init as success.
unset QT_QPA_PLATFORM QT_QUICK_BACKEND || true
env -u QT_QPA_PLATFORM -u QT_QUICK_BACKEND "$MACOS/klamsy" >"$WORK/run.out" 2>"$WORK/run.err" &
APP_PID=$!
sleep 3
STARTED=0
if kill -0 "$APP_PID" 2>/dev/null; then
    STARTED=1
    kill "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
elif grep -q 'SettingsManager initialized' "$WORK/run.err" "$WORK/run.out" 2>/dev/null; then
    STARTED=1
fi
if [[ $STARTED -ne 1 ]]; then
    cat "$WORK/run.err" >&2 || true
    die "Klamsy.app did not start"
fi
echo "  app starts (pid was $APP_PID)"
# Confirm pack and onnx are inside the bundle.
[[ -f $MACOS/pack/model.onnx ]] || die "pack missing inside .app"
if [[ ! -f $FW/$ONNX_NAME && ! -f $MACOS/$ONNX_NAME ]]; then
    die "onnxruntime missing inside .app"
fi

echo "== dmg"
mkdir -p "$(dirname "$OUT_DMG")"
STAGE=$WORK/dmg-stage
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/Klamsy.app"
ln -s /Applications "$STAGE/Applications"
rm -f "$OUT_DMG"
hdiutil create -volname Klamsy -srcfolder "$STAGE" -ov -format UDZO "$OUT_DMG"

SIZE=$(wc -c < "$OUT_DMG" | tr -d ' ')
SHA=$(shasum -a 256 "$OUT_DMG" | awk '{print $1}')
echo
echo "macOS package OK (unsigned)"
echo "  app:  $APP (in work dir; copied into the dmg)"
echo "  dmg:  $OUT_DMG"
echo "  size: $SIZE bytes"
echo "  sha256: $SHA"
echo "  pack: $PACK_SRC → Contents/MacOS/pack"
echo
echo "Signing / notarization are not done here. See docs/releasing.md."
