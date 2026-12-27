#!/usr/bin/env bash
# Brand-layer configure / assemble checks. Runs in temp dirs; no network (never
# downloads ONNX Runtime — set ONNXRUNTIME_ROOT or reuse a local unpack).
# Optional Mac SDK flags: KLAMSY_MAC_SDK_FLAGS=1 (uses CMAKE_OSX_SYSROOT or MacOSX15.4.sdk).
# Usage: scripts/test-brand-config.sh
# Exit 0 only when every assertion passes.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

QT_PREFIX=${QT_PREFIX:-$HOME/Qt/6.12.1/macos}
# Prefer an explicit ONNXRUNTIME_ROOT; otherwise reuse a desktop build's unpack, or
# leave empty so CMake downloads NuGet the same way build-desktop does.
if [[ -z ${ONNXRUNTIME_ROOT:-} ]]; then
    for _ort_candidate in \
        "$ROOT/build-desktop/_deps/onnxruntime-osx-arm64-1.16.3" \
        "$ROOT/build-desktop-simple/_deps/onnxruntime-osx-arm64-1.16.3" \
        "$ROOT/build-desktop/_deps/onnxruntime-osx-x64-1.16.3"; do
        if [[ -f $_ort_candidate/include/onnxruntime_cxx_api.h ]]; then
            ONNXRUNTIME_ROOT=$_ort_candidate
            break
        fi
    done
fi
ONNXRUNTIME_ROOT=${ONNXRUNTIME_ROOT:-}

pass=0
fail=0
failures=()
skips=0

assert_ok() {
    local name=$1
    shift
    echo "== $name"
    set +e
    "$@"
    local rc=$?
    set -e
    if [[ $rc -eq 0 ]]; then
        echo "PASS: $name"
        pass=$((pass + 1))
    elif [[ $rc -eq 2 ]]; then
        # Soft skip already printed SKIP:; do not count as PASS.
        skips=$((skips + 1))
    else
        echo "FAIL: $name"
        fail=$((fail + 1))
        failures+=("$name")
    fi
}

# --- 1. Brand without packs ships no pack (assemble + desktop rule) ---
assert_no_pack() {
    local brand=$TMP/brand-nopack
    local android=$TMP/android-nopack
    local dest=$TMP/pkg-nopack
    mkdir -p "$brand/res/mipmap-mdpi" "$android/assets/pack" "$android/assets/packaged-extra" "$dest"
    echo 'set(BRAND_APP_NAME "NoPack")' >"$brand/brand.cmake"
    echo pack-should-not-leak >"$android/assets/pack/manifest.json"
    echo extra >"$android/assets/packaged-extra/keep.txt"
    echo '<?xml version="1.0"?><manifest package="org.example.nopack"/>' >"$TMP/manifest-nopack.xml"

    if [[ ! -f $ROOT/cmake/AssembleAndroidPackage.cmake ]]; then
        echo "AssembleAndroidPackage.cmake missing"
        return 1
    fi

    cmake \
        -DSOURCE_ANDROID_DIR="$android" \
        -DDEST_DIR="$dest" \
        -DMANIFEST_FILE="$TMP/manifest-nopack.xml" \
        -DBRAND_DIR="$brand" \
        -P "$ROOT/cmake/AssembleAndroidPackage.cmake"

    if [[ -e $dest/assets/pack ]]; then
        echo "expected no assets/pack, found:"
        find "$dest/assets/pack" -type f || true
        return 1
    fi
    if [[ ! -f $dest/assets/packaged-extra/keep.txt ]]; then
        echo "assets/packaged-extra was excluded (should be kept)"
        return 1
    fi

    # Desktop rule: KLAMSY_BUILTIN_PACK_DIR empty without brand packs/manifest.json
    if grep -q 'android/assets/pack/manifest.json' "$ROOT/CMakeLists.txt"; then
        echo "CMakeLists still falls back to android/assets/pack"
        return 1
    fi
    return 0
}

# --- Theme fonts of a brand kept outside the source tree ---
assert_brand_fonts_outside_tree() {
    if [[ ! -x $QT_PREFIX/bin/qmake ]]; then
        echo "SKIP: no Qt at $QT_PREFIX"
        if [[ -n ${CI:-}${GITHUB_ACTIONS:-}${GITLAB_CI:-} ]]; then
            return 1
        fi
        return 2
    fi

    local brand=$TMP/outside-brand b=$TMP/build-fonts log=$TMP/fonts-log.txt
    cp -R "$ROOT/brand/example-cats" "$brand"
    mkdir -p "$brand/own-fonts"
    cp "$ROOT/resources/fonts/nunito/Nunito-Variable.ttf" "$brand/own-fonts/Own.ttf"
    printf '{"font":{"family":"Nunito","files":["own-fonts/Own.ttf"]}}\n' >"$brand/theme.json"

    local cmake_onnx_args=()
    if [[ -n $ONNXRUNTIME_ROOT && -f $ONNXRUNTIME_ROOT/include/onnxruntime_cxx_api.h ]]; then
        cmake_onnx_args=(-DONNXRUNTIME_ROOT="$ONNXRUNTIME_ROOT")
    fi
    if ! cmake -S "$ROOT" -B "$b" -DBRAND_DIR="$brand" -DCMAKE_PREFIX_PATH="$QT_PREFIX" \
            ${cmake_onnx_args[@]+"${cmake_onnx_args[@]}"} >"$log" 2>&1; then
        tail -30 "$log"
        return 1
    fi
    if ! grep -rq 'alias="own-fonts/Own.ttf"' "$b" --include='*.qrc'; then
        echo "own-fonts/Own.ttf is not in the resources under that name"
        return 1
    fi
    return 0
}

# --- 2. Brand without cloud-config.json bundles no cloud endpoints ---
assert_no_cloud_fallback() {
    # Must not fall back to in-tree config/cloud-config.json
    if grep -E 'EXISTS "\$\{CMAKE_(CURRENT_)?SOURCE_DIR\}/config/cloud-config\.json"' \
            "$ROOT/CMakeLists.txt"; then
        echo "CMakeLists still falls back to in-tree config/cloud-config.json"
        return 1
    fi

    # example-cats has no cloud-config; configure status must say offline (needs Qt).
    if [[ ! -x $QT_PREFIX/bin/qmake ]]; then
        echo "SKIP: no Qt at $QT_PREFIX (cannot configure example-cats for cloud check)"
        # Soft skip locally (rc 2 → not PASS); CI must fail.
        if [[ -n ${CI:-}${GITHUB_ACTIONS:-}${GITLAB_CI:-} ]]; then
            return 1
        fi
        return 2
    fi

    local b=$TMP/build-nocloud
    mkdir -p "$b"
    local log=$TMP/nocloud-log.txt
    local cmake_onnx_args=()
    if [[ -n $ONNXRUNTIME_ROOT && -f $ONNXRUNTIME_ROOT/include/onnxruntime_cxx_api.h ]]; then
        cmake_onnx_args=(-DONNXRUNTIME_ROOT="$ONNXRUNTIME_ROOT")
    else
        # No network: do not let OnnxRuntimeDesktop.cmake download NuGet.
        echo "SKIP: no local ONNX Runtime (set ONNXRUNTIME_ROOT or unpack under build-desktop/_deps)"
        if [[ -n ${CI:-}${GITHUB_ACTIONS:-}${GITLAB_CI:-} ]]; then
            return 1
        fi
        return 2
    fi
    # Optional Mac SDK flags only when an env var asks (missing C++ headers on CLT-only installs).
    local SDK_FLAGS=()
    if [[ -n ${KLAMSY_MAC_SDK_FLAGS:-} && $(uname -s) == Darwin ]]; then
        local sdk=${CMAKE_OSX_SYSROOT:-/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk}
        if [[ -d $sdk ]]; then
            SDK_FLAGS=(-DCMAKE_OSX_SYSROOT="$sdk"
                -DCMAKE_CXX_FLAGS="-nostdinc++ -isystem $sdk/usr/include/c++/v1")
        fi
    fi
    if ! cmake -S "$ROOT" -B "$b" \
            -DCMAKE_PREFIX_PATH="$QT_PREFIX" \
            "${cmake_onnx_args[@]+"${cmake_onnx_args[@]}"}" \
            "${SDK_FLAGS[@]+"${SDK_FLAGS[@]}"}" \
            -DBRAND_DIR=brand/example-cats \
            >"$log" 2>&1; then
        echo "cmake configure failed:"
        tail -40 "$log"
        return 1
    fi
    if ! grep -q 'Cloud backend: no cloud-config.json' "$log"; then
        echo "expected offline cloud message in configure log"
        grep -i cloud "$log" || true
        return 1
    fi
    if grep -q 'is bundled' "$log"; then
        echo "cloud config was bundled for a brand without cloud-config.json"
        return 1
    fi
    return 0
}

