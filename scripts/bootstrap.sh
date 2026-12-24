#!/usr/bin/env bash
# Check (and optionally install) dependencies for a Klamsy desktop + Android build.
#
# Usage:
#   scripts/bootstrap.sh            # report only; exit 1 if anything required is missing
#   scripts/bootstrap.sh --install  # install missing pieces into QT_ROOT / ANDROID_SDK_ROOT,
#                                   # and build the COCO demo model pack when the brand has none
#
# Env (optional):
#   QT_ROOT              default $HOME/Qt
#   ANDROID_SDK_ROOT     default: the first that exists of $HOME/Android/Sdk, /opt/android-sdk,
#                        /usr/lib/android-sdk, Homebrew commandlinetools; else $HOME/Android/Sdk
#   ANDROID_OPENSSL_DIR  default $HOME/android_openssl
#   BRAND_DIR            default brand/klamsy (its packs/ holds the model pack)
#   ANDROID_NDK / ANDROID_HOME / CMAKE_PREFIX_PATH / QT_HOST_PATH / QT_ANDROID_PATH / JAVA_HOME
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=lib/toolchain.sh
source "$ROOT/scripts/lib/toolchain.sh"

DO_INSTALL=0
SCOPE=all # all | desktop | android
while [[ $# -gt 0 ]]; do
    case $1 in
        --install) DO_INSTALL=1; shift ;;
        --desktop) SCOPE=desktop; shift ;;
        --android) SCOPE=android; shift ;;
        -h|--help)
            sed -n '2,15p' "$0"
            exit 0
            ;;
        *)
            echo "unknown argument: $1" >&2
            exit 2
            ;;
    esac
done

need_android=0
need_desktop=0
case $SCOPE in
    all) need_desktop=1; need_android=1 ;;
    desktop) need_desktop=1 ;;
    android) need_desktop=1; need_android=1 ;; # Android needs host Qt
esac

PASS=0
FAIL=0
WARN=0

ok() {
    printf '  [OK]   %s\n' "$1"
    PASS=$((PASS + 1))
}
bad() {
    printf '  [MISS] %s\n' "$1"
    if [[ -n ${2:-} ]]; then
        printf '         %s\n' "$2"
    fi
    FAIL=$((FAIL + 1))
}
warn() {
    printf '  [WARN] %s\n' "$1"
    WARN=$((WARN + 1))
}

install_hint_cmake() {
    case "$(klamsy_host_os)" in
        macos) echo "Install: brew install cmake" ;;
        linux) echo "Install: sudo apt install cmake   # or your distro equivalent" ;;
        *) echo "Install: https://cmake.org/download/" ;;
    esac
}

install_hint_ninja() {
    case "$(klamsy_host_os)" in
        macos) echo "Install: brew install ninja" ;;
        linux) echo "Install: sudo apt install ninja-build" ;;
        *) echo "Install: https://ninja-build.org/" ;;
    esac
}

install_hint_jdk() {
    case "$(klamsy_host_os)" in
        macos) echo "Install: brew install openjdk@${KLAMSY_JDK_MAJOR}" ;;
        linux) echo "Install: sudo apt install openjdk-${KLAMSY_JDK_MAJOR}-jdk" ;;
        *) echo "Install: Temurin/OpenJDK ${KLAMSY_JDK_MAJOR}" ;;
    esac
}

# aqtinstall in its own venv (<repo>/.venv-aqt): distro Pythons refuse pip installs outside a
# venv, and the aqtinstall release cannot find Qt 6.11+ for Android, so it comes from
# KLAMSY_AQT_SOURCE (the same source as CI).
AQT_VENV=$ROOT/.venv-aqt

aqt_cmd() {
    if [[ -x $AQT_VENV/bin/aqt ]]; then
        echo "$AQT_VENV/bin/aqt"
        return
    fi
    echo ""
}

