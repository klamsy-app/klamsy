# Check (and optionally install) dependencies for a Klamsy desktop + Android build on Windows.
#
# Usage:
#   .\scripts\bootstrap.ps1
#   .\scripts\bootstrap.ps1 -Install
#
# Env (optional):
#   QT_ROOT, ANDROID_SDK_ROOT, ANDROID_OPENSSL_DIR, JAVA_HOME, CMAKE_PREFIX_PATH, QT_ANDROID_PATH

[CmdletBinding()]
param(
    [switch]$Install,
    [ValidateSet('all', 'desktop', 'android')]
    [string]$Scope = 'all'
)

$ErrorActionPreference = 'Stop'

$QtVersion = '6.7.3'
$CMakeMin = '3.18'
$JdkMajor = 17
$AndroidTargetApi = 36
$AndroidMinApi = 24
$AndroidBuildTools = '36.0.0'
$AndroidNdk = '26.1.10909125'
$OnnxVersion = '1.16.3'
$AqtModules = @('qtmultimedia', 'qtsvg')
$QtComponents = 'Quick Xml Multimedia Sql Core Concurrent Network LinguistTools Svg QuickShapesPrivate'

$QtRoot = if ($env:QT_ROOT) { $env:QT_ROOT } else { Join-Path $HOME 'Qt' }
$AndroidSdkRoot = if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $HOME 'Android\Sdk' }
$AndroidOpensslDir = if ($env:ANDROID_OPENSSL_DIR) { $env:ANDROID_OPENSSL_DIR } else { Join-Path $HOME 'android_openssl' }

$script:Pass = 0
$script:Fail = 0
$script:Warn = 0

function Write-Ok([string]$Message) {
    Write-Host "  [OK]   $Message"
    $script:Pass++
}
function Write-Miss([string]$Message, [string]$Hint = '') {
    Write-Host "  [MISS] $Message"
    if ($Hint) { Write-Host "         $Hint" }
    $script:Fail++
}
function Write-WarnMsg([string]$Message) {
    Write-Host "  [WARN] $Message"
    $script:Warn++
}

function Test-VersionAtLeast([string]$Have, [string]$Need) {
    try {
        return ([version]$Have -ge [version]$Need)
    } catch {
        return $false
    }
}

function Get-QtDesktopPrefix {
    if ($env:CMAKE_PREFIX_PATH -and (Test-Path (Join-Path $env:CMAKE_PREFIX_PATH 'lib\cmake\Qt6\Qt6Config.cmake'))) {
        return $env:CMAKE_PREFIX_PATH
    }
    $candidate = Join-Path $QtRoot "$QtVersion\msvc2019_64"
    if (Test-Path (Join-Path $candidate 'lib\cmake\Qt6\Qt6Config.cmake')) { return $candidate }
    return $null
}

function Get-QtAndroidPrefix {
    if ($env:QT_ANDROID_PATH -and (Test-Path (Join-Path $env:QT_ANDROID_PATH 'lib\cmake\Qt6\Qt6Config.cmake'))) {
        return $env:QT_ANDROID_PATH
    }
    $candidate = Join-Path $QtRoot "$QtVersion\android_arm64_v8a"
    if (Test-Path (Join-Path $candidate 'lib\cmake\Qt6\Qt6Config.cmake')) { return $candidate }
    return $null
}

function Test-QtComponents([string]$Prefix) {
    $missing = @()
    foreach ($c in @('Quick', 'Xml', 'Multimedia', 'Sql', 'Core', 'Concurrent', 'Network', 'LinguistTools', 'Svg')) {
        $config = Join-Path $Prefix "lib\cmake\Qt6$c\Qt6${c}Config.cmake"
        if (-not (Test-Path $config)) { $missing += $c }
    }
    if (-not (Test-Path (Join-Path $Prefix 'lib\cmake\Qt6QuickShapesPrivate'))) {
        $missing += 'QuickShapesPrivate'
    }
    return $missing
}

function Ensure-Aqt {
    if (Get-Command aqt -ErrorAction SilentlyContinue) { return 'aqt' }
    try {
        python -c 'import aqt' 2>$null
        if ($LASTEXITCODE -eq 0) { return 'python -m aqt' }
    } catch { }
    if (-not $Install) { return $null }
    Write-Host 'Installing aqtinstall (user pip)…'
    python -m pip install --user -q aqtinstall
    if (Get-Command aqt -ErrorAction SilentlyContinue) { return 'aqt' }
    return 'python -m aqt'
}

Write-Host 'Klamsy toolchain check (Windows)'
Write-Host "  QT_ROOT=$QtRoot"
Write-Host "  ANDROID_SDK_ROOT=$AndroidSdkRoot"
Write-Host "  ANDROID_OPENSSL_DIR=$AndroidOpensslDir"
Write-Host "  scope=$Scope  install=$Install"
Write-Host ''

Write-Host 'Core (desktop)'