# --- 3. Relative BRAND_DIR from inside the build dir resolves against the source dir ---
assert_relative_brand_dir() {
    if [[ ! -f $ROOT/cmake/Brand.cmake ]]; then
        echo "cmake/Brand.cmake missing (relative resolve lives there)"
        return 1
    fi
    local src=$TMP/rel-src
    local build=$TMP/rel-build/nested
    mkdir -p "$src/brand/example-cats" "$src/cmake" "$build"
    cp "$ROOT/cmake/Brand.cmake" "$src/cmake/Brand.cmake"
    cat >"$src/brand/example-cats/brand.cmake" <<'EOF'
set(BRAND_APP_NAME "Example Cats")
set(BRAND_APPLICATION_ID "org.example.cats")
set(BRAND_GALLERY_FOLDER "ExampleCats")
set(BRAND_DATABASE_TAG "ExampleCats")
set(BRAND_SETTINGS_GROUP "ExampleCats")
set(BRAND_TARGET_NAME "examplecats")
set(BRAND_TRANSLATIONS_BASENAME "examplecats_translation_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Example Org")
set(BRAND_DEFAULT_PROFILE "full")
EOF
    # Minimal icons not required (desktop).
    cat >"$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(brand_resolve_probe LANGUAGES NONE)
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)
file(WRITE "${CMAKE_BINARY_DIR}/resolved.txt" "${BRAND_DIR}\n")
EOF
    # Configure from inside the build directory with a relative BRAND_DIR.
    (
        cd "$build"
        cmake -S "$src" -B . -DBRAND_DIR=brand/example-cats >/dev/null
    )
    local resolved
    resolved=$(cat "$build/resolved.txt")
    local expected
    expected=$(cd "$src/brand/example-cats" && pwd)
    if [[ $resolved != "$expected" ]]; then
        echo "resolved '$resolved' != expected '$expected'"
        return 1
    fi
    # CACHE STRING (not PATH)
    if ! grep -q 'CACHE STRING' "$ROOT/cmake/Brand.cmake"; then
        echo "BRAND_DIR is not CACHE STRING in Brand.cmake"
        return 1
    fi
    return 0
}

# --- 4. Switching brand in an existing build dir fails with the message ---
assert_brand_switch_refused() {
    if [[ ! -f $ROOT/cmake/Brand.cmake ]]; then
        echo "cmake/Brand.cmake missing"
        return 1
    fi
    if ! grep -q 'Use a fresh build directory to change brand' "$ROOT/cmake/Brand.cmake"; then
        echo "refuse-switch FATAL_ERROR message missing"
        return 1
    fi
    local src=$TMP/switch-src
    local build=$TMP/switch-build
    mkdir -p "$src/brand/a" "$src/brand/b" "$src/cmake" "$build"
    cp "$ROOT/cmake/Brand.cmake" "$src/cmake/Brand.cmake"
    for b in a b; do
        cat >"$src/brand/$b/brand.cmake" <<EOF
set(BRAND_APP_NAME "Brand $b")
set(BRAND_APPLICATION_ID "org.example.$b")
set(BRAND_GALLERY_FOLDER "G$b")
set(BRAND_DATABASE_TAG "D$b")
set(BRAND_SETTINGS_GROUP "S$b")
set(BRAND_TARGET_NAME "t$b")
set(BRAND_TRANSLATIONS_BASENAME "t_${b}_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Org")
set(BRAND_DEFAULT_PROFILE "full")
EOF
    done
    cat >"$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(brand_switch_probe LANGUAGES NONE)
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)
EOF
    cmake -S "$src" -B "$build" -DBRAND_DIR=brand/a >/dev/null
    local log=$TMP/switch-log.txt
    if cmake -S "$src" -B "$build" -DBRAND_DIR=brand/b >"$log" 2>&1; then
        echo "brand switch was allowed; expected FATAL_ERROR"
        cat "$log"
        return 1
    fi
    if ! grep -q "Use a fresh build directory to change brand" "$log"; then
        echo "missing refuse message in log:"
        cat "$log"
        return 1
    fi
    # After a refused switch, a plain reconfigure (same brand, no -DBRAND_DIR=) must succeed:
    # the refused value must not stick in the cache.
    local reconf=$TMP/switch-reconf.txt
    if ! cmake -S "$src" -B "$build" >"$reconf" 2>&1; then
        echo "plain reconfigure after refused switch failed:"
        cat "$reconf"
        return 1
    fi
    return 0
}

