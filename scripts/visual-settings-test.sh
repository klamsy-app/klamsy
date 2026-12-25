#!/usr/bin/env bash
# Golden screenshots of the Settings pages (tests/visual/settings-cases.json).
# Usage: scripts/visual-settings-test.sh [build-dir] [--update all|<case-id>] [--only <glob>]
# The goldens are under tests/visual/golden/qt612, made with Qt 6.12 on macOS.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
BUILD_DIR=build-test-visual-settings
if [[ $# -gt 0 && $1 != --* ]]; then
  BUILD_DIR=$1
  shift
fi
QT_PREFIX=${CMAKE_PREFIX_PATH:-$HOME/Qt/6.12.1/macos}
CMAKE_ARGS=(-S "$ROOT/tests/visual" -B "$ROOT/$BUILD_DIR" -DCMAKE_PREFIX_PATH="$QT_PREFIX")
SDK=${CMAKE_OSX_SYSROOT:-}
if [[ -n $SDK ]]; then
  CMAKE_ARGS+=(-DCMAKE_OSX_SYSROOT="$SDK"
               -DCMAKE_CXX_FLAGS="-nostdinc++ -isystem $SDK/usr/include/c++/v1")
fi
cmake "${CMAKE_ARGS[@]}" >/dev/null
cmake --build "$ROOT/$BUILD_DIR" --parallel >/dev/null
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_SCALE_FACTOR=1 QT_ENABLE_HIGHDPI_SCALING=0
# Not --platform: Qt takes that one for itself
export VISUAL_GOLDEN_PLATFORM=qt612
exec "$ROOT/$BUILD_DIR/tst_visual" --cases settings-cases.json \
  --report-dir "$ROOT/$BUILD_DIR/visual-report" "$@"