ensure_aqt() {
    local cmd py
    cmd=$(aqt_cmd)
    if [[ -n $cmd ]]; then
        echo "$cmd"
        return 0
    fi
    if [[ $DO_INSTALL -ne 1 ]]; then
        return 1
    fi
    # The pinned aqtinstall needs py7zr>=1.1.3, which requires Python 3.10+; the
    # macOS /usr/bin/python3 (3.9) cannot resolve it, so prefer the pack Python.
    py=$(klamsy_find_pack_python) || {
        echo "error: Python 3.10-3.13 is needed to download Qt with aqtinstall (e.g. brew install python@3.12)" >&2
        return 1
    }
    echo "Installing aqtinstall into $AQT_VENV …" >&2
    "$py" -m venv "$AQT_VENV" >&2 || {
        echo "error: could not create $AQT_VENV (on Debian and Ubuntu: sudo apt install python3-venv)" >&2
        return 1
    }
    "$AQT_VENV/bin/python" -m pip install -q "$KLAMSY_AQT_SOURCE" >&2 || {
        echo "error: could not install aqtinstall from $KLAMSY_AQT_SOURCE" >&2
        return 1
    }
    aqt_cmd
}

install_qt_desktop() {
    local aqt root host arch modules
    aqt=$(ensure_aqt) || return 1
    root=$(klamsy_default_qt_root)
    modules=$KLAMSY_QT_AQT_MODULES
    mkdir -p "$root"
    case "$(klamsy_host_os)" in
        macos) host=mac; arch=clang_64 ;;
        linux) host=linux; arch=linux_gcc_64 ;;
        *)
            echo "error: --install for Qt desktop is only automated on macOS/Linux (use aqt on Windows via bootstrap.ps1)" >&2
            return 1
            ;;
    esac
    echo "Installing Qt ${KLAMSY_QT_VERSION} desktop ($arch) into $root …"
    # shellcheck disable=SC2086
    $aqt install-qt "$host" desktop "$KLAMSY_QT_VERSION" "$arch" -O "$root" -m $modules
}

install_qt_android() {
    local aqt root host arch modules
    aqt=$(ensure_aqt) || return 1
    root=$(klamsy_default_qt_root)
    modules=$KLAMSY_QT_AQT_MODULES
    mkdir -p "$root"
    case "$(klamsy_host_os)" in
        macos) host=mac ;;
        linux) host=linux ;;
        *)
            echo "error: --install for Qt Android is only automated on macOS/Linux" >&2
            return 1
            ;;
    esac
    arch=$(klamsy_qt_android_arch)
    echo "Installing Qt ${KLAMSY_QT_VERSION} Android ($arch) into $root …"
    # shellcheck disable=SC2086
    $aqt install-qt all_os android "$KLAMSY_QT_VERSION" "$arch" -O "$root" -m $modules
}

find_sdkmanager() {
    if command -v sdkmanager >/dev/null 2>&1; then
        command -v sdkmanager
        return
    fi
    local sdk
    sdk=$(klamsy_default_android_sdk_root)
    local c
    for c in \
        "$sdk/cmdline-tools/latest/bin/sdkmanager" \
        "$sdk/cmdline-tools/bin/sdkmanager"; do
        if [[ -x $c ]]; then
            echo "$c"
            return
        fi
    done
    # Any cmdline-tools/*/bin/sdkmanager
    local found
    found=$(find "$sdk/cmdline-tools" -type f -name sdkmanager 2>/dev/null | head -1 || true)
    if [[ -n $found && -x $found ]]; then
        echo "$found"
        return
    fi
    echo ""
}

# Say once where Android SDK packages go, and how to choose another folder, before downloading.
SDK_TARGET_SHOWN=0
show_android_sdk_target() {
    local sdk=$1
    [[ $SDK_TARGET_SHOWN -eq 1 ]] && return 0
    SDK_TARGET_SHOWN=1
    if [[ -n $(klamsy_find_android_sdk) ]]; then
        echo "Android SDK packages go into the existing SDK at $sdk"
    else
        echo "No Android SDK found, so a new one goes into $sdk"
    fi
    echo "  (for another folder: export ANDROID_SDK_ROOT=/path/to/sdk, then run this again)"
}

