#!/usr/bin/env bash
# Build the desktop app with the checks of tests/app and run it offscreen: it starts from its
# own main(), with its real Main.qml, and fails when the window cannot be created.
#
# Usage: scripts/test-app-start.sh [cmake arguments]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

python3 "$ROOT/scripts/check-back-closes-sheets.py"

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

exe=$(find "$build/bin" -maxdepth 1 -type f -perm -u+x ! -name '*.dylib' | head -1)
# The checks need a model in the build. The weights are not in git, so without a brand pack
# they get the demo pack's description with an empty model: nothing is recognised here
pack=$(dirname "$exe")/pack
if [[ ! -f $pack/manifest.json ]]; then
    mkdir -p "$pack"
    cp "$ROOT/packs/coco-demo/manifest.json" "$ROOT/packs/coco-demo/labels.json" "$pack/"
    : >"$pack/model.onnx"
    echo "no model pack in the brand: checking with a stand-in"
fi

runs=$(mktemp -d)
trap 'rm -rf "$runs"' EXIT
# Every language the brand has a translation file for
for ts in "$ROOT"/brand/klamsy/translations/*.ts; do
    language=${ts%.ts}
    language=${language##*_}
    echo "== start in $language"
    mkdir "$runs/$language"
    (cd "$runs/$language" &&
        KLAMSY_APP_CHECK_LANGUAGE=$language QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software "$exe")
done
