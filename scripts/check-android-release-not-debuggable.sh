#!/usr/bin/env bash
# Fail when a release Android package is marked debuggable (aapt badging or manifest).
# Usage: scripts/check-android-release-not-debuggable.sh <apk-or-AndroidManifest.xml>
set -euo pipefail
TARGET=${1:?path to APK or AndroidManifest.xml}
if [[ ! -f $TARGET ]]; then
    echo "not found: $TARGET"
    exit 1
fi

is_debuggable=0
case $TARGET in
    *.apk)
        AAPT=${AAPT:-}
        if [[ -z $AAPT ]]; then
            shopt -s nullglob
            candidates=(/opt/homebrew/share/android-commandlinetools/build-tools/*/aapt)
            if [[ -n ${ANDROID_HOME:-} ]]; then
                candidates+=("$ANDROID_HOME"/build-tools/*/aapt)
            fi
            if [[ -n ${HOME:-} ]]; then
                candidates+=("$HOME"/Library/Android/sdk/build-tools/*/aapt)
            fi
            shopt -u nullglob
            for c in "${candidates[@]+"${candidates[@]}"}"; do
                if [[ -x $c ]]; then
                    AAPT=$c
                    break
                fi
            done
        fi
        if [[ -z ${AAPT:-} || ! -x $AAPT ]]; then
            echo "aapt not found (set AAPT or install Android build-tools)"
            exit 1
        fi
        if ! badging=$("$AAPT" dump badging "$TARGET" 2>&1); then
            echo "FAIL: aapt could not read $TARGET"
            exit 1
        fi
        # aapt prints "application-debuggable" only when the manifest sets debuggable="true"
        if printf '%s\n' "$badging" | grep -q "application-debuggable"; then
            is_debuggable=1
        fi
        ;;
    *)
        if grep -Eq 'android:debuggable[[:space:]]*=[[:space:]]*"true"' "$TARGET"; then
            is_debuggable=1
        fi
        ;;
esac

if (( is_debuggable )); then
    echo "FAIL: release package is debuggable: $TARGET"
    exit 1
fi
echo "OK: not debuggable: $TARGET"
