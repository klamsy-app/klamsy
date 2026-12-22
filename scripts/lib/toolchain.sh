# Shared toolchain constants and path detection for Klamsy bootstrap/build/test.
# Sourced by scripts; do not execute directly.
# shellcheck shell=bash

# Versions pinned to what this tree builds with (see CMakeLists.txt, BUILDING.md, CI).
KLAMSY_QT_VERSION="${KLAMSY_QT_VERSION:-6.12.1}"
KLAMSY_CMAKE_MIN_VERSION="${KLAMSY_CMAKE_MIN_VERSION:-3.18}"
KLAMSY_JDK_MAJOR="${KLAMSY_JDK_MAJOR:-21}"
KLAMSY_ANDROID_MIN_API="${KLAMSY_ANDROID_MIN_API:-28}"
KLAMSY_ANDROID_TARGET_API="${KLAMSY_ANDROID_TARGET_API:-36}"
KLAMSY_ANDROID_BUILD_TOOLS="${KLAMSY_ANDROID_BUILD_TOOLS:-36.0.0}"
KLAMSY_ANDROID_NDK="${KLAMSY_ANDROID_NDK:-30.0.16248370}"
KLAMSY_ONNXRUNTIME_VERSION="${KLAMSY_ONNXRUNTIME_VERSION:-1.16.3}"
# Qt modules matching find_package in CMakeLists.txt (aqt extras beyond the default kit).
# Where aqtinstall comes from: its 3.3.0 release cannot find Qt 6.11+ for Android or Windows.
KLAMSY_AQT_SOURCE="${KLAMSY_AQT_SOURCE:-git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4}"
KLAMSY_QT_AQT_MODULES="${KLAMSY_QT_AQT_MODULES:-qtmultimedia}"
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
        windows) echo win64_msvc2022_64 ;;
        *) echo unknown ;;
    esac
}

klamsy_qt_desktop_dir_name() {
    # Directory name under $QT_ROOT/$KLAMSY_QT_VERSION/ after aqt / official installer.
    case "$(klamsy_host_os)" in
        macos) echo macos ;;
        linux) echo gcc_64 ;;
        windows) echo msvc2022_64 ;;
        *) echo unknown ;;
    esac
}

klamsy_qt_android_arch() {
    echo android_arm64_v8a
}

klamsy_default_qt_root() {
    echo "${QT_ROOT:-$HOME/Qt}"
}

# Places an Android SDK is looked for when neither ANDROID_SDK_ROOT nor ANDROID_HOME is set:
# Android Studio's default, common system-wide folders (distro packages install into
# /usr/lib/android-sdk), and the Homebrew command-line tools.
KLAMSY_ANDROID_SDK_CANDIDATES=(
    "$HOME/Android/Sdk"
    /opt/android-sdk
    /usr/lib/android-sdk
    /opt/homebrew/share/android-commandlinetools
    /usr/local/share/android-commandlinetools
)

# An existing Android SDK: ANDROID_SDK_ROOT, ANDROID_HOME, or the first candidate folder that
# exists. Prints nothing when there is none.
klamsy_find_android_sdk() {
    local c
    if [[ -n ${ANDROID_SDK_ROOT:-} ]]; then
        echo "$ANDROID_SDK_ROOT"
        return
    fi
    if [[ -n ${ANDROID_HOME:-} ]]; then
        echo "$ANDROID_HOME"
        return
    fi
    for c in "${KLAMSY_ANDROID_SDK_CANDIDATES[@]}"; do
        if [[ -d $c ]]; then
            echo "$c"
            return
        fi
    done
}

# The SDK to use: an existing one, else $HOME/Android/Sdk (where --install would put it).
klamsy_default_android_sdk_root() {
    local found
    found=$(klamsy_find_android_sdk)
    echo "${found:-$HOME/Android/Sdk}"
}

klamsy_default_android_openssl_dir() {
    echo "${ANDROID_OPENSSL_DIR:-$HOME/android_openssl}"
}

# Lowest Qt the desktop app builds with (find_package in CMakeLists.txt; Qt 6.8 is the previous LTS). Android builds use
# exactly KLAMSY_QT_VERSION: its host Qt must match the Android Qt, and each Qt release supports
# one NDK (Qt 6.12: NDK r30, JDK 21, Android 9 / API 28 and newer).
KLAMSY_QT_DESKTOP_MIN_VERSION="${KLAMSY_QT_DESKTOP_MIN_VERSION:-6.8}"

