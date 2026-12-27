#!/usr/bin/env bash
# Build and run the slow tests: the ones an ordinary run skips. Run them before a release.
# Prints what ran and how long each took. Exit 0 only when every one passes.
# Needs about 1 GB of free disk.
#
# Usage: scripts/run-slow.sh
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

klamsy_export_toolchain_env

QT_DESKTOP=${CMAKE_PREFIX_PATH:-$(klamsy_detect_qt_desktop)}
if [[ -z $QT_DESKTOP ]] || ! klamsy_is_qt_prefix "$QT_DESKTOP"; then
    echo "error: Qt $KLAMSY_QT_DESKTOP_MIN_VERSION or newer (desktop) not found. Run scripts/bootstrap.sh" >&2
    exit 1
fi

MAC_ARGS=()
while IFS= read -r line; do
    [[ -z $line ]] && continue
    MAC_ARGS+=("$line")
done < <(klamsy_mac_sdk_cmake_args || true)

# suite | what the test shows | test functions, any that only prepare it first
slow_tests=(
    "project-store|a project of 20 000 photos starts and copies a photo quickly|aBigProjectStartsAndCopiesQuickly"
    "project-switch|a strip of 1 000 photos is read from the database at once|eachProjectKeepsItsOwnBoxes aThousandPhotosAreOneStripReadFromTheDatabase"
)

# Windows finds Qt's DLLs on PATH
export PATH="$QT_DESKTOP/bin:$PATH"
export KLAMSY_SLOW_TESTS=1 QT_QPA_PLATFORM=offscreen QT_LOGGING_RULES="*.debug=false"

rows=()
failed=0
for entry in "${slow_tests[@]}"; do
    IFS='|' read -r suite shows functions <<<"$entry"
    build=$ROOT/build-test-$suite
    binary=tst_${suite//-/}

    echo "== $suite: $shows"
    result=FAIL
    took=-
    if cmake -S "$ROOT/tests/$suite" -B "$build" -DCMAKE_PREFIX_PATH="$QT_DESKTOP" \
            ${MAC_ARGS[@]+"${MAC_ARGS[@]}"} >/dev/null \
        && cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}" >/dev/null; then
        exe=$(find "$build" -maxdepth 3 -type f \( -name "$binary" -o -name "$binary.exe" \) | head -1)
        started=$SECONDS
        # shellcheck disable=SC2086 # several function names
        if [[ -n $exe ]] && "$exe" -maxwarnings 0 $functions; then
            result=PASS
        fi
        took="$((SECONDS - started)) s"
    fi
    [[ $result == PASS ]] || failed=$((failed + 1))
    rows+=("$result|$took|$suite|$shows")
done

echo "========================================"
for row in "${rows[@]}"; do
    IFS='|' read -r result took suite shows <<<"$row"
    printf '%-4s  %6s  %-15s %s\n' "$result" "$took" "$suite" "$shows"
done
echo "Slow tests: ${#rows[@]}, failed: $failed"
[[ $failed -eq 0 ]]
