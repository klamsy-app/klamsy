#!/usr/bin/env bash
# Set up everything a Klamsy build needs and build it, with one command (macOS, Linux).
#
# Usage:
#   scripts/setup-and-build.sh [desktop] [--release] [--yes]   (for this computer)
#   scripts/setup-and-build.sh android [--release|--debug] [--yes]
# Then: scripts/run.sh [desktop|android]
#
# Steps, stopping with a message at the first one that fails:
#   1. check the toolchain (scripts/bootstrap.sh);
#   2. show what is missing and where it would go, ask once, then install it
#      (scripts/bootstrap.sh --install) and build the COCO demo model pack if the brand has none;
#   3. build the app (scripts/build.sh) and print where the result is. Android: with a
#      signing key (KLAMSY_KEYSTORE, default ~/keys/klamsy-release.jks) the build is
#      Release, without one it is Debug, signed with the debug key (--release and
#      --debug override);
#   4. android only: zipalign + apksigner the release APK this run produced (the
#      password is asked interactively). No keystore, JDK or build-tools → the unsigned
#      APK stays and the script prints how to finish by hand.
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
WANT_DEBUG=0
WANT_RELEASE=0
while [[ $# -gt 0 ]]; do
    case $1 in
        desktop|android) TARGET=$1; shift ;;
        --release) WANT_RELEASE=1; shift ;;
        --debug) WANT_DEBUG=1; shift ;;
        --yes|-y) ASSUME_YES=1; shift ;;
        -h|--help) sed -n '2,23p' "$0"; exit 0 ;;
        *)
            echo "unknown argument: $1" >&2
            echo "usage: scripts/setup-and-build.sh [desktop|android] [--release|--debug] [--yes]" >&2
            exit 2
            ;;
    esac
done
if [[ -z $TARGET ]]; then
    if [[ $(klamsy_host_os) == windows ]]; then
        echo "On Windows use .\\scripts\\setup-and-build.ps1 from a VS Developer PowerShell." >&2
        exit 2
    fi
    TARGET=desktop
fi
if [[ $WANT_RELEASE -eq 1 && $WANT_DEBUG -eq 1 ]]; then
    echo "--release and --debug are mutually exclusive" >&2
    exit 2
fi
# Android without a choice: Release when there is a key for step 4 to sign it with, else Debug.
if [[ $TARGET == android && $WANT_DEBUG -eq 0 && $WANT_RELEASE -eq 0 ]]; then
    keystore=${KLAMSY_KEYSTORE:-$HOME/keys/klamsy-release.jks}
    if [[ -f $keystore ]]; then
        echo "Signing key found: $keystore. Building a Release APK."
        WANT_RELEASE=1
    elif [[ -n ${KLAMSY_KEYSTORE:-} ]]; then
        echo "KLAMSY_KEYSTORE points to a missing file: $KLAMSY_KEYSTORE" >&2
        exit 2
    else
        echo "No signing key at $keystore. Building a Debug APK."
    fi
fi
if [[ $WANT_RELEASE -eq 1 ]]; then
    BUILD_ARGS+=(--release)
fi

BRAND=${BRAND_DIR:-brand/klamsy}
STEPS=3
[[ $TARGET == android ]] && STEPS=4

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
build_log=$(mktemp "${TMPDIR:-/tmp}/klamsy-build.XXXXXX")
if ! "$ROOT/scripts/build.sh" "$TARGET" ${BUILD_ARGS[@]+"${BUILD_ARGS[@]}"} 2>&1 | tee "$build_log"; then
    rm -f "$build_log"
    stop_at 3 "the build failed" "See the compiler or CMake output above; BUILDING.md lists common fixes."
fi
# The exact APK this run produced, from build.sh's own output — never a stale file.
BUILT_APK=$(awk '/^Android (Release|Debug) APK/{getline; gsub(/^[[:space:]]+/,""); print; exit}' "$build_log")
rm -f "$build_log"

