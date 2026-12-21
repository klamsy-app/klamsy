#!/usr/bin/env bash
# Configure and build Klamsy for desktop or Android.
#
# Usage:
#   scripts/build.sh desktop [--release] [--with-pack] [--no-pack]
#   scripts/build.sh android [--release] [--with-pack] [--no-pack]
#
# --with-pack  build the COCO demo model pack into the brand's packs/ first when the brand
#              has none (Python 3.10+, downloads about 350 MB). Without a pack the app
#              builds and runs, but recognition finds nothing; the script warns about it.
# --no-pack   configure with -DKLAMSY_BUILTIN_PACK=OFF: the brand's packs/ is ignored and
#              the app ships without a model (smaller binary; a pack can be installed
#              in the app later). Mutually exclusive with --with-pack.
#
# Env (optional; detected by scripts/lib/toolchain.sh when unset):
#   QT_ROOT, CMAKE_PREFIX_PATH, QT_HOST_PATH, QT_ANDROID_PATH
#   ANDROID_SDK_ROOT, ANDROID_NDK, ANDROID_OPENSSL_DIR, JAVA_HOME
#   BRAND_DIR   default brand/klamsy
#
# Output dirs: build-desktop / build-android for the default brand (see
# CMakePresets.json); build-<brand>-desktop / build-<brand>-android for another
# BRAND_DIR, since one build directory keeps the brand it was configured with.
# Android prints the APK path when finished. Release APKs are unsigned; see
# scripts/make-release.sh for a signed release candidate (maintainer tree).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

TARGET=""
RELEASE=0
WITH_PACK=0
NO_PACK=0
while [[ $# -gt 0 ]]; do
    case $1 in
        desktop|android)
            TARGET=$1
            shift
            ;;
        --release)
            RELEASE=1
            shift
            ;;
        --with-pack)
            WITH_PACK=1
            shift
            ;;
        --no-pack)
            NO_PACK=1
            shift
            ;;
        -h|--help)
            sed -n '2,24p' "$0"
            exit 0
            ;;
        *)
            echo "unknown argument: $1" >&2
            echo "usage: scripts/build.sh desktop|android [--release] [--with-pack] [--no-pack]" >&2
            exit 2
            ;;
    esac
done

if [[ -z $TARGET ]]; then
    echo "usage: scripts/build.sh desktop|android [--release] [--with-pack] [--no-pack]" >&2
    exit 2
fi

if [[ $WITH_PACK -eq 1 && $NO_PACK -eq 1 ]]; then
    echo "error: --with-pack and --no-pack are mutually exclusive" >&2
    exit 2
fi

# --no-pack passes -DKLAMSY_BUILTIN_PACK=OFF; cmake --preset cannot take -D, so the
# preset path is bypassed below.
PACK_ARGS=()
if [[ $NO_PACK -eq 1 ]]; then
    PACK_ARGS=(-DKLAMSY_BUILTIN_PACK=OFF)
fi

klamsy_export_toolchain_env
export BRAND_DIR=${BRAND_DIR:-brand/klamsy}

BUILD_TYPE=Debug
PRESET_SUFFIX=""
if [[ $RELEASE -eq 1 ]]; then
    BUILD_TYPE=Release
    PRESET_SUFFIX=-release
fi

die() { echo "error: $*" >&2; exit 1; }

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

MAC_ARGS=()
while IFS= read -r line; do
    [[ -z $line ]] && continue
    MAC_ARGS+=("$line")
done < <(klamsy_mac_sdk_cmake_args || true)

# Model pack: the build packages the brand's packs/ folder only when it has manifest.json.
# Runs after the toolchain checks so a missing Qt or SDK is reported before the download.
PACK_ADDED=0
ensure_pack() {
    klamsy_brand_has_pack "$BRAND_DIR" && return 0
    if [[ $WITH_PACK -eq 1 ]]; then
        klamsy_make_coco_pack "$BRAND_DIR" || die "could not build the model pack"
        PACK_ADDED=1
    else
        klamsy_print_no_pack_warning "$BRAND_DIR"
    fi
}

# The presets write to build-desktop / build-android, which belong to the default brand
BRAND_NAME=$(basename "$BRAND_DIR")
DIR_PREFIX=build
if [[ $BRAND_NAME != klamsy ]]; then
    DIR_PREFIX=build-$BRAND_NAME