# Installs all the SDK packages in one sdkmanager run; later calls in the same run do nothing.
SDK_INSTALL_TRIED=0
install_android_sdk_packages() {
    local sdk sm
    [[ $SDK_INSTALL_TRIED -eq 1 ]] && return 0
    SDK_INSTALL_TRIED=1
    sdk=$(klamsy_default_android_sdk_root)
    show_android_sdk_target "$sdk"
    if [[ -d $sdk && ! -w $sdk ]]; then
        echo "error: $sdk is not writable by $(id -un), so packages cannot be installed there." >&2
        echo "  Install them with that SDK's own sdkmanager as its owner (for example with sudo)," >&2
        echo "  or set ANDROID_SDK_ROOT to a folder you own and run this again." >&2
        return 1
    fi
    mkdir -p "$sdk"
    sm=$(find_sdkmanager)
    if [[ -z $sm ]]; then
        echo "error: sdkmanager not found. Install Android command-line tools into ANDROID_SDK_ROOT=$sdk" >&2
        echo "  https://developer.android.com/studio#command-line-tools-only" >&2
        case "$(klamsy_host_os)" in
            macos) echo "  or: brew install --cask android-commandlinetools" >&2 ;;
            linux) echo "  or: sudo apt install google-android-cmdline-tools-*" >&2 ;;
        esac
        return 1
    fi
    export ANDROID_SDK_ROOT=$sdk
    export ANDROID_HOME=$sdk
    echo "Installing Android SDK packages into $sdk …"
    yes | "$sm" --sdk_root="$sdk" \
        "platform-tools" \
        "platforms;android-${KLAMSY_ANDROID_TARGET_API}" \
        "build-tools;${KLAMSY_ANDROID_BUILD_TOOLS}" \
        "ndk;${KLAMSY_ANDROID_NDK}" \
        || true
}

install_android_openssl() {
    local dir
    dir=$(klamsy_default_android_openssl_dir)
    if [[ -f $dir/CMakeLists.txt ]]; then
        return 0
    fi
    echo "Cloning KDAB android_openssl into $dir …"
    mkdir -p "$(dirname "$dir")"
    git clone --depth 1 https://github.com/KDAB/android_openssl.git "$dir"
}

# --- report ---
echo "Klamsy toolchain check"
echo "  QT_ROOT=$(klamsy_default_qt_root)"
echo "  ANDROID_SDK_ROOT=$(klamsy_default_android_sdk_root)"
echo "  ANDROID_OPENSSL_DIR=$(klamsy_default_android_openssl_dir)"
echo "  scope=$SCOPE  install=$DO_INSTALL"
echo

# Linux: the compiler, Ninja, Python (aqtinstall downloads Qt with it) and the OpenGL and
# xkbcommon headers Qt needs, in one apt run before anything that uses them.
if [[ $DO_INSTALL -eq 1 && $(klamsy_host_os) == linux ]] && command -v apt-get >/dev/null 2>&1; then
    apt_missing=()
    command -v g++ >/dev/null 2>&1 || command -v clang++ >/dev/null 2>&1 || apt_missing+=(build-essential)
    command -v cmake >/dev/null 2>&1 || apt_missing+=(cmake)
    command -v ninja >/dev/null 2>&1 || apt_missing+=(ninja-build)
    command -v git >/dev/null 2>&1 || apt_missing+=(git)
    command -v python3 >/dev/null 2>&1 || apt_missing+=(python3)
    # Debian and Ubuntu ship the venv module without ensurepip, so `python3 -m venv --help` works
    # but creating a venv fails until python3-venv is installed.
    python3 -c 'import ensurepip' >/dev/null 2>&1 || apt_missing+=(python3-venv)
    python3 -m pip --version >/dev/null 2>&1 || apt_missing+=(python3-pip)
    [[ -f /usr/include/GL/gl.h ]] || apt_missing+=(libgl1-mesa-dev)
    [[ -f /usr/include/xkbcommon/xkbcommon.h ]] || apt_missing+=(libxkbcommon-dev)
    # Qt Multimedia from the Qt installer links against VA-API.
    ldconfig -p 2>/dev/null | grep -q 'libva-drm.so.2' || apt_missing+=(libva-dev)
    if ((${#apt_missing[@]})); then
        echo "Installing with apt: ${apt_missing[*]}"
        sudo apt-get update && sudo apt-get install -y "${apt_missing[@]}" \
            || echo "warning: apt could not install ${apt_missing[*]}; see its output above" >&2
    fi
fi

echo "Core (desktop)"
# CMake
cmake_ver=""
if cmake_ver=$(klamsy_cmake_version_ok); then
    ok "CMake $cmake_ver (need >= $KLAMSY_CMAKE_MIN_VERSION)"
else
    if command -v cmake >/dev/null 2>&1; then
        bad "CMake $(cmake --version | head -1 | awk '{print $3}') (need >= $KLAMSY_CMAKE_MIN_VERSION)" "$(install_hint_cmake)"
    else
        bad "CMake (need >= $KLAMSY_CMAKE_MIN_VERSION)" "$(install_hint_cmake)"
    fi
    if [[ $DO_INSTALL -eq 1 ]]; then
        case "$(klamsy_host_os)" in
            macos) brew install cmake ;;
            linux)
                if command -v apt-get >/dev/null 2>&1; then
                    sudo apt-get install -y cmake
                else
                    warn "Cannot auto-install CMake on this Linux; install manually"
                fi
                ;;
        esac
    fi
fi

# Ninja or Make
if command -v ninja >/dev/null 2>&1; then
    ok "Ninja $(ninja --version) (preferred generator)"
elif command -v make >/dev/null 2>&1; then
    ok "Make $(make --version | head -1) (Ninja preferred)"
    warn "Install Ninja for faster builds: $(install_hint_ninja | sed 's/^Install: //')"
else
    bad "Ninja or Make" "$(install_hint_ninja)"
    if [[ $DO_INSTALL -eq 1 ]]; then
        case "$(klamsy_host_os)" in
            macos) brew install ninja ;;
            linux)
                if command -v apt-get >/dev/null 2>&1; then
                    sudo apt-get install -y ninja-build
                fi
                ;;
        esac
    fi