# Android only: zipalign + apksigner the release APK this run produced. Every skip
# path leaves the unsigned APK in place and prints the manual commands — signing is
# best-effort, the build itself already succeeded.
sign_android_apk() {
    local apk=$1 brand_name aligned signed bt sdk jh ks alias_args outdir jdk_major kt
    brand_name=$(basename "$BRAND")
    if [[ -z $apk || ! -f $apk ]]; then
        echo "warning: could not determine this run's APK; nothing signed." >&2
        return 0
    fi
    if [[ $apk != */release/* ]]; then
        echo "Debug APK, already signed with the debug key. Install it on a phone:"
        echo "  scripts/run.sh android"
        echo "It does not install over the official APK from Releases."
        return 0
    fi

    sdk=${ANDROID_SDK_ROOT:-}
    [[ -z $sdk ]] && sdk=$(klamsy_find_android_sdk 2>/dev/null || true)
    [[ -z $sdk ]] && sdk=$(klamsy_default_android_sdk_root)
    bt=$(find "$sdk/build-tools" -mindepth 1 -maxdepth 1 -type d \
        -exec basename {} \; 2>/dev/null | sort -t. -k1,1n -k2,2n -k3,3n | tail -1 || true)
    if [[ -z $bt ]]; then
        echo "No Android build-tools under $sdk — cannot zipalign/sign."
        echo "Install them: sdkmanager \"build-tools;36.0.0\""
        echo "Unsigned APK: $apk"
        return 0
    fi
    bt="$sdk/build-tools/$bt"

    # /usr/bin/java on macOS is a stub that exists even with no JDK installed —
    # command -v alone is not enough, the binary must actually run.
    if ! java -version >/dev/null 2>&1; then
        jh=""
        for jdk_major in "$KLAMSY_JDK_MAJOR" 17; do
            jh=$(klamsy_detect_java_home "$jdk_major")
            [[ -n $jh ]] && break
        done
        if [[ -n $jh ]]; then
            export JAVA_HOME=$jh
            export PATH=$JAVA_HOME/bin:$PATH
        fi
    fi
    if ! java -version >/dev/null 2>&1; then
        cat <<EOF
No Java found — cannot run apksigner (any JDK 17+ works for signing).
  macOS:  brew install openjdk@17
  Linux:  sudo apt install openjdk-17-jdk
Unsigned APK: $apk
EOF
        return 0
    fi

    ks=${KLAMSY_KEYSTORE:-$HOME/keys/klamsy-release.jks}
    if [[ ! -f $ks ]]; then
        kt=keytool
        [[ -n ${JAVA_HOME:-} && -x $JAVA_HOME/bin/keytool ]] && kt=$JAVA_HOME/bin/keytool
        cat <<EOF
No signing key at $ks — the APK cannot be installed on a phone as is:
  $apk

Two ways forward:
  1) Try it with the debug key: scripts/setup-and-build.sh android --debug
     (a debug APK, signed automatically — fine for testing)
  2) Create your own release key and run this script again:
     mkdir -p "$(dirname "$ks")" && $kt -genkeypair -v -keystore "$ks" -alias klamsy -keyalg RSA -keysize 2048 -validity 10000

Note: an APK signed with your own or the debug key will NOT install over the
official one from Releases — uninstall that one first (this erases the app's data).
Manual signing later: docs/android-release-apk.md
EOF
        return 0
    fi

    outdir=${apk%/*}
    aligned=$outdir/${brand_name}-aligned.apk
    signed=$outdir/${brand_name}-signed.apk
    if [[ ! -t 0 ]]; then
        cat <<EOF
Non-interactive shell: cannot ask for the keystore password. Sign by hand:
  "$bt/zipalign" -p -f 4 "$apk" "$aligned"
  "$bt/apksigner" sign --ks "$ks" --out "$signed" "$aligned"
EOF
        return 0
    fi

    alias_args=()
    [[ -n ${KLAMSY_KEY_ALIAS:-} ]] && alias_args=(--ks-key-alias "$KLAMSY_KEY_ALIAS")

    "$bt/zipalign" -p -f 4 "$apk" "$aligned" || return 1
    # apksigner asks for the keystore and key passwords interactively.
    "$bt/apksigner" sign --ks "$ks" ${alias_args[@]+"${alias_args[@]}"} \
        --out "$signed" "$aligned" || return 1
    "$bt/apksigner" verify --print-certs "$signed" | head -3 || true

    cat <<EOF

Signed APK: $signed
Install on a phone with USB debugging on:
  scripts/run.sh android
EOF
}

if [[ $TARGET == android ]]; then
    step 4 "Signing the APK"
    sign_android_apk "$BUILT_APK" \
        || stop_at 4 "signing failed" "The unsigned APK is still at the path above; see docs/android-release-apk.md."
fi

echo
echo "Done: Klamsy for $TARGET is built (the path is printed above)."