$cmake = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmake) {
    $cmakeVer = (cmake --version | Select-Object -First 1) -replace '.* ([0-9.]+).*', '$1'
    if (Test-VersionAtLeast $cmakeVer $CMakeMin) {
        Write-Ok "CMake $cmakeVer (need >= $CMakeMin)"
    } else {
        Write-Miss "CMake $cmakeVer (need >= $CMakeMin)" 'Install: winget install Kitware.CMake'
        if ($Install) { winget install -e --id Kitware.CMake }
    }
} else {
    Write-Miss "CMake (need >= $CMakeMin)" 'Install: winget install Kitware.CMake'
    if ($Install) { winget install -e --id Kitware.CMake }
}

if (Get-Command ninja -ErrorAction SilentlyContinue) {
    Write-Ok "Ninja $(ninja --version) (preferred generator)"
} elseif (Get-Command mingw32-make -ErrorAction SilentlyContinue) {
    Write-Ok 'Make (mingw32-make) present; Ninja preferred'
    Write-WarnMsg 'Install Ninja: winget install Ninja-build.Ninja  (or choco install ninja)'
} else {
    Write-Miss 'Ninja' 'Install: winget install Ninja-build.Ninja  (or choco install ninja)'
    if ($Install) { winget install -e --id Ninja-build.Ninja }
}

# MSVC is the supported Windows toolchain for this project (see CI win64_msvc2019_64).
$cl = Get-Command cl -ErrorAction SilentlyContinue
if ($cl) {
    Write-Ok 'MSVC C++ compiler (cl) on PATH'
} else {
    Write-Miss 'MSVC C++ compiler (cl)' 'Install Visual Studio 2022 Build Tools with Desktop C++ workload, then open a VS developer shell'
}

