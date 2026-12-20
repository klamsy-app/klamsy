# Shared toolchain constants and path detection for Klamsy bootstrap/build/test.
# Sourced by scripts; do not execute directly.
# shellcheck shell=bash

# Versions pinned to what this tree builds with (see CMakeLists.txt, BUILDING.md, CI).
KLAMSY_QT_VERSION="${KLAMSY_QT_VERSION:-6.7.3}"
KLAMSY_CMAKE_MIN_VERSION="${KLAMSY_CMAKE_MIN_VERSION:-3.18}"
KLAMSY_JDK_MAJOR="${KLAMSY_JDK_MAJOR:-17}"
KLAMSY_ANDROID_MIN_API="${KLAMSY_ANDROID_MIN_API:-24}"
KLAMSY_ANDROID_TARGET_API="${KLAMSY_ANDROID_TARGET_API:-36}"
KLAMSY_ANDROID_BUILD_TOOLS="${KLAMSY_ANDROID_BUILD_TOOLS:-36.0.0}"
KLAMSY_ANDROID_NDK="${KLAMSY_ANDROID_NDK:-26.1.10909125}"
KLAMSY_ONNXRUNTIME_VERSION="${KLAMSY_ONNXRUNTIME_VERSION:-1.16.3}"
# Qt modules matching find_package in CMakeLists.txt (aqt extras beyond the default kit).
KLAMSY_QT_AQT_MODULES="${KLAMSY_QT_AQT_MODULES:-qtmultimedia qtsvg}"
KLAMSY_QT_COMPONENTS="Quick Xml Multimedia Sql Core Concurrent Network LinguistTools Svg QuickShapesPrivate"

klamsy_repo_root() {
    local here
    here=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
    echo "$here"
}

klamsy_host_os() {
    case "$(uname -s)" in
        Darwin) echo macos ;;
        Linux) echo linux ;;
        MINGW*|MSYS*|CYGWIN*) echo windows ;;
        *) echo unknown ;;
    esac
}

klamsy_qt_desktop_arch() {
    case "$(klamsy_host_os)" in
        macos) echo clang_64 ;;
        linux) echo linux_gcc_64 ;;
        windows) echo win64_msvc2019_64 ;;
        *) echo unknown ;;
    esac
}

klamsy_qt_desktop_dir_name() {
    # Directory name under $QT_ROOT/$KLAMSY_QT_VERSION/ after aqt / official installer.
    case "$(klamsy_host_os)" in
        macos) echo macos ;;
        linux) echo gcc_64 ;;
        windows) echo msvc2019_64 ;;
        *) echo unknown ;;
    esac
}

klamsy_qt_android_arch() {
    echo android_arm64_v8a
}

klamsy_default_qt_root() {
    echo "${QT_ROOT:-$HOME/Qt}"
}

klamsy_default_android_sdk_root() {
    if [[ -n ${ANDROID_SDK_ROOT:-} ]]; then
        echo "$ANDROID_SDK_ROOT"
        return
    fi
    if [[ -n ${ANDROID_HOME:-} ]]; then
        echo "$ANDROID_HOME"
        return
    fi
    if [[ -d $HOME/Android/Sdk ]]; then
        echo "$HOME/Android/Sdk"
        return
    fi
    # Homebrew command-line tools layout (no personal user path).
    if [[ -d /opt/homebrew/share/android-commandlinetools ]]; then
        echo /opt/homebrew/share/android-commandlinetools
        return
    fi
    if [[ -d /usr/local/share/android-commandlinetools ]]; then
        echo /usr/local/share/android-commandlinetools
        return
    fi
    echo "$HOME/Android/Sdk"
}

klamsy_default_android_openssl_dir() {
    echo "${ANDROID_OPENSSL_DIR:-$HOME/android_openssl}"
}