# Directory that holds Qt6/Qt6Config.cmake under a Qt prefix: lib/cmake for Qt's own
# installers, lib/<multiarch>/cmake or lib64/cmake for distro packages.
klamsy_qt_cmake_dir() {
    local prefix=$1 d
    for d in "$prefix/lib/cmake" "$prefix"/lib/*/cmake "$prefix/lib64/cmake"; do
        if [[ -f $d/Qt6/Qt6Config.cmake ]]; then
            echo "$d"
            return 0
        fi
    done
    return 1
}

klamsy_is_qt_prefix() {
    klamsy_qt_cmake_dir "$1" >/dev/null
}

# Qt version of a prefix. Qt6ConfigVersion.cmake sets PACKAGE_VERSION itself in some builds and
# includes Qt6ConfigVersionImpl.cmake, which sets it, in others (the Qt online installer).
klamsy_qt_prefix_version() {
    local dir f v
    dir=$(klamsy_qt_cmake_dir "$1") || return 1
    for f in "$dir/Qt6/Qt6ConfigVersionImpl.cmake" "$dir/Qt6/Qt6ConfigVersion.cmake"; do
        [[ -f $f ]] || continue
        v=$(sed -n 's/^ *set(PACKAGE_VERSION "\([0-9.]*\)").*/\1/p' "$f" | head -1)
        if [[ -n $v ]]; then
            echo "$v"
            return 0
        fi
    done
    return 1
}

# True when version $1 (major.minor[.patch]) is at least $2 (major.minor).
klamsy_version_at_least() {
    local maj=${1%%.*} rest=${1#*.} min need_maj=${2%%.*} need_min=${2#*.}
    min=${rest%%.*}
    need_min=${need_min%%.*}
    [[ $maj =~ ^[0-9]+$ && $min =~ ^[0-9]+$ ]] || return 1
    ((maj > need_maj || (maj == need_maj && min >= need_min)))
}

# Desktop Qt prefix. With "exact", only KLAMSY_QT_VERSION (the host Qt of an Android build);
# otherwise any Qt 6 at or above KLAMSY_QT_DESKTOP_MIN_VERSION, in this order: CMAKE_PREFIX_PATH,
# QT_HOST_PATH, KLAMSY_QT_VERSION under QT_ROOT, the newest other version under QT_ROOT, and a
# system Qt found through qtpaths6 / qmake6 (distro packages).
klamsy_detect_qt_desktop() {
    local mode=${1:-any}
    local root dir cand v best="" best_v=""
    root=$(klamsy_default_qt_root)
    dir=$(klamsy_qt_desktop_dir_name)

    _klamsy_qt_ok() {
        local prefix=$1 ver
        klamsy_is_qt_prefix "$prefix" || return 1
        ver=$(klamsy_qt_prefix_version "$prefix")
        if [[ $mode == exact ]]; then
            [[ $ver == "$KLAMSY_QT_VERSION" ]]
        else
            [[ ${ver%%.*} == 6 ]] && klamsy_version_at_least "$ver" "$KLAMSY_QT_DESKTOP_MIN_VERSION"
        fi
    }

    if [[ -n ${CMAKE_PREFIX_PATH:-} ]] && _klamsy_qt_ok "$CMAKE_PREFIX_PATH"; then
        echo "$CMAKE_PREFIX_PATH"
        return
    fi
    # QT_HOST_PATH counts when it looks like a desktop Qt (has qmake, no android in the path).
    if [[ -n ${QT_HOST_PATH:-} && ( -x ${QT_HOST_PATH}/bin/qmake || -x ${QT_HOST_PATH}/bin/qmake.exe ) ]]; then
        case ${QT_HOST_PATH} in
            *android*) ;;
            *)
                if _klamsy_qt_ok "$QT_HOST_PATH"; then
                    echo "$QT_HOST_PATH"
                    return
                fi
                ;;
        esac
    fi
    for cand in "$root/$KLAMSY_QT_VERSION/$dir" "$root/$KLAMSY_QT_VERSION/clang_64"; do
        if _klamsy_qt_ok "$cand"; then
            echo "$cand"
            return
        fi
    done
    [[ $mode == exact ]] && { echo ""; return; }

    # Newest other Qt 6 under QT_ROOT (Qt online installer and aqt layout: <root>/<version>/<dir>).
    for cand in "$root"/6.*/"$dir" "$root"/6.*/clang_64; do
        [[ -d $cand ]] || continue
        _klamsy_qt_ok "$cand" || continue
        v=$(klamsy_qt_prefix_version "$cand")
        if [[ -z $best_v ]] || klamsy_version_newer "$v" "$best_v"; then
            best=$cand
            best_v=$v
        fi
    done
    if [[ -n $best ]]; then
        echo "$best"
        return
    fi

    # System Qt (for example qt6-base-dev and friends on Debian or Ubuntu).
    local tool prefix
    for tool in qtpaths6 qtpaths qmake6; do
        command -v "$tool" >/dev/null 2>&1 || continue
        prefix=$("$tool" -query QT_INSTALL_PREFIX 2>/dev/null || "$tool" --query QT_INSTALL_PREFIX 2>/dev/null || true)
        if [[ -n $prefix ]] && _klamsy_qt_ok "$prefix"; then
            echo "$prefix"
            return
        fi
    done
    echo ""
}