fi

# C++ compiler
if command -v clang++ >/dev/null 2>&1; then
    ok "C++ compiler $(clang++ --version | head -1)"
elif command -v g++ >/dev/null 2>&1; then
    ok "C++ compiler $(g++ --version | head -1)"
else
    bad "C++17 compiler (clang++ or g++)" "Install Xcode CLT / build-essential"
fi

# Qt desktop
qt_desktop=$(klamsy_detect_qt_desktop)
if [[ -n $qt_desktop ]]; then
    missing=""
    if missing=$(klamsy_qt_has_components "$qt_desktop"); then
        ok "Qt $(klamsy_qt_prefix_version "$qt_desktop") desktop at $qt_desktop (need >= $KLAMSY_QT_DESKTOP_MIN_VERSION)"
        ok "Qt modules: $KLAMSY_QT_COMPONENTS"
    else
        bad "Qt desktop at $qt_desktop missing modules: $missing" \
            "Reinstall with aqt: aqt install-qt $(klamsy_host_os | sed 's/macos/mac/') desktop $KLAMSY_QT_VERSION $(klamsy_qt_desktop_arch) -O \"\$QT_ROOT\" -m $KLAMSY_QT_AQT_MODULES"
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_qt_desktop || true
        fi
    fi
else
    host_aqt=$(klamsy_host_os | sed 's/macos/mac/')
    bad "Qt $KLAMSY_QT_DESKTOP_MIN_VERSION or newer, desktop (looked in CMAKE_PREFIX_PATH, \$QT_ROOT/6.*/$(klamsy_qt_desktop_dir_name), qtpaths6)" \
        "Install: scripts/bootstrap.sh --install (or aqt install-qt $host_aqt desktop $KLAMSY_QT_VERSION $(klamsy_qt_desktop_arch) -O \"\$QT_ROOT\" -m $KLAMSY_QT_AQT_MODULES)"
    if [[ $DO_INSTALL -eq 1 && $need_desktop -eq 1 ]]; then
        install_qt_desktop || true
    fi
fi

# ONNX Runtime (desktop): fetched by CMake
ok "ONNX Runtime $KLAMSY_ONNXRUNTIME_VERSION (desktop: CMake downloads NuGet Microsoft.ML.OnnxRuntime into build-*/_deps/; Android: android/libs/onnxruntime-android-${KLAMSY_ONNXRUNTIME_VERSION}.aar)"

# Python: only for optional tooling / --install
if pack_py=$(klamsy_find_pack_python); then
    ok "Python $("$pack_py" --version 2>&1 | awk '{print $2}') ($pack_py; for aqtinstall, the visual suite and the coco-demo pack)"
