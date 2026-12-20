#!/usr/bin/env bash
# Set up everything a Klamsy build needs and build it, with one command (macOS, Linux).
#
# Usage:
#   scripts/setup-and-build.sh desktop [--release] [--yes]
#   scripts/setup-and-build.sh android [--release] [--yes]
#
# Steps, stopping with a message at the first one that fails:
#   1. check the toolchain (scripts/bootstrap.sh);
#   2. show what is missing and where it would go, ask once, then install it
#      (scripts/bootstrap.sh --install) and build the COCO demo model pack if the brand has none;
#   3. build the app (scripts/build.sh) and print where the result is.
#
# --yes  install without asking (for scripts and CI).
# Env: the same as scripts/bootstrap.sh and scripts/build.sh (QT_ROOT, ANDROID_SDK_ROOT,
#      ANDROID_OPENSSL_DIR, BRAND_DIR, …). Set them first to install into other folders.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

TARGET=""
BUILD_ARGS=()
ASSUME_YES=0
while [[ $# -gt 0 ]]; do
    case $1 in
        desktop|android) TARGET=$1; shift ;;
        --release) BUILD_ARGS+=(--release); shift ;;
        --yes|-y) ASSUME_YES=1; shift ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *)
            echo "unknown argument: $1" >&2
            echo "usage: scripts/setup-and-build.sh desktop|android [--release] [--yes]" >&2
            exit 2
            ;;
    esac
done
if [[ -z $TARGET ]]; then
    echo "usage: scripts/setup-and-build.sh desktop|android [--release] [--yes]" >&2
    exit 2
fi

BRAND=${BRAND_DIR:-brand/klamsy}
STEPS=3

step() { printf '\n==> [%s/%s] %s\n' "$1" "$STEPS" "$2"; }
stop_at() {
    printf '\nStopped at step %s: %s\n' "$1" "$2" >&2
    [[ -n ${3:-} ]] && printf '%s\n' "$3" >&2
    exit 1
}

step 1 "Checking the toolchain for $TARGET"
toolchain_ok=1
"$ROOT/scripts/bootstrap.sh" "--$TARGET" || toolchain_ok=0
pack_ok=1
klamsy_brand_has_pack "$BRAND" || pack_ok=0

step 2 "Installing what is missing"
if [[ $toolchain_ok -eq 1 && $pack_ok -eq 1 ]]; then
    echo "Nothing to install."
else
    echo "This step would write to:"
    if [[ $toolchain_ok -eq 0 ]]; then
        echo "  Qt:                 $(klamsy_default_qt_root)   (QT_ROOT)"
        if [[ $TARGET == android ]]; then
            if [[ -n $(klamsy_find_android_sdk) ]]; then
                echo "  Android SDK, NDK:   $(klamsy_default_android_sdk_root)   (existing SDK; ANDROID_SDK_ROOT)"
            else
                echo "  Android SDK, NDK:   $(klamsy_default_android_sdk_root)   (new; none found; ANDROID_SDK_ROOT)"
            fi
            echo "  android_openssl:    $(klamsy_default_android_openssl_dir)   (ANDROID_OPENSSL_DIR)"
        fi
        echo "  System packages (CMake, Ninja, JDK) through brew or apt, when they are missing."
    fi
    if [[ $pack_ok -eq 0 ]]; then
        echo "  Model pack:         $(klamsy_brand_pack_dir "$BRAND")"
        echo "  Python venv:        $ROOT/.venv-coco   (large download: PyTorch and the model checkpoint)"
    fi
    echo "Only the items reported as missing above are installed. To use other folders, set the"
    echo "variables in brackets and run this script again."
    if [[ $ASSUME_YES -ne 1 ]]; then
        if [[ ! -t 0 ]]; then
            stop_at 2 "needs confirmation" "Run it in a terminal, or pass --yes to install without asking."
        fi
        read -r -p "Install these now? [y/N] " answer
        case $answer in
            y|Y|yes|YES) ;;
            *) stop_at 2 "nothing was installed" "Install the missing items by hand with the hints in step 1, then run this script again." ;;
        esac
    fi
    if [[ $toolchain_ok -eq 0 ]]; then
        "$ROOT/scripts/bootstrap.sh" --install "--$TARGET" \
            || stop_at 2 "the toolchain is still incomplete" "See the [MISS] lines above for what is left and how to install it."
    fi
    if ! klamsy_brand_has_pack "$BRAND"; then
        klamsy_make_coco_pack "$BRAND" \
            || stop_at 2 "the model pack could not be built" "See the Python output above; packs/coco-demo/README.md has the manual steps."
    fi
fi

step 3 "Building Klamsy ($TARGET)"
"$ROOT/scripts/build.sh" "$TARGET" ${BUILD_ARGS[@]+"${BUILD_ARGS[@]}"} \
    || stop_at 3 "the build failed" "See the compiler or CMake output above; BUILDING.md lists common fixes."

echo
echo "Done: Klamsy for $TARGET is built (the path is printed above)."