# True when version $1 is newer than $2 (dotted numbers).
klamsy_version_newer() {
    [[ $1 != "$2" && $(printf '%s\n%s\n' "$1" "$2" | sort -V | tail -1) == "$1" ]]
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
    local c config cmake_dir
    cmake_dir=$(klamsy_qt_cmake_dir "$prefix") || { printf 'Qt6'; return 1; }
    for c in Quick Xml Multimedia Sql Core Concurrent Network LinguistTools Svg; do
        config=$cmake_dir/Qt6${c}/Qt6${c}Config.cmake
        if [[ ! -f $config ]]; then
            missing+=("$c")
        fi
    done
    if [[ ! -d $cmake_dir/Qt6QuickShapesPrivate ]]; then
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
    local major=${1:-$KLAMSY_JDK_MAJOR}
    if [[ -n ${JAVA_HOME:-} && -x ${JAVA_HOME}/bin/java ]]; then
        echo "$JAVA_HOME"
        return
    fi
    local candidates=(
        /opt/homebrew/opt/openjdk@${major}/libexec/openjdk.jdk/Contents/Home
        /usr/local/opt/openjdk@${major}/libexec/openjdk.jdk/Contents/Home
        /usr/lib/jvm/java-${major}-openjdk
        /usr/lib/jvm/java-${major}-openjdk-amd64
        /usr/lib/jvm/temurin-${major}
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
        jh=$(/usr/libexec/java_home -v "$major" 2>/dev/null || true)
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
    local py
    py=$(klamsy_find_pack_python) || py=python3.12
    echo "$py -m venv .venv-coco && source .venv-coco/bin/activate"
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
# The pinned PyTorch (packs/coco-demo/requirements.txt) has wheels for Python 3.10 to 3.13;
# 3.12 is what CI uses.
klamsy_find_pack_python() {
    local c
    for c in python3.12 python3.11 python3.10 python3.13 python3; do
        if command -v "$c" >/dev/null 2>&1 \
                && "$c" -c 'import sys; sys.exit(0 if (3, 10) <= sys.version_info[:2] <= (3, 13) else 1)' 2>/dev/null; then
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
        echo "error: building the model pack needs Python 3.10 to 3.13 (3.12 recommended) on PATH" >&2
        return 1
    }
    echo "Building the COCO demo pack into $dest (venv: $venv, $("$py" --version 2>&1)) …"
    if [[ ! -d $venv ]]; then
        "$py" -m venv "$venv" || {
            echo "error: could not create $venv (on Debian and Ubuntu: sudo apt install python3-venv)" >&2
            return 1
        }
    fi
    local vpy=$venv/bin/python
    [[ -x $vpy ]] || vpy=$venv/Scripts/python.exe
    # Each step stops the build of the pack on failure: callers may run this with set -e off.
    "$vpy" -m pip install -q --upgrade pip || { echo "error: pip could not update itself in $venv" >&2; return 1; }
    "$vpy" -m pip install -q -r "$root/packs/coco-demo/requirements.txt" || {
        echo "error: could not install the Python packages for the model pack (see pip's output above)." >&2
        echo "  If $venv was made with an unsupported Python, delete it and run this again." >&2
        return 1
    }
    # From the repo root: the checkpoint download lands there (ignored by git).
    (cd "$root" && "$vpy" packs/coco-demo/make_pack.py "$dest" --force) || {
        echo "error: make_pack.py failed (see its output above)" >&2
        return 1
    }
}