elif command -v python3 >/dev/null 2>&1; then
    warn "Python3 $(python3 --version 2>&1 | awk '{print $2}') works for aqtinstall, but the model pack needs Python 3.10 to 3.13 (3.12 recommended): brew install python@3.12 / sudo apt install python3.12"
else
    if [[ $DO_INSTALL -eq 1 ]]; then
        bad "Python3 (required for --install via aqtinstall)" "Install: brew install python / sudo apt install python3"
    else
        warn "Python3 not on PATH (needed for aqtinstall, scripts/visual-test.sh, packs/coco-demo)"
    fi
fi

# Model pack: optional for the build, needed for recognition.
BRAND=${BRAND_DIR:-brand/klamsy}
if klamsy_brand_has_pack "$BRAND"; then
    ok "Model pack in $BRAND/packs"
else
    warn "No model pack in $BRAND/packs: the app builds, but recognition finds nothing"
    if [[ $DO_INSTALL -eq 1 ]]; then
        klamsy_make_coco_pack "$BRAND" || warn "Could not build the model pack; see the output above"
    else
        klamsy_pack_commands "$BRAND" | sed 's/^/         /'
        echo "         or: scripts/build.sh desktop|android --with-pack"
    fi
fi

if [[ $need_android -eq 1 ]]; then
    echo
    echo "Android"
    jh=$(klamsy_detect_java_home)
    if [[ -n $jh ]]; then
        export JAVA_HOME=$jh
        export PATH=$JAVA_HOME/bin:$PATH
    fi
    maj=$(klamsy_java_major)
    if [[ -n $maj && $maj -eq $KLAMSY_JDK_MAJOR ]]; then
        ok "JDK $maj (JAVA_HOME=${JAVA_HOME:-})"
    elif [[ -n $maj ]]; then
        bad "JDK $maj found; need JDK $KLAMSY_JDK_MAJOR" "$(install_hint_jdk)"
        if [[ $DO_INSTALL -eq 1 ]]; then
            case "$(klamsy_host_os)" in
                macos) brew install "openjdk@${KLAMSY_JDK_MAJOR}" ;;
                linux)
                    if command -v apt-get >/dev/null 2>&1; then
                        sudo apt-get install -y "openjdk-${KLAMSY_JDK_MAJOR}-jdk"
                    fi
                    ;;
            esac
        fi
    else
        bad "JDK $KLAMSY_JDK_MAJOR" "$(install_hint_jdk)"
        if [[ $DO_INSTALL -eq 1 ]]; then
            case "$(klamsy_host_os)" in
                macos) brew install "openjdk@${KLAMSY_JDK_MAJOR}" ;;
                linux)
                    if command -v apt-get >/dev/null 2>&1; then
                        sudo apt-get install -y "openjdk-${KLAMSY_JDK_MAJOR}-jdk"
                    fi
                    ;;
            esac
        fi
    fi

    sdk=$(klamsy_default_android_sdk_root)
    if [[ -d $sdk ]]; then
        ok "Android SDK root $sdk"
    else
        bad "Android SDK: none found (looked in ANDROID_SDK_ROOT, ANDROID_HOME, ${KLAMSY_ANDROID_SDK_CANDIDATES[*]})" \
            "If you have one elsewhere: export ANDROID_SDK_ROOT=/path/to/sdk and run this again."
        printf '         %s\n' \
            "Otherwise install the command-line tools: https://developer.android.com/studio#command-line-tools-only" \
            "  ($(klamsy_host_os | sed 's/macos/brew install --cask android-commandlinetools/; s/linux/or on Debian and Ubuntu: sudo apt install google-android-cmdline-tools-*/; s/windows/see bootstrap.ps1/; s/unknown/see BUILDING.md/'))"
    fi

    if [[ -d $sdk/platforms/android-$KLAMSY_ANDROID_TARGET_API ]]; then
        ok "Android platform android-$KLAMSY_ANDROID_TARGET_API (min API $KLAMSY_ANDROID_MIN_API, target $KLAMSY_ANDROID_TARGET_API)"
    else
        bad "Android platform android-$KLAMSY_ANDROID_TARGET_API" \
            "Install: sdkmanager \"platforms;android-${KLAMSY_ANDROID_TARGET_API}\""
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_android_sdk_packages || true
        fi
    fi

    if [[ -d $sdk/build-tools/$KLAMSY_ANDROID_BUILD_TOOLS ]]; then
        ok "Android build-tools $KLAMSY_ANDROID_BUILD_TOOLS"
    else
        bad "Android build-tools $KLAMSY_ANDROID_BUILD_TOOLS" \
            "Install: sdkmanager \"build-tools;${KLAMSY_ANDROID_BUILD_TOOLS}\""
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_android_sdk_packages || true
        fi
    fi

    ndk=$(klamsy_detect_ndk)
    if [[ -n $ndk ]]; then
        ok "Android NDK $KLAMSY_ANDROID_NDK at $ndk (the NDK Qt $KLAMSY_QT_VERSION is built with)"
    else
        bad "Android NDK $KLAMSY_ANDROID_NDK" \
            "Install: sdkmanager \"ndk;${KLAMSY_ANDROID_NDK}\""
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_android_sdk_packages || true
        fi
    fi

    # Android builds need a desktop (host) Qt of the same version as the Android Qt.
    qt_host=$(klamsy_detect_qt_desktop exact)
    if [[ -n $qt_host ]]; then
        ok "Qt $KLAMSY_QT_VERSION desktop as the Android host Qt at $qt_host"
    else
        host_aqt=$(klamsy_host_os | sed 's/macos/mac/')
        bad "Qt $KLAMSY_QT_VERSION desktop (host Qt for Android; Android builds use exactly this version, with NDK $KLAMSY_ANDROID_NDK)" \
            "Install: aqt install-qt $host_aqt desktop $KLAMSY_QT_VERSION $(klamsy_qt_desktop_arch) -O \"\$QT_ROOT\" -m $KLAMSY_QT_AQT_MODULES"
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_qt_desktop || true
        fi
    fi

    qt_android=$(klamsy_detect_qt_android)
    if [[ -n $qt_android ]]; then
        ok "Qt $KLAMSY_QT_VERSION Android ($(klamsy_qt_android_arch)) at $qt_android"
    else
        host_aqt=$(klamsy_host_os | sed 's/macos/mac/')
        bad "Qt $KLAMSY_QT_VERSION Android ($(klamsy_qt_android_arch))" \
            "Install: aqt install-qt all_os android $KLAMSY_QT_VERSION $(klamsy_qt_android_arch) -O \"\$QT_ROOT\" -m $KLAMSY_QT_AQT_MODULES"
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_qt_android || true
        fi
    fi

    openssl=$(klamsy_default_android_openssl_dir)
    if [[ -f $openssl/CMakeLists.txt ]]; then
        ok "android_openssl at $openssl"
    else
        bad "android_openssl at $openssl" \
            "Install: git clone https://github.com/KDAB/android_openssl.git \"\$ANDROID_OPENSSL_DIR\""
        if [[ $DO_INSTALL -eq 1 ]]; then
            install_android_openssl || true
        fi
    fi

    if [[ -f $ROOT/android/libs/onnxruntime-android-${KLAMSY_ONNXRUNTIME_VERSION}.aar ]]; then
        ok "ONNX Runtime Android AAR in repo (android/libs/onnxruntime-android-${KLAMSY_ONNXRUNTIME_VERSION}.aar)"
    else
        bad "ONNX Runtime Android AAR missing from android/libs/"
    fi
fi

# Re-check summary after optional installs: re-run detection counts only at end
echo
if [[ $FAIL -eq 0 ]]; then
    echo "All required dependencies for scope=$SCOPE are present ($PASS ok, $WARN warnings)."
    echo "Next: scripts/build.sh desktop   # or: scripts/build.sh android"
    exit 0
fi

if [[ $DO_INSTALL -eq 1 ]]; then
    echo "Re-checking after --install …"
    echo
    recheck_args=()
    case $SCOPE in
        desktop) recheck_args=(--desktop) ;;
        android) recheck_args=(--android) ;;
    esac
    exec "$ROOT/scripts/bootstrap.sh" ${recheck_args[@]+"${recheck_args[@]}"}
fi

echo "Missing $FAIL required dependenc$([[ $FAIL -eq 1 ]] && echo y || echo ies) ($PASS ok, $WARN warnings)."
echo "Fix with the install hints above, or: scripts/bootstrap.sh --install"
exit 1