# --- 5. Ninja: BYPRODUCTS + DEPFILE consumer see an android/ edit after one build ---
assert_ninja_assemble_updates() {
    if [[ ! -f $ROOT/cmake/AssembleAndroidPackage.cmake ]]; then
        echo "AssembleAndroidPackage.cmake missing"
        return 1
    fi
    # Stamped custom_command + BYPRODUCTS of copied files must be how the app wires assemble.
    if ! grep -q 'add_custom_command' "$ROOT/CMakeLists.txt"; then
        echo "CMakeLists.txt has no add_custom_command for assemble"
        return 1
    fi
    if ! grep -E '^[[:space:]]*BYPRODUCTS \$\{KLAMSY_ANDROID_PACKAGE_OUTPUTS\}' \
            "$ROOT/CMakeLists.txt"; then
        echo "assemble custom_command is missing BYPRODUCTS \${KLAMSY_ANDROID_PACKAGE_OUTPUTS} in CMakeLists.txt"
        return 1
    fi
    if grep -q 'file(REMOVE_RECURSE "${DEST_DIR}")' "$ROOT/cmake/AssembleAndroidPackage.cmake" \
        || grep -q 'file(REMOVE_RECURSE "\${DEST_DIR}")' "$ROOT/cmake/AssembleAndroidPackage.cmake"; then
        echo "AssembleAndroidPackage still deletes DEST_DIR on every run"
        return 1
    fi

    write_ninja_probe() {
        local proj=$1
        local with_byproducts=$2
        local android=$proj/android
        local brand=$proj/brand
        local build=$proj/build
        mkdir -p "$android/res" "$brand" "$build"
        echo 'v1' >"$android/res/marker.txt"
        echo '<?xml version="1.0"?><manifest package="org.example.n"/>' >"$proj/AndroidManifest.xml"
        local byproducts_line=
        if [[ $with_byproducts == 1 ]]; then
            byproducts_line='BYPRODUCTS ${OUTPUTS}'
        fi
        cat >"$proj/gen_consumer.cmake" <<'GEN'
# Copy the assembled marker and emit a depfile so Ninja restats it as an input.
file(READ "${MARKER}" _content)
file(WRITE "${CONSUMER}" "${_content}")
file(WRITE "${DEPFILE}" "${CONSUMER}: ${MARKER}\n")
GEN
        cat >"$proj/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.16)
project(assemble_ninja_probe LANGUAGES NONE)
set(SRC_ANDROID "${android}")
set(DEST "${build}/android-package")
set(MANIFEST "${proj}/AndroidManifest.xml")
set(BRAND "${brand}")
set(SCRIPT "$ROOT/cmake/AssembleAndroidPackage.cmake")
set(CMD \${CMAKE_COMMAND}
    -DSOURCE_ANDROID_DIR=\${SRC_ANDROID}
    -DDEST_DIR=\${DEST}
    -DMANIFEST_FILE=\${MANIFEST}
    -DBRAND_DIR=\${BRAND}
    -P \${SCRIPT})
file(MAKE_DIRECTORY \${DEST})
execute_process(COMMAND \${CMD})
file(GLOB_RECURSE INPUTS CONFIGURE_DEPENDS "\${SRC_ANDROID}/*")
set(OUTPUTS "\${DEST}/res/marker.txt" "\${DEST}/AndroidManifest.xml")
add_custom_command(
    OUTPUT "\${DEST}/.assembled"
    COMMAND \${CMD}
    ${byproducts_line}
    DEPENDS \${INPUTS} \${MANIFEST} \${SCRIPT}
    COMMENT "assemble probe"
    VERBATIM)
add_custom_target(assemble_android_package DEPENDS "\${DEST}/.assembled")
# Downstream consumer depends on the assembled marker as a BYPRODUCT (via DEPENDS +
# DEPFILE), not on the stamp — so Ninja only restats it when assemble declares
# BYPRODUCTS.
set(MARKER "\${DEST}/res/marker.txt")
set(CONSUMER "\${CMAKE_BINARY_DIR}/consumer.txt")
set(DEPFILE "\${CMAKE_BINARY_DIR}/consumer.d")
add_custom_command(
    OUTPUT "\${CONSUMER}"
    COMMAND \${CMAKE_COMMAND}
        -DMARKER=\${MARKER}
        -DCONSUMER=\${CONSUMER}
        -DDEPFILE=\${DEPFILE}
        -P "${proj}/gen_consumer.cmake"
    DEPFILE "\${DEPFILE}"
    DEPENDS "\${MARKER}"
    COMMENT "consume assembled marker"
    VERBATIM)
add_custom_target(consume_marker DEPENDS "\${CONSUMER}")
EOF
    }

    # With BYPRODUCTS: after editing the source, ONE build of consume_marker must see v2.
    local proj=$TMP/ninja-proj
    write_ninja_probe "$proj" 1
    local build=$proj/build
    cmake -S "$proj" -B "$build" -G Ninja >/dev/null
    cmake --build "$build" --target consume_marker
    local got
    got=$(cat "$build/android-package/res/marker.txt")
    if [[ $got != v1 ]]; then
        echo "precondition: assembled marker is '$got', want v1"
        return 1
    fi
    got=$(cat "$build/consumer.txt")
    if [[ $got != v1 ]]; then
        echo "precondition: consumer is '$got', want v1"
        return 1
    fi

    sleep 1
    echo 'v2' >"$proj/android/res/marker.txt"
    cmake --build "$build" --target consume_marker
    got=$(cat "$build/android-package/res/marker.txt")
    if [[ $got != v2 ]]; then
        echo "after one consume_marker build, dest still '$got' (want v2)"
        return 1
    fi
    got=$(cat "$build/consumer.txt")
    if [[ $got != v2 ]]; then
        echo "DEPFILE consumer still '$got' after one build (want v2)"
        return 1
    fi

    # Without BYPRODUCTS the DEPFILE consumer must NOT see v2 after one build.
    local proj_nb=$TMP/ninja-proj-nobyprod
    write_ninja_probe "$proj_nb" 0
    local build_nb=$proj_nb/build
    cmake -S "$proj_nb" -B "$build_nb" -G Ninja >/dev/null
    cmake --build "$build_nb" --target consume_marker
    sleep 1
    echo 'v2' >"$proj_nb/android/res/marker.txt"
    cmake --build "$build_nb" --target consume_marker
    got=$(cat "$build_nb/consumer.txt")
    if [[ $got == v2 ]]; then
        echo "without BYPRODUCTS, DEPFILE consumer unexpectedly saw v2 after one build"
        return 1
    fi
    if [[ $got != v1 ]]; then
        echo "without BYPRODUCTS, consumer is '$got' (want stale v1)"
        return 1
    fi
    return 0
}

# --- 6. Exclusion regex does not drop android/assets/packaged-extra ---
assert_exclusion_packaged_extra() {
    local brand=$TMP/brand-excl
    local android=$TMP/android-excl
    local dest=$TMP/pkg-excl
    mkdir -p "$brand" "$android/assets/pack" "$android/assets/packaged-extra" "$dest"
    echo leak >"$android/assets/pack/x.bin"
    echo keep >"$android/assets/packaged-extra/y.bin"
    echo '<?xml version="1.0"?><manifest package="org.example.e"/>' >"$TMP/manifest-excl.xml"

    if [[ ! -f $ROOT/cmake/AssembleAndroidPackage.cmake ]]; then
        echo "AssembleAndroidPackage.cmake missing"
        return 1
    fi
    # Structural: one shared exclusions file; anchored assets/pack/ (not substring REGEX).
    if [[ ! -f $ROOT/cmake/AndroidPackageExclusions.cmake ]]; then
        echo "cmake/AndroidPackageExclusions.cmake missing"
        return 1
    fi
    if ! grep -q 'AndroidPackageExclusions.cmake' "$ROOT/cmake/AssembleAndroidPackage.cmake"; then
        echo "AssembleAndroidPackage.cmake does not include AndroidPackageExclusions.cmake"
        return 1
    fi
    if ! grep -q 'AndroidPackageExclusions.cmake' "$ROOT/CMakeLists.txt"; then
        echo "CMakeLists.txt does not include AndroidPackageExclusions.cmake for BYPRODUCTS"
        return 1
    fi
    if grep -q 'REGEX "/assets/pack"' "$ROOT/cmake/AssembleAndroidPackage.cmake" \
            "$ROOT/cmake/AndroidPackageExclusions.cmake"; then
        echo "unanchored /assets/pack REGEX still present"
        return 1
    fi
    if ! grep -q 'assets/pack/' "$ROOT/cmake/AndroidPackageExclusions.cmake"; then
        echo "anchored assets/pack/ exclusion missing from AndroidPackageExclusions.cmake"
        return 1
    fi
    # packs/* BYPRODUCTS only when manifest.json exists
    if ! grep -A2 'packs/manifest.json' "$ROOT/CMakeLists.txt" | grep -q 'KLAMSY_BRAND_PACK'; then
        echo "CMakeLists.txt does not gate pack BYPRODUCTS on packs/manifest.json"
        return 1
    fi

    cmake \
        -DSOURCE_ANDROID_DIR="$android" \
        -DDEST_DIR="$dest" \
        -DMANIFEST_FILE="$TMP/manifest-excl.xml" \
        -DBRAND_DIR="$brand" \
        -P "$ROOT/cmake/AssembleAndroidPackage.cmake"

    if [[ -e $dest/assets/pack/x.bin ]]; then
        echo "assets/pack was not excluded"
        return 1
    fi
    if [[ ! -f $dest/assets/packaged-extra/y.bin ]]; then
        echo "assets/packaged-extra was incorrectly excluded"
        return 1
    fi
    return 0
}

