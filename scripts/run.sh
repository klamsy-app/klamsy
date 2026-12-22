#!/usr/bin/env bash
# Run what scripts/setup-and-build.sh or scripts/build.sh built (macOS, Linux).
#
# Usage:
#   scripts/run.sh [desktop]   start the desktop app
#   scripts/run.sh android     install the newest APK on the connected phone and open it
#
# Env: BRAND_DIR (default brand/klamsy); ANDROID_SERIAL picks a phone when several are
#      connected. The app and its data are never uninstalled.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

die() { printf 'error: %s\n' "$*" >&2; exit 1; }

TARGET=desktop
case ${1:-} in
    ""|desktop) ;;
    android) TARGET=android ;;
    -h|--help) sed -n '2,9p' "$0"; exit 0 ;;
    *) echo "usage: scripts/run.sh [desktop|android]" >&2; exit 2 ;;
esac
[[ $# -le 1 ]] || { echo "usage: scripts/run.sh [desktop|android]" >&2; exit 2; }

BRAND_NAME=$(basename "${BRAND_DIR:-brand/klamsy}")
# The same folders as scripts/build.sh
DIR_PREFIX=build
[[ $BRAND_NAME == klamsy ]] || DIR_PREFIX=build-$BRAND_NAME

if [[ $TARGET == desktop ]]; then
    BUILD_DIR=$ROOT/$DIR_PREFIX-desktop
    name=""
    if [[ -f $BUILD_DIR/CMakeCache.txt ]]; then
        name=$(sed -n 's/^CMAKE_PROJECT_NAME:[A-Z]*=//p' "$BUILD_DIR/CMakeCache.txt")
    fi
    app=$BUILD_DIR/bin/$name
    [[ -n $name && -x $app ]] || die "no desktop build in $BUILD_DIR. Run scripts/setup-and-build.sh first."
    if [[ $(klamsy_host_os) == macos ]]; then
        echo "Note: started this way macOS gives the app no camera; see BUILDING.md, macOS."
    fi
    exec "$app"
fi

OUT=$ROOT/$DIR_PREFIX-android/android-build/build/outputs/apk
debug=$OUT/debug/android-build-debug.apk
signed=$OUT/release/$BRAND_NAME-signed.apk
unsigned=$OUT/release/android-build-release-unsigned.apk
apk=""
for candidate in "$debug" "$signed"; do
    if [[ -f $candidate && ( -z $apk || $candidate -nt $apk ) ]]; then
        apk=$candidate
    fi
done
if [[ -f $unsigned && ( -z $apk || $unsigned -nt $apk ) ]]; then
    die "the newest build is an unsigned release APK, a phone will not take it: $unsigned
Sign it (docs/android-release-apk.md) or run scripts/setup-and-build.sh android --debug."
fi
[[ -n $apk ]] || die "no APK in $OUT. Run scripts/setup-and-build.sh android first."

adb=$(command -v adb || true)
if [[ -z $adb ]]; then
    adb=$(klamsy_default_android_sdk_root)/platform-tools/adb
fi
[[ -x $adb ]] || die "adb not found. It is in the Android SDK under platform-tools."

# With ANDROID_SERIAL set, adb itself picks the phone
if [[ -z ${ANDROID_SERIAL:-} ]]; then
    count=$("$adb" devices | awk 'NR > 1 && $2 == "device"' | wc -l | tr -d ' ')
    [[ $count -gt 0 ]] || die "no phone found. Connect it, turn on USB debugging and allow this computer."
    [[ $count -eq 1 ]] || die "several devices are connected; set ANDROID_SERIAL to one from: adb devices"
fi

echo "Installing $apk"
if ! result=$("$adb" install -r "$apk" 2>&1); then
    printf '%s\n' "$result" >&2
    if [[ $result == *INSTALL_FAILED_UPDATE_INCOMPATIBLE* ]]; then
        cat >&2 <<'MESSAGE'

The phone has the app signed with another key (for example the official APK from
Releases). To install this build, uninstall that app yourself first. This erases
its data, so export what you need before.
MESSAGE
    fi
    exit 1
fi
printf '%s\n' "$result"

app_id=$(sed -n 's/.*"applicationId": *"\([^"]*\)".*/\1/p' "${apk%/*}/output-metadata.json" 2>/dev/null || true)
if [[ -n $app_id ]]; then
    "$adb" shell monkey -p "$app_id" -c android.intent.category.LAUNCHER 1 >/dev/null
    echo "Opened $app_id on the phone."
fi