fi

use_presets=0
if [[ -f $ROOT/CMakePresets.json && $DIR_PREFIX == build && $NO_PACK -eq 0 ]] \
        && command -v ninja >/dev/null 2>&1 \
        && klamsy_cmake_at_least "$KLAMSY_CMAKE_PRESETS_MIN_VERSION"; then
    use_presets=1
fi

# A build directory configured for another brand cannot be reused (cmake/Brand.cmake)
check_build_dir_brand() {
    local cache=$1/CMakeCache.txt cached
    [[ -f $cache ]] || return 0
    cached=$(sed -n 's/^BRAND_DIR:[A-Z]*=//p' "$cache" | head -1)
    [[ -z $cached ]] && return 0
    if [[ $(basename "$cached") != "$BRAND_NAME" ]]; then
        die "$1 was configured for $cached, not $BRAND_DIR. Delete it, or build this brand into its own directory."
    fi
}

if [[ $TARGET == desktop ]]; then
    BUILD_DIR=$ROOT/$DIR_PREFIX-desktop
    check_build_dir_brand "$BUILD_DIR"
    QT_DESKTOP=${CMAKE_PREFIX_PATH:-$(klamsy_detect_qt_desktop)}
    [[ -n $QT_DESKTOP ]] || die "Qt $KLAMSY_QT_DESKTOP_MIN_VERSION or newer (desktop) not found. Run scripts/bootstrap.sh"
    klamsy_is_qt_prefix "$QT_DESKTOP" || die "Not a Qt prefix: $QT_DESKTOP"
    export CMAKE_PREFIX_PATH=$QT_DESKTOP
    export QT_HOST_PATH=$QT_DESKTOP

    if [[ $NO_PACK -eq 0 ]]; then
        ensure_pack
    fi
    PRESET=desktop${PRESET_SUFFIX}
    echo "Configuring desktop → $BUILD_DIR (brand=$BRAND_DIR, $BUILD_TYPE)"
    echo "  CMAKE_PREFIX_PATH=$QT_DESKTOP (Qt $(klamsy_qt_prefix_version "$QT_DESKTOP"))"

    if [[ $use_presets -eq 1 ]]; then
        cmake -S "$ROOT" --preset "$PRESET" ${MAC_ARGS[@]+"${MAC_ARGS[@]}"}
    else
        GEN_ARGS=()
        if command -v ninja >/dev/null 2>&1; then
            GEN_ARGS=(-G Ninja)
        fi
        cmake -S "$ROOT" -B "$BUILD_DIR" \
            ${GEN_ARGS[@]+"${GEN_ARGS[@]}"} \
            -DCMAKE_PREFIX_PATH="$QT_DESKTOP" \
            -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
            -DBRAND_DIR="$BRAND_DIR" \
            ${PACK_ARGS[@]+"${PACK_ARGS[@]}"} \
            ${MAC_ARGS[@]+"${MAC_ARGS[@]}"}
    fi

    cmake --build "$BUILD_DIR" --parallel "$PARALLEL"

    echo
    echo "Desktop build OK."
    klamsy_brand_has_pack "$BRAND_DIR" || echo "  No model pack: recognition is off (see the warning above)."
    if [[ -x $BUILD_DIR/bin/klamsy ]]; then
        echo "  Run: $BUILD_DIR/bin/klamsy"
        if [[ $(klamsy_host_os) == macos ]]; then
            echo "  The camera needs an app bundle on macOS: scripts/package-macos.sh --build-dir $BUILD_DIR --keep-work"
        fi
    else
        echo "  Binaries: $BUILD_DIR/bin/"
    fi
    exit 0
fi

# --- android ---
BUILD_DIR=$ROOT/$DIR_PREFIX-android
check_build_dir_brand "$BUILD_DIR"
QT_ANDROID=${QT_ANDROID_PATH:-$(klamsy_detect_qt_android)}
# The host Qt of an Android build must be the same version as the Android Qt.
QT_HOST=$(klamsy_detect_qt_desktop exact)
SDK=${ANDROID_SDK_ROOT:-$(klamsy_default_android_sdk_root)}
NDK=${ANDROID_NDK:-$(klamsy_detect_ndk)}
OPENSSL=${ANDROID_OPENSSL_DIR:-$(klamsy_default_android_openssl_dir)}
JH=${JAVA_HOME:-$(klamsy_detect_java_home)}