# --- 7. BRAND_DEFAULT_PROFILE + empty BRAND_PROFILE_OVERRIDE; legacy BRAND_PROFILE ignored ---
assert_brand_profile_resolution() {
    if [[ ! -f $ROOT/cmake/Brand.cmake ]]; then
        echo "cmake/Brand.cmake missing"
        return 1
    fi
    if ! grep -q 'BRAND_PROFILE_OVERRIDE' "$ROOT/cmake/Brand.cmake"; then
        echo "Brand.cmake does not define BRAND_PROFILE_OVERRIDE"
        return 1
    fi
    if ! grep -q 'BRAND_DEFAULT_PROFILE' "$ROOT/cmake/Brand.cmake"; then
        echo "Brand.cmake does not resolve BRAND_DEFAULT_PROFILE"
        return 1
    fi
    local src=$TMP/profile-src
    local build=$TMP/profile-build
    mkdir -p "$src/brand/t" "$src/cmake" "$build"
    cp "$ROOT/cmake/Brand.cmake" "$src/cmake/Brand.cmake"
    cat >"$src/brand/t/brand.cmake" <<'EOF'
set(BRAND_APP_NAME "T")
set(BRAND_APPLICATION_ID "org.example.t")
set(BRAND_GALLERY_FOLDER "T")
set(BRAND_DATABASE_TAG "T")
set(BRAND_SETTINGS_GROUP "T")
set(BRAND_TARGET_NAME "t")
set(BRAND_TRANSLATIONS_BASENAME "t_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Org")
set(BRAND_DEFAULT_PROFILE "simple")
EOF
    cat >"$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(brand_profile_probe LANGUAGES NONE)
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)
file(WRITE "${CMAKE_BINARY_DIR}/profile.txt" "${BRAND_PROFILE}\n")
EOF
    # Empty override → brand default (simple)
    cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t >/dev/null
    local got
    got=$(tr -d '\n' <"$build/profile.txt")
    if [[ $got != simple ]]; then
        echo "empty override: got '$got', want simple"
        return 1
    fi
    # Explicit override
    cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t -DBRAND_PROFILE_OVERRIDE=full >/dev/null
    got=$(tr -d '\n' <"$build/profile.txt")
    if [[ $got != full ]]; then
        echo "override full: got '$got', want full"
        return 1
    fi
    # -DBRAND_PROFILE_OVERRIDE= resets to brand default
    cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t -DBRAND_PROFILE_OVERRIDE= >/dev/null
    got=$(tr -d '\n' <"$build/profile.txt")
    if [[ $got != simple ]]; then
        echo "reset empty: got '$got', want simple"
        return 1
    fi
    # -DBRAND_PROFILE=full migrates into BRAND_PROFILE_OVERRIDE when override is empty.
    rm -rf "$build"
    mkdir -p "$build"
    cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t -DBRAND_PROFILE=full \
        >"$TMP/profile-legacy.txt" 2>&1
    got=$(tr -d '\n' <"$build/profile.txt")
    if [[ $got != full ]]; then
        echo "-DBRAND_PROFILE=full did not migrate into override: got '$got', want full"
        cat "$TMP/profile-legacy.txt"
        return 1
    fi
    if ! grep -q 'migrated to BRAND_PROFILE_OVERRIDE' "$TMP/profile-legacy.txt"; then
        echo "missing WARNING about migrating BRAND_PROFILE:"
        cat "$TMP/profile-legacy.txt"
        return 1
    fi
    if grep -q '^BRAND_PROFILE:' "$build/CMakeCache.txt"; then
        echo "BRAND_PROFILE cache entry was not removed after migration"
        grep '^BRAND_PROFILE' "$build/CMakeCache.txt" || true
        return 1
    fi
    # Cached BRAND_PROFILE with empty override migrates the same way.
    rm -rf "$build"
    mkdir -p "$build"
    cat >"$build/CMakeCache.txt" <<EOF
BRAND_PROFILE:STRING=full
EOF
    cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t >"$TMP/profile-legacy2.txt" 2>&1
    got=$(tr -d '\n' <"$build/profile.txt")
    if [[ $got != full ]]; then
        echo "cached BRAND_PROFILE did not migrate: got '$got', want full"
        cat "$TMP/profile-legacy2.txt"
        return 1
    fi
    if ! grep -q 'migrated to BRAND_PROFILE_OVERRIDE' "$TMP/profile-legacy2.txt"; then
        echo "missing WARNING about migrating cached BRAND_PROFILE:"
        cat "$TMP/profile-legacy2.txt"
        return 1
    fi
    # Missing BRAND_DEFAULT_PROFILE is a clear FATAL_ERROR naming brand.cmake
    cat >"$src/brand/t/brand.cmake" <<'EOF'
set(BRAND_APP_NAME "T")
set(BRAND_APPLICATION_ID "org.example.t")
set(BRAND_GALLERY_FOLDER "T")
set(BRAND_DATABASE_TAG "T")
set(BRAND_SETTINGS_GROUP "T")
set(BRAND_TARGET_NAME "t")
set(BRAND_TRANSLATIONS_BASENAME "t_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Org")
EOF
    rm -rf "$build"
    local log=$TMP/profile-missing.txt
    if cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t >"$log" 2>&1; then
        echo "missing BRAND_DEFAULT_PROFILE was allowed"
        return 1
    fi
    if ! grep -q 'BRAND_DEFAULT_PROFILE' "$log" || ! grep -q 'brand.cmake' "$log"; then
        echo "missing-default error does not name BRAND_DEFAULT_PROFILE / brand.cmake:"
        cat "$log"
        return 1
    fi
    return 0
}

# --- 8b. Case-only rename on a case-insensitive FS must not delete the assembled file ---
assert_case_only_rename_survives() {
    if [[ ! -f $ROOT/cmake/AssembleAndroidPackage.cmake ]]; then
        echo "AssembleAndroidPackage.cmake missing"
        return 1
    fi
    if ! grep -q 'klamsy_remove_case_collision' "$ROOT/cmake/AssembleAndroidPackage.cmake"; then
        echo "AssembleAndroidPackage.cmake missing klamsy_remove_case_collision"
        return 1
    fi

    local brand=$TMP/brand-case
    local android=$TMP/android-case
    local dest=$TMP/pkg-case
    mkdir -p "$brand" "$android/res" "$dest/res"
    echo '<?xml version="1.0"?><manifest package="org.example.case"/>' >"$TMP/manifest-case.xml"

    # Assemble once with lowercase, force the on-disk directory entry to Marker.txt,
    # then re-assemble: the exact new spelling marker.txt must be present.
    echo new >"$android/res/marker.txt"
    cmake \
        -DSOURCE_ANDROID_DIR="$android" \
        -DDEST_DIR="$dest" \
        -DMANIFEST_FILE="$TMP/manifest-case.xml" \
        -DBRAND_DIR="$brand" \
        -P "$ROOT/cmake/AssembleAndroidPackage.cmake"
    ( cd "$dest/res" && mv marker.txt Marker.txt )

    cmake \
        -DSOURCE_ANDROID_DIR="$android" \
        -DDEST_DIR="$dest" \
        -DMANIFEST_FILE="$TMP/manifest-case.xml" \
        -DBRAND_DIR="$brand" \
        -P "$ROOT/cmake/AssembleAndroidPackage.cmake"

    # Exact new spelling (not Marker.txt).
    local entry
    entry=$(ls "$dest/res" | grep -i '^marker\.txt$' || true)
    if [[ $entry != marker.txt ]]; then
        echo "expected exact spelling marker.txt, on disk: '$entry'"
        ls -la "$dest/res" || true
        return 1
    fi
    local got
    got=$(cat "$dest/res/marker.txt")
    if [[ $got != new ]]; then
        echo "assembled content is '$got', want new"
        return 1
    fi
    return 0
}