klamsy_detect_qt_desktop() {
    local root ver dir
    root=$(klamsy_default_qt_root)
    ver=$KLAMSY_QT_VERSION
    dir=$(klamsy_qt_desktop_dir_name)
    if [[ -n ${CMAKE_PREFIX_PATH:-} && -f ${CMAKE_PREFIX_PATH}/lib/cmake/Qt6/Qt6Config.cmake ]]; then
        echo "$CMAKE_PREFIX_PATH"
        return
    fi
    if [[ -n ${QT_HOST_PATH:-} && -f ${QT_HOST_PATH}/lib/cmake/Qt6/Qt6Config.cmake ]]; then
        # On desktop builds QT_HOST_PATH is the desktop Qt.
        if [[ $(klamsy_host_os) != macos && $(klamsy_host_os) != linux && $(klamsy_host_os) != windows ]]; then
            :
        fi
        # Prefer explicit desktop path when it looks like desktop Qt (has qmake and not android_ prefix).
        if [[ -x ${QT_HOST_PATH}/bin/qmake || -x ${QT_HOST_PATH}/bin/qmake.exe ]]; then
            case ${QT_HOST_PATH} in
                *android*) ;;
                *) echo "$QT_HOST_PATH"; return ;;
            esac
        fi
    fi
    if [[ -f $root/$ver/$dir/lib/cmake/Qt6/Qt6Config.cmake ]]; then
        echo "$root/$ver/$dir"
        return
    fi
    # aqt on mac may still use clang_64 as the folder name on older layouts.
    if [[ $(klamsy_host_os) == macos && -f $root/$ver/clang_64/lib/cmake/Qt6/Qt6Config.cmake ]]; then
        echo "$root/$ver/clang_64"
        return
    fi
    echo ""
}

klamsy_detect_qt_android() {
    local root ver arch
    root=$(klamsy_default_qt_root)
    ver=$KLAMSY_QT_VERSION
    arch=$(klamsy_qt_android_arch)
    if [[ -n ${QT_ANDROID_PATH:-} && -f ${QT_ANDROID_PATH}/lib/cmake/Qt6/Qt6Config.cmake ]]; then
        echo "$QT_ANDROID_PATH"
        return
    fi
    if [[ -f $root/$ver/$arch/lib/cmake/Qt6/Qt6Config.cmake ]]; then
        echo "$root/$ver/$arch"
        return
    fi
    echo ""
}

klamsy_detect_ndk() {
    local sdk
    sdk=$(klamsy_default_android_sdk_root)
    if [[ -n ${ANDROID_NDK:-} && -f ${ANDROID_NDK}/build/cmake/android.toolchain.cmake ]]; then
        echo "$ANDROID_NDK"
        return
    fi
    if [[ -n ${ANDROID_NDK_ROOT:-} && -f ${ANDROID_NDK_ROOT}/build/cmake/android.toolchain.cmake ]]; then
        echo "$ANDROID_NDK_ROOT"
        return
    fi
    if [[ -f $sdk/ndk/$KLAMSY_ANDROID_NDK/build/cmake/android.toolchain.cmake ]]; then
        echo "$sdk/ndk/$KLAMSY_ANDROID_NDK"
        return
    fi
    echo ""
}