[[ -n $QT_ANDROID ]] || die "Qt Android $KLAMSY_QT_VERSION not found. Run scripts/bootstrap.sh"
[[ -n $QT_HOST ]] || die "Qt host (desktop) $KLAMSY_QT_VERSION not found; an Android build needs the same desktop Qt as its Android Qt. Run scripts/bootstrap.sh --android"
[[ -n $NDK ]] || die "Android NDK $KLAMSY_ANDROID_NDK not found. Run scripts/bootstrap.sh"
[[ -d $SDK ]] || die "ANDROID_SDK_ROOT not found: $SDK"
[[ -f $OPENSSL/CMakeLists.txt ]] || die "android_openssl not found at $OPENSSL (clone KDAB/android_openssl)"
[[ -n $JH ]] || die "JDK $KLAMSY_JDK_MAJOR not found. Run scripts/bootstrap.sh"

export JAVA_HOME=$JH
export PATH=$JAVA_HOME/bin:$PATH
export ANDROID_SDK_ROOT=$SDK
export ANDROID_HOME=$SDK
export ANDROID_NDK=$NDK
export ANDROID_NDK_ROOT=$NDK
export QT_HOST_PATH=$QT_HOST
export QT_ANDROID_PATH=$QT_ANDROID
export ANDROID_OPENSSL_DIR=$OPENSSL

if [[ $NO_PACK -eq 0 ]]; then
    ensure_pack
fi

# Assets packaged before the pack existed would stay in the APK (packs/coco-demo/README.md).
if [[ $PACK_ADDED -eq 1 && -d $BUILD_DIR/android-build ]]; then
    echo "Removing $BUILD_DIR/android-build so the new pack is packaged"
    rm -rf -- "$BUILD_DIR/android-build"
fi

PRESET=android${PRESET_SUFFIX}
echo "Configuring android → $BUILD_DIR (brand=$BRAND_DIR, $BUILD_TYPE)"
echo "  QT_ANDROID_PATH=$QT_ANDROID"
echo "  QT_HOST_PATH=$QT_HOST"
echo "  ANDROID_SDK_ROOT=$SDK"
echo "  ANDROID_NDK=$NDK"
echo "  ANDROID_OPENSSL_DIR=$OPENSSL"
echo "  JAVA_HOME=$JAVA_HOME"

if [[ $use_presets -eq 1 ]]; then
    cmake -S "$ROOT" --preset "$PRESET"
else
    GEN_ARGS=()
    if command -v ninja >/dev/null 2>&1; then
        GEN_ARGS=(-G Ninja)
    fi
    cmake -S "$ROOT" -B "$BUILD_DIR" \
        ${GEN_ARGS[@]+"${GEN_ARGS[@]}"} \
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_PLATFORM=android-$KLAMSY_ANDROID_MIN_API \
        -DANDROID_ABI=arm64-v8a \
        -DANDROID_SDK_ROOT="$SDK" \
        -DCMAKE_PREFIX_PATH="$QT_ANDROID" \
        -DQT_HOST_PATH="$QT_HOST" \
        -DANDROID_OPENSSL_DIR="$OPENSSL" \
        -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH \
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
        -DBRAND_DIR="$BRAND_DIR" \
        ${PACK_ARGS[@]+"${PACK_ARGS[@]}"}
fi

cmake --build "$BUILD_DIR" --parallel "$PARALLEL"
cmake --build "$BUILD_DIR" --target apk --parallel "$PARALLEL"

if [[ $RELEASE -eq 1 ]]; then
    APK=$BUILD_DIR/android-build/build/outputs/apk/release/android-build-release-unsigned.apk
    echo
    echo "Android Release APK (unsigned):"
    echo "  $APK"
    echo "Sign / ship with scripts/make-release.sh (maintainer tree) or your own keystore."
else
    APK=$BUILD_DIR/android-build/build/outputs/apk/debug/android-build-debug.apk
    echo
    echo "Android Debug APK:"
    echo "  $APK"
    echo "Install: adb install -r \"$APK\""
fi

[[ -f $APK ]] || die "APK not found at $APK"
klamsy_brand_has_pack "$BRAND_DIR" || klamsy_print_no_pack_warning "$BRAND_DIR"