# --- 8. Android toolchain configure fails when brand has no launcher icons ---
assert_android_icons_required() {
    if [[ ! -f $ROOT/cmake/Brand.cmake ]]; then
        echo "cmake/Brand.cmake missing"
        return 1
    fi
    if ! grep -q 'klamsy_brand_require_android_icons' "$ROOT/cmake/Brand.cmake"; then
        echo "klamsy_brand_require_android_icons missing from Brand.cmake"
        return 1
    fi
    if ! grep -q 'klamsy_brand_require_android_icons' "$ROOT/CMakeLists.txt"; then
        echo "CMakeLists.txt does not call klamsy_brand_require_android_icons after project()"
        return 1
    fi

    local ndk_toolchain=
    if [[ -n ${ANDROID_NDK:-} && -f ${ANDROID_NDK}/build/cmake/android.toolchain.cmake ]]; then
        ndk_toolchain=${ANDROID_NDK}/build/cmake/android.toolchain.cmake
    elif [[ -f /opt/homebrew/share/android-commandlinetools/ndk/30.0.16248370/build/cmake/android.toolchain.cmake ]]; then
        ndk_toolchain=/opt/homebrew/share/android-commandlinetools/ndk/30.0.16248370/build/cmake/android.toolchain.cmake
    fi
    if [[ -z $ndk_toolchain ]]; then
        echo "SKIP: Android NDK toolchain not found (set ANDROID_NDK or install ndk/30.0.16248370)"
        # Soft skip locally (rc 2 → not PASS); CI must fail — same as the no-cloud check.
        if [[ -n ${CI:-}${GITHUB_ACTIONS:-}${GITLAB_CI:-} ]]; then
            return 1
        fi
        return 2
    fi

    local src=$TMP/android-icon-src
    local build=$TMP/android-icon-build
    mkdir -p "$src/brand/noicons" "$src/cmake" "$build"
    cp "$ROOT/cmake/Brand.cmake" "$src/cmake/Brand.cmake"
    cat >"$src/brand/noicons/brand.cmake" <<'EOF'
set(BRAND_APP_NAME "NoIcons")
set(BRAND_APPLICATION_ID "org.example.noicons")
set(BRAND_GALLERY_FOLDER "NoIcons")
set(BRAND_DATABASE_TAG "NoIcons")
set(BRAND_SETTINGS_GROUP "NoIcons")
set(BRAND_TARGET_NAME "noicons")
set(BRAND_TRANSLATIONS_BASENAME "noicons_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Org")
set(BRAND_DEFAULT_PROFILE "full")
EOF
    # No res/mipmap-*/ic_launcher.png — Android configure must FATAL_ERROR.
    cat >"$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)
project(${BRAND_TARGET_NAME} LANGUAGES NONE)
klamsy_brand_require_android_icons()
EOF
    local log=$TMP/android-icon-log.txt
    if cmake -S "$src" -B "$build" \
            -DCMAKE_TOOLCHAIN_FILE="$ndk_toolchain" \
            -DANDROID_PLATFORM=android-24 \
            -DANDROID_ABI=arm64-v8a \
            -DBRAND_DIR=brand/noicons \
            >"$log" 2>&1; then
        echo "Android configure of brand without icons was allowed; expected FATAL_ERROR"
        cat "$log"
        return 1
    fi
    if ! grep -q 'ic_launcher.png' "$log" || ! grep -qi 'missing\|required for Android' "$log"; then
        echo "missing launcher-icon FATAL_ERROR in log:"
        cat "$log"
        return 1
    fi
    return 0
}