klamsy_qt_has_components() {
    local prefix=$1
    local missing=()
    local c config
    for c in Quick Xml Multimedia Sql Core Concurrent Network LinguistTools Svg; do
        config=$prefix/lib/cmake/Qt6${c}/Qt6${c}Config.cmake
        if [[ ! -f $config ]]; then
            missing+=("$c")
        fi
    done
    if [[ ! -d $prefix/lib/cmake/Qt6QuickShapesPrivate ]]; then
        missing+=("QuickShapesPrivate")
    fi
    if ((${#missing[@]})); then
        printf '%s' "${missing[*]}"
        return 1
    fi
    return 0
}

# CMake that reads CMakePresets.json (schema version 2)
KLAMSY_CMAKE_PRESETS_MIN_VERSION="3.20"

# True when the installed cmake is at least major.minor of $1
klamsy_cmake_at_least() {
    command -v cmake >/dev/null 2>&1 || return 1
    local ver maj min
    ver=$(cmake --version | head -1 | awk '{print $3}')
    maj=${ver%%.*}
    min=${ver#*.}; min=${min%%.*}
    local need_maj=${1%%.*}
    local need_min=${1#*.}; need_min=${need_min%%.*}
    if ((maj > need_maj)); then return 0; fi
    if ((maj == need_maj && min >= need_min)); then return 0; fi
    return 1
}

klamsy_cmake_version_ok() {
    command -v cmake >/dev/null 2>&1 || return 1
    cmake --version | head -1 | awk '{printf "%s", $3}'
    klamsy_cmake_at_least "$KLAMSY_CMAKE_MIN_VERSION"
}

klamsy_java_major() {
    local line maj
    line=$(java -version 2>&1 | head -1 || true)
    # "17.0.2" and a bare "17" (some GA builds) both give 17
    if [[ $line =~ \"([0-9]+)[.\"] ]]; then
        maj=${BASH_REMATCH[1]}
        if [[ $maj == 1 ]]; then
            # 1.8.x style
            if [[ $line =~ \"1\.([0-9]+) ]]; then
                echo "${BASH_REMATCH[1]}"
                return
            fi
        fi
        echo "$maj"
        return
    fi
    echo ""
}

klamsy_detect_java_home() {
    if [[ -n ${JAVA_HOME:-} && -x ${JAVA_HOME}/bin/java ]]; then
        echo "$JAVA_HOME"
        return
    fi
    local candidates=(
        /opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home
        /usr/local/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home
        /usr/lib/jvm/java-17-openjdk
        /usr/lib/jvm/java-17-openjdk-amd64
        /usr/lib/jvm/temurin-17
    )
    local c
    for c in "${candidates[@]}"; do
        if [[ -x $c/bin/java ]]; then
            echo "$c"
            return
        fi
    done
    if command -v /usr/libexec/java_home >/dev/null 2>&1; then
        local jh
        jh=$(/usr/libexec/java_home -v 17 2>/dev/null || true)
        if [[ -n $jh && -x $jh/bin/java ]]; then
            echo "$jh"
            return
        fi
    fi
    echo ""
}

klamsy_generator_args() {
    if command -v ninja >/dev/null 2>&1; then
        echo -G Ninja
    else
        echo ""
    fi
}

klamsy_mac_sdk_cmake_args() {
    # When the active Command Line Tools SDK cannot compile a C++ TU (missing
    # libc++ headers), pin a full SDK — same approach as AGENTS.md / visual-test.sh.
    if [[ $(klamsy_host_os) != macos ]]; then
        return 0
    fi
    local sdk=${CMAKE_OSX_SYSROOT:-}
    if [[ -z $sdk ]]; then
        local tmp rc out
        tmp=$(mktemp "${TMPDIR:-/tmp}/klamsy_sdkcheck.XXXXXX")
        out="${tmp}.o"
        printf '#include <cstddef>\nint main(){return 0;}\n' >"${tmp}.cpp"
        set +e
        clang++ -c "${tmp}.cpp" -o "$out" >/dev/null 2>&1
        rc=$?
        set -e
        rm -f "${tmp}.cpp" "$out" "$tmp"
        if [[ $rc -eq 0 ]]; then
            return 0
        fi
        sdk=${KLAMSY_MAC_SDK:-/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk}
        if [[ ! -d $sdk/usr/include/c++/v1 ]]; then
            local candidate
            for candidate in /Library/Developer/CommandLineTools/SDKs/MacOSX*.sdk; do
                [[ $candidate == *MacOSX.sdk ]] && continue
                if [[ -d $candidate/usr/include/c++/v1 ]]; then
                    sdk=$candidate
                    break
                fi
            done
        fi
    fi
    if [[ -n $sdk && -d $sdk ]]; then
        printf '%s\n' "-DCMAKE_OSX_SYSROOT=${sdk}"
        if [[ -d $sdk/usr/include/c++/v1 ]]; then
            printf '%s\n' "-DCMAKE_CXX_FLAGS=-nostdinc++ -isystem ${sdk}/usr/include/c++/v1"
        fi
    fi
}

klamsy_export_toolchain_env() {
    # Export detected paths for child processes / cmake presets.
    export QT_ROOT
    QT_ROOT=$(klamsy_default_qt_root)
    local desktop android sdk ndk openssl jh
    desktop=$(klamsy_detect_qt_desktop)
    android=$(klamsy_detect_qt_android)
    sdk=$(klamsy_default_android_sdk_root)
    ndk=$(klamsy_detect_ndk)
    openssl=$(klamsy_default_android_openssl_dir)
    jh=$(klamsy_detect_java_home)

    if [[ -n $desktop ]]; then
        export CMAKE_PREFIX_PATH=$desktop
        export QT_HOST_PATH=$desktop
    fi
    if [[ -n $android ]]; then
        export QT_ANDROID_PATH=$android
    fi
    export ANDROID_SDK_ROOT=$sdk
    export ANDROID_HOME=$sdk
    if [[ -n $ndk ]]; then
        export ANDROID_NDK=$ndk
        export ANDROID_NDK_ROOT=$ndk
    fi
    export ANDROID_OPENSSL_DIR=$openssl
    if [[ -n $jh ]]; then
        export JAVA_HOME=$jh
        export PATH=$JAVA_HOME/bin:$PATH
    fi
}

# Model pack directory of a brand. Relative BRAND_DIR values are relative to the repo root.
klamsy_brand_pack_dir() {
    local brand=${1:-brand/klamsy}
    case $brand in
        /*) echo "$brand/packs" ;;
        *) echo "$(klamsy_repo_root)/$brand/packs" ;;
    esac
}

klamsy_brand_has_pack() {
    [[ -f $(klamsy_brand_pack_dir "${1:-}")/manifest.json ]]
}

# Commands that build the COCO demo pack into a brand, for hints.
klamsy_pack_commands() {
    local brand=${1:-brand/klamsy}
    echo "python3 -m venv .venv-coco && source .venv-coco/bin/activate"
    echo "pip install -r packs/coco-demo/requirements.txt"
    echo "python packs/coco-demo/make_pack.py $brand/packs --force"
}

klamsy_print_no_pack_warning() {
    local brand=${1:-brand/klamsy}
    cat >&2 <<WARN

WARNING: no model pack in $brand/packs (manifest.json not found).
         The app will build and run, but recognition finds nothing until a pack is added.
         Build the COCO demo pack (80 everyday objects) with --with-pack, or by hand:
WARN
    klamsy_pack_commands "$brand" | sed 's/^/           /' >&2
    echo >&2
}

# First Python 3.10+ on PATH (make_pack.py and its pinned dependencies need it).
klamsy_find_pack_python() {
    local c
    for c in python3.12 python3.11 python3.10 python3; do
        if command -v "$c" >/dev/null 2>&1 \
                && "$c" -c 'import sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)' 2>/dev/null; then
            echo "$c"
            return 0
        fi
    done
    return 1
}

# Build the COCO demo pack into a brand's packs/ in a venv at <repo>/.venv-coco.
# Downloads the checkpoint (about 350 MB) and the Python dependencies.
klamsy_make_coco_pack() {
    local brand=${1:-brand/klamsy}
    local root venv py dest
    root=$(klamsy_repo_root)
    venv=$root/.venv-coco
    dest=$(klamsy_brand_pack_dir "$brand")
    py=$(klamsy_find_pack_python) || {
        echo "error: building the model pack needs Python 3.10 or newer on PATH" >&2
        return 1
    }
    echo "Building the COCO demo pack into $dest (venv: $venv) …"
    if [[ ! -d $venv ]]; then
        "$py" -m venv "$venv"
    fi
    local vpy=$venv/bin/python
    [[ -x $vpy ]] || vpy=$venv/Scripts/python.exe
    "$vpy" -m pip install -q --upgrade pip
    "$vpy" -m pip install -q -r "$root/packs/coco-demo/requirements.txt"
    # From the repo root: the checkpoint download lands there (ignored by git).
    (cd "$root" && "$vpy" packs/coco-demo/make_pack.py "$dest" --force)
}
