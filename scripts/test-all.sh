#!/usr/bin/env bash
# Build and run every desktop unit-test suite under tests/* (except visual).
# Prints a results table. Exit 0 only when every suite passes.
#
# Usage: scripts/test-all.sh
#
# Visual goldens: scripts/visual-test.sh build-test-visual
# Never regenerate goldens unless a human decides (pass --update only then).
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

PARALLEL=${CMAKE_BUILD_PARALLEL_LEVEL:-}
if [[ -z $PARALLEL ]]; then
    if command -v sysctl >/dev/null 2>&1; then
        PARALLEL=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
    elif command -v nproc >/dev/null 2>&1; then
        PARALLEL=$(nproc)
    else
        PARALLEL=4
    fi
fi

# suite_dir -> binary name (must match add_executable in each CMakeLists.txt)
suites=(
    annotation-export:tst_annotationexport
    project-store:tst_projectstore
    project-switch:tst_projectswitch
    example-memory:tst_examplememory
    fingerprint-model:tst_fingerprintmodel
    upload-destination:tst_uploaddestination
    cloud-wizard:tst_cloudwizard
    pack-library:tst_packlibrary
    pack-manager:tst_packmanager
    cloud-model:tst_cloudmodel
    detector-config:tst_detectorconfig
    ui-layout:tst_uilayout
    app-features:tst_appfeatures
    camera-resolution:tst_cameraresolution
    catalog-names:tst_catalognames
)

pass=0
fail=0
declare -a rows=()

echo "Qt prefix: $QT_DESKTOP"
echo

"$ROOT/scripts/check-qml-names.sh"
# Every QML string of the built brand has a finished translation.
brand_dir=${BRAND_DIR:-brand/klamsy}
[[ $brand_dir = /* ]] || brand_dir="$ROOT/$brand_dir"
python3 "$ROOT/scripts/check-translations.py" "$brand_dir"/translations/*.ts
echo

for entry in "${suites[@]}"; do
    name=${entry%%:*}
    bin=${entry##*:}
    src=$ROOT/tests/$name
    build=$ROOT/build-test-$name
    if [[ ! -d $src ]]; then
        rows+=("$name|$build|$bin|SKIP|no tests/$name")
        continue
    fi

    echo "== $name"
    set +e
    # Prefer Ninja for a fresh dir; keep the generator an existing cache already uses.
    GEN_ARGS=()
    if [[ ! -f $build/CMakeCache.txt ]] && command -v ninja >/dev/null 2>&1; then
        GEN_ARGS=(-G Ninja)
    fi
    cmake -S "$src" -B "$build" \
        ${GEN_ARGS[@]+"${GEN_ARGS[@]}"} \
        -DCMAKE_PREFIX_PATH="$QT_DESKTOP" \
        ${MAC_ARGS[@]+"${MAC_ARGS[@]}"}
    cfg_rc=$?
    if [[ $cfg_rc -ne 0 ]]; then
        rows+=("$name|$build|$bin|FAIL|cmake configure")
        fail=$((fail + 1))
        set -e
        continue
    fi
    cmake --build "$build" --parallel "$PARALLEL"
    build_rc=$?
    if [[ $build_rc -ne 0 ]]; then
        rows+=("$name|$build|$bin|FAIL|build")
        fail=$((fail + 1))
        set -e
        continue
    fi
    # Binary is usually at build dir root for these suites.
    exe=$build/$bin
    if [[ ! -x $exe ]]; then
        exe=$(find "$build" -maxdepth 3 -type f -name "$bin" -perm -u+x 2>/dev/null | head -1 || true)
    fi
    if [[ -z ${exe:-} || ! -x $exe ]]; then
        rows+=("$name|$build|$bin|FAIL|binary missing")
        fail=$((fail + 1))
        set -e
        continue
    fi
    ctest --test-dir "$build" --output-on-failure
    test_rc=$?
    set -e
    if [[ $test_rc -eq 0 ]]; then
        rows+=("$name|$build|$bin|PASS|")
        pass=$((pass + 1))
    else
        rows+=("$name|$build|$bin|FAIL|ctest")
        fail=$((fail + 1))
    fi
    echo
done

# The app itself starts: its own main() and the real Main.qml, which no suite loads
echo "== app-start"
if "$ROOT/scripts/test-app-start.sh"; then
    rows+=("app-start|build-test-app-start|klamsy|PASS|")
    pass=$((pass + 1))
else
    rows+=("app-start|build-test-app-start|klamsy|FAIL|the app did not start")
    fail=$((fail + 1))
fi
echo

echo "========================================"
printf '%-22s %-28s %-24s %-6s %s\n' "SUITE" "BUILD_DIR" "BINARY" "RESULT" "NOTE"
printf '%-22s %-28s %-24s %-6s %s\n' "-----" "---------" "------" "------" "----"
for row in "${rows[@]}"; do
    IFS='|' read -r name build bin result note <<<"$row"
    printf '%-22s %-28s %-24s %-6s %s\n' "$name" "build-test-$name" "$bin" "$result" "$note"
done
echo "========================================"
echo "Passed: $pass  Failed: $fail"
echo "Visual suite (not run here): scripts/visual-test.sh build-test-visual"
echo "Do not regenerate goldens without a human decision."

if [[ $fail -ne 0 ]]; then
    exit 1
fi
exit 0