# --- QT_ANDROID_*_SDK_VERSION must be set after project() (ANDROID is then defined) ---
assert_android_sdk_versions_after_project() {
    local cmake=$ROOT/CMakeLists.txt
    if ! awk '
        /^project\(/ { seen_project=1 }
        /set\(androidMinSdkVersion 28\)/ { min28=1 }
        /set\(androidTargetSdkVersion 36\)/ { tgt36=1 }
        /QT_ANDROID_MIN_SDK_VERSION/ {
            if (!seen_project) { early=1 }
            min_prop=1
        }
        /QT_ANDROID_TARGET_SDK_VERSION/ {
            if (!seen_project) { early=1 }
            tgt_prop=1
        }
        END { exit (seen_project && min28 && tgt36 && min_prop && tgt_prop && !early) ? 0 : 1 }
    ' "$cmake"; then
        echo "CMakeLists.txt must set androidMinSdkVersion 28 and androidTargetSdkVersion 36 after project()"
        return 1
    fi
    if ! grep -q 'set(androidMinSdkVersion 28)' "$cmake" \
            || ! grep -q 'set(androidTargetSdkVersion 36)' "$cmake"; then
        echo "CMakeLists.txt must set androidMinSdkVersion 28 and androidTargetSdkVersion 36"
        return 1
    fi
    return 0
}

# --- packs/ CONFIGURE_DEPENDS is registered even without manifest.json ---
assert_packs_configure_depends_without_manifest() {
    local cmake=$ROOT/CMakeLists.txt
    # KLAMSY_BRAND_PACK_INPUTS CONFIGURE_DEPENDS must not be nested inside the
    # packs/manifest.json EXISTS block (BYPRODUCTS stay inside that block).
    if ! grep -q 'KLAMSY_BRAND_PACK_INPUTS CONFIGURE_DEPENDS' "$cmake"; then
        echo "CMakeLists.txt missing KLAMSY_BRAND_PACK_INPUTS CONFIGURE_DEPENDS glob"
        return 1
    fi
    if awk '
        /if\(EXISTS "\$\{BRAND_DIR\}\/packs\/manifest\.json"\)/ { depth++ }
        depth && /KLAMSY_BRAND_PACK_INPUTS CONFIGURE_DEPENDS/ { nested=1 }
        depth && /^    endif\(\)/ { depth-- }
        END { exit nested+0 }
    ' "$cmake"; then
        :
    else
        echo "CMakeLists.txt still nests packs CONFIGURE_DEPENDS inside the manifest.json guard"
        return 1
    fi
    return 0
}

# --- Empty array expansions must be safe under macOS /bin/bash 3.2 + set -u ---
assert_empty_array_expansion_safe() {
    # macOS /bin/bash 3.2 aborts on "${arr[@]}" when arr is empty and set -u is on.
    if ! /bin/bash -c 'set -u; arr=(); printf "%s" "${arr[@]+"${arr[@]}"}"' >/dev/null; then
        echo "/bin/bash rejected the safe empty-array expansion form"
        return 1
    fi
    local script=$ROOT/scripts/test-brand-config.sh
    # Require the + guarded form for each array name (do not use `name` — assert_ok's local).
    local arr_name
    for arr_name in cmake_onnx_args SDK_FLAGS failures; do
        if ! grep -F "\${${arr_name}[@]+\"\${${arr_name}[@]}\"}" "$script" >/dev/null; then
            echo "test-brand-config.sh missing safe expansion for ${arr_name}"
            return 1
        fi
    done
    # Reject bare "${name[@]}" lines (no + guard on the same expansion).
    if awk '
        /"\$\{(cmake_onnx_args|SDK_FLAGS|failures)\[@\]\}"/ {
            if ($0 !~ /\[@\]\+"\$\{/) {
                print
                bad=1
            }
        }
        END { exit bad+0 }
    ' "$script"; then
        :
    else
        echo "test-brand-config.sh still expands empty arrays unsafely under set -u"
        return 1
    fi
    return 0
}


# --- Camera recheck must not require READ_MEDIA_IMAGES; gallery requests it separately ---
assert_camera_independent_of_media_permission() {
    if ! grep -q 'checkAndRequestPhotosPermission' "$ROOT/src/platform/permissionsmanager.h"; then
        echo "permissionsmanager.h missing checkAndRequestPhotosPermission"
        return 1
    fi
    local recheck
    recheck=$(awk '
        /^void PermissionsManager::recheckPermission/,/^}/ { print }
    ' "$ROOT/src/platform/permissionsmanager.cpp")
    if printf '%s\n' "$recheck" | grep -Eq 'readMediaImages|READ_MEDIA_IMAGES'; then
        echo "recheckPermission still requires READ_MEDIA_IMAGES:"
        printf '%s\n' "$recheck"
        return 1
    fi
    if ! grep -q 'checkAndRequestPhotosPermission' "$ROOT/Main.qml"; then
        echo "Main.qml does not request photos permission before opening the gallery"
        return 1
    fi
    if ! grep -q 'camera.start()' "$ROOT/qml/camera/CameraScreen.qml"; then
        echo "CameraScreen.qml never starts the camera after a permission recheck"
        return 1
    fi
    return 0
}


# --- JNI class paths come from BRAND_JAVA_PACKAGE_PATH (no org/klamsy/app literals) ---
assert_jni_paths_from_brand_define() {
    if ! grep -q '#define BRAND_JAVA_PACKAGE_PATH' "$ROOT/brand/brand.h.in"; then
        echo "brand/brand.h.in missing BRAND_JAVA_PACKAGE_PATH define"
        return 1
    fi
    if grep -n 'org/klamsy/app' "$ROOT/src/platform/javanativeutils.h"; then
        echo "javanativeutils.h still contains org/klamsy/app literals"
        return 1
    fi
    if ! grep -q 'BRAND_JAVA_PACKAGE_PATH' "$ROOT/src/platform/javanativeutils.h"; then
        echo "javanativeutils.h does not use BRAND_JAVA_PACKAGE_PATH"
        return 1
    fi
    return 0
}

assert_ok "brand without packs ships no pack" assert_no_pack
assert_ok "theme fonts resolve from a BRAND_DIR outside the tree" assert_brand_fonts_outside_tree
assert_ok "brand without cloud-config bundles no cloud endpoints" assert_no_cloud_fallback
assert_ok "relative BRAND_DIR resolves against source dir" assert_relative_brand_dir
assert_ok "switching brand in existing build dir fails" assert_brand_switch_refused
assert_ok "Ninja assemble updates package after android/ edit" assert_ninja_assemble_updates
assert_ok "exclusion keeps assets/packaged-extra" assert_exclusion_packaged_extra
assert_ok "BRAND_DEFAULT_PROFILE + BRAND_PROFILE_OVERRIDE" assert_brand_profile_resolution
assert_ok "case-only rename survives assemble cleanup" assert_case_only_rename_survives
assert_ok "Android configure requires brand launcher icons" assert_android_icons_required
assert_ok "camera recheck independent of media permission" assert_camera_independent_of_media_permission
assert_ok "empty array expansion safe under bash 3.2 set -u" assert_empty_array_expansion_safe
assert_ok "packs CONFIGURE_DEPENDS registered without manifest" assert_packs_configure_depends_without_manifest
assert_ok "Android SDK versions set after project()" assert_android_sdk_versions_after_project
assert_ok "JNI paths from BRAND_JAVA_PACKAGE_PATH" assert_jni_paths_from_brand_define

# --- Default brand is Klamsy ---
assert_default_brand_is_klamsy() {
    if [[ ! -f $ROOT/brand/klamsy/brand.cmake ]]; then
        echo "brand/klamsy/brand.cmake missing"
        return 1
    fi
    if ! grep -q 'set(_klamsy_brand_dir_request "brand/klamsy")' "$ROOT/cmake/Brand.cmake"; then
        echo "cmake/Brand.cmake does not default BRAND_DIR to brand/klamsy"
        return 1
    fi
    local src=$TMP/default-klamsy-src
    local build=$TMP/default-klamsy-build
    mkdir -p "$src/brand/klamsy" "$src/brand/other" "$src/cmake" "$build"
    cp "$ROOT/cmake/Brand.cmake" "$src/cmake/Brand.cmake"
    cp "$ROOT/brand/klamsy/brand.cmake" "$src/brand/klamsy/brand.cmake"
    # Stub second brand: default must still pick Klamsy when BRAND_DIR is unset.
    cat >"$src/brand/other/brand.cmake" <<'OTHER'
set(BRAND_APP_NAME "Other")
set(BRAND_APPLICATION_ID "org.example.other")
set(BRAND_GALLERY_FOLDER "Other")
set(BRAND_DATABASE_TAG "Other")
set(BRAND_SETTINGS_GROUP "Other")
set(BRAND_TARGET_NAME "other")
set(BRAND_TRANSLATIONS_BASENAME "other_translation_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Other")
set(BRAND_DEFAULT_PROFILE "full")
OTHER
    cat >"$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(brand_default_probe LANGUAGES NONE)
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)
file(WRITE "${CMAKE_BINARY_DIR}/app_id.txt" "${BRAND_APPLICATION_ID}\n")
file(WRITE "${CMAKE_BINARY_DIR}/app_name.txt" "${BRAND_APP_NAME}\n")
file(WRITE "${CMAKE_BINARY_DIR}/brand_h_probe.h.in" "@BRAND_APP_NAME@ @BRAND_APPLICATION_ID@")
configure_file("${CMAKE_BINARY_DIR}/brand_h_probe.h.in" "${CMAKE_BINARY_DIR}/brand_h_probe.h" @ONLY)
EOF
    if ! cmake -S "$src" -B "$build" >/dev/null 2>"$TMP/default-klamsy-err.txt"; then
        echo "default configure failed:"
        cat "$TMP/default-klamsy-err.txt"
        return 1
    fi
    local id name
    id=$(cat "$build/app_id.txt")
    name=$(cat "$build/app_name.txt")
    if [[ $id != org.klamsy.app ]]; then
        echo "default application id '$id' != org.klamsy.app"
        return 1
    fi
    if [[ $name != Klamsy ]]; then
        echo "default app name '$name' != Klamsy"
        return 1
    fi
    if ! grep -q 'Klamsy' "$build/brand_h_probe.h"; then
        echo "default brand.h probe missing Klamsy: $(cat "$build/brand_h_probe.h")"
        return 1
    fi
    if grep -q 'org.example.other' "$build/brand_h_probe.h"; then
        echo "default brand must not mention the stub other brand"
        return 1
    fi
    return 0
}

assert_ok "default brand is Klamsy (org.klamsy.app)" assert_default_brand_is_klamsy


# --- Release packaging must reject debuggable markers ---
assert_release_package_not_debuggable_check() {
    local script=$ROOT/scripts/check-android-release-not-debuggable.sh
    if [[ ! -x $script ]]; then
        echo "missing executable $script"
        return 1
    fi
    local bad=$TMP/debuggable-manifest.xml
    local good=$TMP/release-manifest.xml
    printf '%s\n' '<manifest><application android:debuggable="true"/></manifest>' >"$bad"
    printf '%s\n' '<manifest><application android:label="app"/></manifest>' >"$good"
    if "$script" "$bad" >/dev/null 2>&1; then
        echo "check must fail for android:debuggable=true"
        return 1
    fi
    if ! "$script" "$good" >/dev/null 2>&1; then
        echo "check must pass when debuggable is absent"
        return 1
    fi
    if ! grep -q 'Release' "$ROOT/BUILDING.md" \
            || ! grep -q 'check-android-release-not-debuggable' "$ROOT/BUILDING.md"; then
        echo "BUILDING.md must document Release field APKs and the not-debuggable check"
        return 1
    fi
    if ! grep -q 'debuggable false' "$ROOT/android/build.gradle"; then
        echo "android/build.gradle must set release debuggable false"
        return 1
    fi
    return 0
}
assert_ok "release package not-debuggable check" assert_release_package_not_debuggable_check