$qtDesktop = Get-QtDesktopPrefix
if ($qtDesktop) {
    $missing = Test-QtComponents $qtDesktop
    if ($missing.Count -eq 0) {
        Write-Ok "Qt $QtVersion desktop at $qtDesktop"
        Write-Ok "Qt modules: $QtComponents"
    } else {
        Write-Miss "Qt desktop missing modules: $($missing -join ' ')" "aqt install-qt windows desktop $QtVersion win64_msvc2019_64 -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        if ($Install) {
            $aqt = Ensure-Aqt
            if ($aqt) {
                Invoke-Expression "$aqt install-qt windows desktop $QtVersion win64_msvc2019_64 -O `"$QtRoot`" -m $($AqtModules -join ' ')"
            }
        }
    }
} else {
    Write-Miss "Qt $QtVersion desktop (msvc2019_64)" "Install: pip install aqtinstall; aqt install-qt windows desktop $QtVersion win64_msvc2019_64 -O `"$QtRoot`" -m $($AqtModules -join ' ')"
    if ($Install -and ($Scope -eq 'all' -or $Scope -eq 'desktop' -or $Scope -eq 'android')) {
        $aqt = Ensure-Aqt
        if ($aqt) {
            Invoke-Expression "$aqt install-qt windows desktop $QtVersion win64_msvc2019_64 -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        }
    }
}

Write-Ok "ONNX Runtime $OnnxVersion (desktop: CMake downloads NuGet Microsoft.ML.OnnxRuntime into build-*/_deps/; Android: android\libs\onnxruntime-android-$OnnxVersion.aar)"

if (Get-Command python -ErrorAction SilentlyContinue) {
    Write-Ok "Python $(python --version 2>&1) (needed for aqt -Install, visual suite, coco-demo pack)"
} else {
    if ($Install) {
        Write-Miss 'Python' 'Install: winget install Python.Python.3.12'
        winget install -e --id Python.Python.3.12
    } else {
        Write-WarnMsg 'Python not on PATH (needed for aqtinstall, visual-test, coco-demo)'
    }
}

$needAndroid = ($Scope -eq 'all' -or $Scope -eq 'android')
if ($needAndroid) {
    Write-Host ''
    Write-Host 'Android'

    $javaHome = $env:JAVA_HOME
    if (-not $javaHome) {
        $candidates = @(
            'C:\Program Files\Eclipse Adoptium\jdk-17*',
            'C:\Program Files\Microsoft\jdk-17*',
            'C:\Program Files\Java\jdk-17*'
        )
        foreach ($pattern in $candidates) {
            $hit = Get-Item $pattern -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($hit) { $javaHome = $hit.FullName; break }
        }
    }
    if ($javaHome -and (Test-Path (Join-Path $javaHome 'bin\java.exe'))) {
        $env:JAVA_HOME = $javaHome
        $env:PATH = "$(Join-Path $javaHome 'bin');$env:PATH"
        $verLine = & "$javaHome\bin\java.exe" -version 2>&1 | Select-Object -First 1
        if ("$verLine" -match '"17') {
            Write-Ok "JDK 17 (JAVA_HOME=$javaHome)"
        } else {
            Write-Miss "JDK at $javaHome is not 17" 'Install: winget install EclipseAdoptium.Temurin.17.JDK'
        }
    } else {
        Write-Miss "JDK $JdkMajor" 'Install: winget install EclipseAdoptium.Temurin.17.JDK'
        if ($Install) { winget install -e --id EclipseAdoptium.Temurin.17.JDK }
    }

    if (Test-Path $AndroidSdkRoot) {
        Write-Ok "Android SDK root $AndroidSdkRoot"
    } else {
        Write-Miss "Android SDK root $AndroidSdkRoot" 'Set ANDROID_SDK_ROOT; install command-line tools from https://developer.android.com/studio#command-line-tools-only'
        if ($Install) { New-Item -ItemType Directory -Force -Path $AndroidSdkRoot | Out-Null }
    }

    $platform = Join-Path $AndroidSdkRoot "platforms\android-$AndroidTargetApi"
    if (Test-Path $platform) {
        Write-Ok "Android platform android-$AndroidTargetApi (min API $AndroidMinApi, target $AndroidTargetApi)"
    } else {
        Write-Miss "Android platform android-$AndroidTargetApi" "sdkmanager `"platforms;android-$AndroidTargetApi`""
    }

    $bt = Join-Path $AndroidSdkRoot "build-tools\$AndroidBuildTools"
    if (Test-Path $bt) {
        Write-Ok "Android build-tools $AndroidBuildTools"
    } else {
        Write-Miss "Android build-tools $AndroidBuildTools" "sdkmanager `"build-tools;$AndroidBuildTools`""
    }

    $ndk = if ($env:ANDROID_NDK) { $env:ANDROID_NDK } else { Join-Path $AndroidSdkRoot "ndk\$AndroidNdk" }
    if (Test-Path (Join-Path $ndk 'build\cmake\android.toolchain.cmake')) {
        Write-Ok "Android NDK $AndroidNdk at $ndk (Qt $QtVersion requires NDK r26)"
    } else {
        Write-Miss "Android NDK $AndroidNdk" "sdkmanager `"ndk;$AndroidNdk`""
    }

    if ($Install) {
        $sdkmanager = Get-Command sdkmanager -ErrorAction SilentlyContinue
        if (-not $sdkmanager) {
            $smCandidates = @(
                (Join-Path $AndroidSdkRoot 'cmdline-tools\latest\bin\sdkmanager.bat'),
                (Join-Path $AndroidSdkRoot 'cmdline-tools\bin\sdkmanager.bat')
            )
            foreach ($c in $smCandidates) {
                if (Test-Path $c) { $sdkmanager = $c; break }
            }
        }
        if ($sdkmanager) {
            Write-Host "Installing Android SDK packages into $AndroidSdkRoot …"
            $env:ANDROID_SDK_ROOT = $AndroidSdkRoot
            & $sdkmanager --sdk_root=$AndroidSdkRoot `
                'platform-tools' `
                "platforms;android-$AndroidTargetApi" `
                "build-tools;$AndroidBuildTools" `
                "ndk;$AndroidNdk"
        } else {
            Write-WarnMsg 'sdkmanager not found; install Android command-line tools first'
        }
    }

    $qtAndroid = Get-QtAndroidPrefix
    if ($qtAndroid) {
        Write-Ok "Qt $QtVersion Android (android_arm64_v8a) at $qtAndroid"
    } else {
        Write-Miss "Qt $QtVersion Android (android_arm64_v8a)" "aqt install-qt windows android $QtVersion android_arm64_v8a -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        if ($Install) {
            $aqt = Ensure-Aqt
            if ($aqt) {
                Invoke-Expression "$aqt install-qt windows android $QtVersion android_arm64_v8a -O `"$QtRoot`" -m $($AqtModules -join ' ')"
            }
        }
    }

    if (Test-Path (Join-Path $AndroidOpensslDir 'CMakeLists.txt')) {
        Write-Ok "android_openssl at $AndroidOpensslDir"
    } else {
        Write-Miss "android_openssl at $AndroidOpensslDir" "git clone https://github.com/KDAB/android_openssl.git `"$AndroidOpensslDir`""
        if ($Install) {
            New-Item -ItemType Directory -Force -Path (Split-Path $AndroidOpensslDir) | Out-Null
            git clone --depth 1 https://github.com/KDAB/android_openssl.git $AndroidOpensslDir
        }
    }

    $repoRoot = Resolve-Path (Join-Path $PSScriptRoot '..')
    $aar = Join-Path $repoRoot "android\libs\onnxruntime-android-$OnnxVersion.aar"
    if (Test-Path $aar) {
        Write-Ok "ONNX Runtime Android AAR in repo (android\libs\onnxruntime-android-$OnnxVersion.aar)"
    } else {
        Write-Miss "ONNX Runtime Android AAR missing from android\libs\"
    }
}

Write-Host ''
if ($script:Fail -eq 0) {
    Write-Host "All required dependencies for scope=$Scope are present ($script:Pass ok, $script:Warn warnings)."
    Write-Host 'Next: .\scripts\build.ps1 desktop   # or: .\scripts\build.ps1 android'
    exit 0
}

Write-Host "Missing $($script:Fail) required dependencies ($script:Pass ok, $script:Warn warnings)."
if (-not $Install) {
    Write-Host 'Fix with the install hints above, or: .\scripts\bootstrap.ps1 -Install'
}
exit 1
