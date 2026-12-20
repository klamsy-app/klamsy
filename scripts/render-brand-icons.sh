#!/usr/bin/env bash
# Rasterize a brand SVG into Android mipmap-*/ic_launcher.png (mdpi…xxxhdpi).
# macOS only (Qt frameworks, Command Line Tools SDK).
# Usage: QT_PREFIX=<Qt>/6.x/macos scripts/render-brand-icons.sh [svg] [brand-res-dir]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SVG=${1:-$ROOT/brand/klamsy/icon.svg}
RES=${2:-$ROOT/brand/klamsy/res}
QT_PREFIX=${QT_PREFIX:-$HOME/Qt/6.12.1/macos}
if [[ ! -d $QT_PREFIX/lib/QtSvg.framework ]]; then
    echo "QtSvg.framework not found under $QT_PREFIX/lib; set QT_PREFIX to a macOS Qt with Qt SVG" >&2
    exit 1
fi
SDK=${CMAKE_OSX_SYSROOT:-/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk}
if [[ ! -d $SDK ]]; then
    SDK=$(xcrun --show-sdk-path)
fi
BIN=$(mktemp "${TMPDIR:-/tmp}/render-brand-icons.XXXXXX")
trap 'rm -f "$BIN"' EXIT
c++ -std=c++17 "$ROOT/scripts/render-brand-icons.cpp" -o "$BIN" \
    -nostdinc++ -isystem "$SDK/usr/include/c++/v1" -isysroot "$SDK" \
    -I"$QT_PREFIX/lib/QtCore.framework/Headers" \
    -I"$QT_PREFIX/lib/QtGui.framework/Headers" \
    -I"$QT_PREFIX/lib/QtSvg.framework/Headers" \
    -F"$QT_PREFIX/lib" \
    -framework QtCore -framework QtGui -framework QtSvg \
    -Wl,-rpath,"$QT_PREFIX/lib"
"$BIN" "$SVG" "$RES"