# --- 9. lupdate_marker.cpp QT_TRANSLATE_NOOP("Brand", …) must equal BRAND_APP_NAME ---
assert_lupdate_marker_matches_app_name() {
    if ! grep -q 'QT_TRANSLATE_NOOP' "$ROOT/CMakeLists.txt" \
            || ! grep -q 'CMAKE_CONFIGURE_DEPENDS' "$ROOT/CMakeLists.txt"; then
        echo "CMakeLists.txt must parse QT_TRANSLATE_NOOP and add the marker to CMAKE_CONFIGURE_DEPENDS"
        return 1
    fi
    # Extract the marker check from the real CMakeLists into a probe project.
    local src=$TMP/lupdate-src
    local build=$TMP/lupdate-build
    mkdir -p "$src/brand/t" "$src/cmake" "$src/brand" "$build"
    cp "$ROOT/cmake/Brand.cmake" "$src/cmake/Brand.cmake"
    cat >"$src/brand/t/brand.cmake" <<'EOF'
set(BRAND_APP_NAME "Brand")
set(BRAND_APPLICATION_ID "org.example.marker")
set(BRAND_GALLERY_FOLDER "Marker")
set(BRAND_DATABASE_TAG "Marker")
set(BRAND_SETTINGS_GROUP "Marker")
set(BRAND_TARGET_NAME "markerbrand")
set(BRAND_TRANSLATIONS_BASENAME "marker_ua")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "Org")
set(BRAND_DEFAULT_PROFILE "full")
EOF
    # Substring "Brand" appears as the context; the source string is wrong — must FATAL.
    cat >"$src/brand/t/lupdate_marker.cpp" <<'EOF'
#include <QtGlobal>
static const char *const brandAppNameForLupdate = QT_TRANSLATE_NOOP("Brand", "Wrong Name");
EOF
    # Copy the real marker validation block after Brand.cmake / project().
    cat >"$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)
project(${BRAND_TARGET_NAME} LANGUAGES NONE)
set(KLAMSY_LUPDATE_MARKER "${BRAND_DIR}/lupdate_marker.cpp")
if(NOT EXISTS "${KLAMSY_LUPDATE_MARKER}")
    message(FATAL_ERROR "missing lupdate_marker.cpp")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KLAMSY_LUPDATE_MARKER}")
file(READ "${KLAMSY_LUPDATE_MARKER}" _klamsy_lupdate_marker_txt)
set(_klamsy_lupdate_noop_re "QT_TRANSLATE_NOOP[ \t]*\\([ \t]*\"Brand\"[ \t]*,[ \t]*\"([^\"]*)\"[ \t]*\\)")
if(NOT _klamsy_lupdate_marker_txt MATCHES "${_klamsy_lupdate_noop_re}")
    message(FATAL_ERROR
        "Brand '${BRAND_DIR}' lupdate_marker.cpp must contain "
        "QT_TRANSLATE_NOOP(\"Brand\", \"${BRAND_APP_NAME}\")")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "${BRAND_APP_NAME}")
    message(FATAL_ERROR
        "Brand '${BRAND_DIR}' lupdate_marker.cpp QT_TRANSLATE_NOOP Brand string "
        "is '${CMAKE_MATCH_1}', expected BRAND_APP_NAME '${BRAND_APP_NAME}'")
endif()
EOF
    local log=$TMP/lupdate-log.txt
    if cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t >"$log" 2>&1; then
        echo "mismatched QT_TRANSLATE_NOOP Brand string was allowed (substring-only check?)"
        cat "$log"
        return 1
    fi
    if ! grep -q 'Wrong Name' "$log" || ! grep -q 'BRAND_APP_NAME' "$log"; then
        echo "missing QT_TRANSLATE_NOOP / BRAND_APP_NAME FATAL_ERROR in log:"
        cat "$log"
        return 1
    fi
    # Matching marker configures cleanly.
    cat >"$src/brand/t/lupdate_marker.cpp" <<'EOF'
#include <QtGlobal>
static const char *const brandAppNameForLupdate = QT_TRANSLATE_NOOP("Brand", "Brand");
EOF
    rm -rf "$build"
    if ! cmake -S "$src" -B "$build" -DBRAND_DIR=brand/t >"$log" 2>&1; then
        echo "matching lupdate_marker.cpp configure failed:"
        cat "$log"
        return 1
    fi
    return 0
}
assert_ok "lupdate_marker QT_TRANSLATE_NOOP matches BRAND_APP_NAME" assert_lupdate_marker_matches_app_name

# --- Brand theme.json: font family, mascot flag, and missing-theme fallback ---
assert_theme_json() {
    local path=$1 expect_family=$2 expect_mascot=$3
    python3 - "$path" "$expect_family" "$expect_mascot" <<'PY'
import json, sys
path, family, mascot = sys.argv[1], sys.argv[2], sys.argv[3] == "true"
with open(path, encoding="utf-8") as f:
    data = json.load(f)
got_family = data.get("font", {}).get("family")
got_mascot = data.get("mascot")
if got_family != family:
    print(f"{path}: font.family={got_family!r}, expected {family!r}")
    sys.exit(1)
if got_mascot is not mascot:
    print(f"{path}: mascot={got_mascot!r}, expected {mascot}")
    sys.exit(1)
PY
}

assert_klamsy_theme_nunito_mascot_on() {
    assert_theme_json "$ROOT/brand/klamsy/theme.json" Nunito true
    # Configure must package Nunito, not Inter.
    local build=$TMP/theme-klamsy
    mkdir -p "$build"
    local log=$TMP/theme-klamsy.log
    if ! cmake -S "$ROOT" -B "$build" \
            -DCMAKE_PREFIX_PATH="${QT_PREFIX}" \
            ${ONNXRUNTIME_ROOT:+-DONNXRUNTIME_ROOT="$ONNXRUNTIME_ROOT"} \
            -DBRAND_DIR=brand/klamsy >"$log" 2>&1; then
        echo "Klamsy theme configure failed:"
        tail -40 "$log"
        return 1
    fi
    if ! grep -q 'Brand fonts:.*fonts/nunito/Nunito-Variable.ttf' "$log"; then
        echo "Klamsy configure did not package Nunito:"
        grep -E 'Brand fonts|Brand theme' "$log" || true
        return 1
    fi
    if grep -qi 'Inter-Variable' "$log"; then
        echo "Klamsy configure must not package Inter"
        grep -i Inter "$log" || true
        return 1
    fi
    return 0
}

