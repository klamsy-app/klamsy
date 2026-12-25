#!/usr/bin/env bash
# Build the desktop app with the checks of tests/app and run it offscreen: it starts from its
# own main(), with its real Main.qml, and fails when the window cannot be created.
#
# Usage: scripts/test-app-start.sh [cmake arguments]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

klamsy_export_toolchain_env

QT_DESKTOP=${CMAKE_PREFIX_PATH:-$(klamsy_detect_qt_desktop)}
MAC_ARGS=()
while IFS= read -r line; do
    [[ -z $line ]] && continue
    MAC_ARGS+=("$line")
done < <(klamsy_mac_sdk_cmake_args || true)

build=$ROOT/build-test-app-start
cmake -S "$ROOT" -B "$build" -DCMAKE_PREFIX_PATH="$QT_DESKTOP" -DKLAMSY_APP_CHECK=ON \
    ${MAC_ARGS[@]+"${MAC_ARGS[@]}"} "$@"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-6}"

run_dir=$(mktemp -d)
trap 'rm -rf "$run_dir"' EXIT
exe=$(find "$build/bin" -maxdepth 1 -type f -perm -u+x ! -name '*.dylib' | head -1)
cd "$run_dir"
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software "$exe"
