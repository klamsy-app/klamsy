#!/usr/bin/env bash
# Verify every JNI class used from C++ exists in the built APK (dexdump).
# Usage: scripts/check-jni-classes-in-apk.sh <apk> [java-package-path]
set -euo pipefail
APK=${1:?apk path}
PKG_PATH=${2:-org/klamsy/app}
if [[ ! -f $APK ]]; then
    echo "APK not found: $APK"
    exit 1
fi
DEXDUMP=${DEXDUMP:-}
if [[ -z $DEXDUMP ]]; then
    shopt -s nullglob
    candidates=(/opt/homebrew/share/android-commandlinetools/build-tools/*/dexdump)
    if [[ -n ${ANDROID_HOME:-} ]]; then
        candidates+=("$ANDROID_HOME"/build-tools/*/dexdump)
    fi
    if [[ -n ${HOME:-} ]]; then
        candidates+=("$HOME"/Library/Android/sdk/build-tools/*/dexdump)
    fi
    shopt -u nullglob
    for c in "${candidates[@]+"${candidates[@]}"}"; do
        if [[ -x $c ]]; then
            DEXDUMP=$c
            break
        fi
    done
fi
if [[ -z ${DEXDUMP:-} || ! -x $DEXDUMP ]]; then
    echo "dexdump not found (set DEXDUMP or install Android build-tools)"
    exit 1
fi
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
unzip -qq -o "$APK" 'classes*.dex' -d "$TMP"
missing=0
while IFS= read -r cls; do
    desc="L${cls};"
    if ! "$DEXDUMP" -f "$TMP"/classes*.dex 2>/dev/null | grep -F "$desc" >/dev/null; then
        echo "MISSING in APK: $cls"
        missing=1
    else
        echo "OK: $cls"
    fi
done <<EOF
$PKG_PATH/FileUtils
$PKG_PATH/FileUtils\$UriConverter
$PKG_PATH/ImageSaver
$PKG_PATH/CameraHelper
$PKG_PATH/InternetConnectionChecker
EOF
if (( missing )); then
    exit 1
fi
echo "All JNI classes present in $APK"