assert_missing_theme_falls_back_to_klamsy() {
    # A brand without theme.json must embed Klamsy's tokens.
    local brand=$TMP/brand-notheme
    local build=$TMP/build-notheme
    mkdir -p "$brand/res/mipmap-mdpi" "$build"
    cp "$ROOT/brand/example-cats/brand.cmake" "$brand/brand.cmake"
    cp "$ROOT/brand/example-cats/lupdate_marker.cpp" "$brand/lupdate_marker.cpp"
    # Launcher icons required only for Android; desktop configure still needs brand.cmake.
    local log=$TMP/notheme.log
    if ! cmake -S "$ROOT" -B "$build" \
            -DCMAKE_PREFIX_PATH="${QT_PREFIX}" \
            ${ONNXRUNTIME_ROOT:+-DONNXRUNTIME_ROOT="$ONNXRUNTIME_ROOT"} \
            -DBRAND_DIR="$brand" >"$log" 2>&1; then
        echo "missing-theme brand configure failed:"
        tail -40 "$log"
        return 1
    fi
    if ! grep -q 'no theme.json in BRAND_DIR, using Klamsy tokens' "$log"; then
        echo "missing theme.json did not fall back to Klamsy:"
        grep -E 'Brand theme|theme.json' "$log" || true
        return 1
    fi
    if ! grep -q "Brand theme: .*brand/klamsy/theme.json" "$log"; then
        echo "fallback theme path is not Klamsy's:"
        grep 'Brand theme:' "$log" || true
        return 1
    fi
    # Fallback still packages Klamsy Nunito (paths from Klamsy theme.json).
    if ! grep -q 'Brand fonts:.*fonts/nunito/Nunito-Variable.ttf' "$log"; then
        echo "missing-theme fallback did not package Nunito:"
        grep 'Brand fonts:' "$log" || true
        return 1
    fi
    return 0
}

assert_ok "Klamsy theme is Nunito + mascot on" assert_klamsy_theme_nunito_mascot_on
assert_ok "missing theme.json falls back to Klamsy" assert_missing_theme_falls_back_to_klamsy

# BRAND_UPLOAD_TARGETS: optional; an empty list and an unknown name stop the configure.
assert_upload_targets() {
    local src=$TMP/targets-src
    mkdir -p "$src"
    printf '%s\n' 'cmake_minimum_required(VERSION 3.18)' 'project(targets_probe LANGUAGES NONE)' \
        "set(BRAND_SOURCE_ROOT \"$ROOT\")" "include(\"$ROOT/cmake/Brand.cmake\")" \
        'file(WRITE "${CMAKE_BINARY_DIR}/targets.txt" "${BRAND_UPLOAD_TARGETS}")' >"$src/CMakeLists.txt"
    local name line expected
    while IFS='|' read -r name line expected; do
        mkdir -p "$TMP/targets-$name"
        { cat "$ROOT/brand/example-cats/brand.cmake"; echo "$line"; } >"$TMP/targets-$name/brand.cmake"
        local got=refused
        if cmake -S "$src" -B "$TMP/targets-$name/b" -DBRAND_DIR="$TMP/targets-$name" >/dev/null 2>&1; then
            got="ok:$(cat "$TMP/targets-$name/b/targets.txt")"
        fi
        if [[ $got != "$expected" ]]; then
            echo "$name: got '$got', expected '$expected'"
            return 1
        fi
    done <<'EOF'
unset||ok:
cloud|set(BRAND_UPLOAD_TARGETS gcp)|ok:gcp
two|set(BRAND_UPLOAD_TARGETS gcp http)|ok:gcp;http
empty|set(BRAND_UPLOAD_TARGETS "")|refused
no-value|set(BRAND_UPLOAD_TARGETS)|refused
unset-variable|set(BRAND_UPLOAD_TARGETS ${MISSPELLED})|refused
unknown|set(BRAND_UPLOAD_TARGETS gcp robflow)|refused
EOF
}
assert_ok "upload targets are checked" assert_upload_targets

# BRAND_CLOUD_PACKS: optional, ON or OFF; the value goes to brand.h.
assert_cloud_packs() {
    local src=$TMP/cloudpacks-src
    mkdir -p "$src"
    printf '%s\n' 'cmake_minimum_required(VERSION 3.18)' 'project(cloudpacks_probe LANGUAGES NONE)' \
        "set(BRAND_SOURCE_ROOT \"$ROOT\")" "include(\"$ROOT/cmake/Brand.cmake\")" \
        "configure_file(\"$ROOT/brand/brand.h.in\" brand.h @ONLY)" >"$src/CMakeLists.txt"
    local name line expected
    while IFS='|' read -r name line expected; do
        mkdir -p "$TMP/cloudpacks-$name"
        { cat "$ROOT/brand/example-cats/brand.cmake"; echo "$line"; } >"$TMP/cloudpacks-$name/brand.cmake"
        local got=refused
        if cmake -S "$src" -B "$TMP/cloudpacks-$name/b" -DBRAND_DIR="$TMP/cloudpacks-$name" >/dev/null 2>&1; then
            got=$(sed -n 's/.*cloudPacks() { return \(.*\); }/\1/p' "$TMP/cloudpacks-$name/b/brand.h")
        fi
        if [[ $got != "$expected" ]]; then
            echo "$name: got '$got', expected '$expected'"
            return 1
        fi
    done <<'EOF'
unset||true
on|set(BRAND_CLOUD_PACKS ON)|true
off|set(BRAND_CLOUD_PACKS OFF)|false
no-value|set(BRAND_CLOUD_PACKS)|refused
unset-variable|set(BRAND_CLOUD_PACKS ${MISSPELLED})|refused
other|set(BRAND_CLOUD_PACKS no)|refused
EOF
}
assert_ok "cloud packs can be turned off" assert_cloud_packs

assert_brand_version() {
    local src=$TMP/version-src
    mkdir -p "$src"
    printf '%s\n' 'cmake_minimum_required(VERSION 3.18)' "set(BRAND_SOURCE_ROOT \"$ROOT\")" \
        "include(\"$ROOT/cmake/Brand.cmake\")" 'project(version_probe VERSION 0.1.1 LANGUAGES NONE)' \
        "include(\"$ROOT/cmake/AppVersion.cmake\")" 'klamsy_app_version(version code)' \
        'file(WRITE "${CMAKE_BINARY_DIR}/version.txt" "${version} ${code}")' >"$src/CMakeLists.txt"
    local name line expected
    while IFS='|' read -r name line expected; do
        mkdir -p "$TMP/version-$name"
        { cat "$ROOT/brand/example-cats/brand.cmake"; echo "$line"; } >"$TMP/version-$name/brand.cmake"
        local got=refused
        if cmake -S "$src" -B "$TMP/version-$name/b" -DBRAND_DIR="$TMP/version-$name" >/dev/null 2>&1; then
            got=$(cat "$TMP/version-$name/b/version.txt")
        fi
        if [[ $got != "$expected" ]]; then
            echo "$name: got '$got', expected '$expected'"
            return 1
        fi
    done <<'EOF'
unset||0.1.1 101
own|set(BRAND_VERSION 1.4.0)|1.4.0 10400
largest|set(BRAND_VERSION 2.99.99)|2.99.99 29999
empty|set(BRAND_VERSION "")|refused
no-value|set(BRAND_VERSION)|refused
two-parts|set(BRAND_VERSION 1.4)|refused
too-big|set(BRAND_VERSION 1.100.0)|refused
leading-zero|set(BRAND_VERSION 1.08.0)|refused
suffix|set(BRAND_VERSION 1.4.0-beta)|refused
EOF
}
assert_ok "a brand can have its own version" assert_brand_version

# Optional per-brand extras under brand/*/tests/test-brand-config.sh (private brands).
for _brand_extra in "$ROOT"/brand/*/tests/test-brand-config.sh; do
    if [[ -f $_brand_extra ]]; then
        # shellcheck source=/dev/null
        source "$_brand_extra"
    fi
done

echo
echo "Passed: $pass  Failed: $fail  Skipped: $skips"
if (( fail > 0 )); then
    echo "Failures:"
    printf '  - %s\n' "${failures[@]+"${failures[@]}"}"
    exit 1
fi
exit 0
