# Check (and optionally install) dependencies for a Klamsy desktop + Android build on Windows.
#
# Usage:
#   .\scripts\bootstrap.ps1
#   .\scripts\bootstrap.ps1 -Install
#
# Env (optional):
#   QT_ROOT, ANDROID_SDK_ROOT, ANDROID_OPENSSL_DIR, JAVA_HOME, CMAKE_PREFIX_PATH, QT_ANDROID_PATH
#
# Desktop takes any Qt 6.5 or newer (MSVC x64 kit) from CMAKE_PREFIX_PATH, QT_ROOT,
# %USERPROFILE%\Qt or C:\Qt. Android needs exactly the Qt version in scripts\lib\toolchain.ps1,
# for both the desktop (host) and the Android kit.

[CmdletBinding()]
param(
    [switch]$Install,
    [ValidateSet('all', 'desktop', 'android')]
    [string]$Scope = 'all'
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'lib\toolchain.ps1')
$QtVersion = $KlamsyQtVersion
$CMakeMin = $KlamsyCMakeMin
$JdkMajor = $KlamsyJdkMajor
$AndroidTargetApi = $KlamsyAndroidTargetApi
$AndroidMinApi = $KlamsyAndroidMinApi
$AndroidBuildTools = $KlamsyAndroidBuildTools
$AndroidNdk = $KlamsyAndroidNdk
$OnnxVersion = $KlamsyOnnxVersion
$AqtModules = $KlamsyAqtModules
$QtArch = $KlamsyQtDesktopArch
$QtComponents = 'Quick Xml Multimedia Sql Core Concurrent Network LinguistTools Svg QuickShapesPrivate'

$QtRoot = if ($env:QT_ROOT) { $env:QT_ROOT } else { Join-Path $HOME 'Qt' }
# Android SDK: ANDROID_SDK_ROOT, ANDROID_HOME, then Android Studio's default (%LOCALAPPDATA%\Android\Sdk)
# and %USERPROFILE%\Android\Sdk; a new one goes into the first of those two.
$AndroidSdkCandidates = @()
if ($env:LOCALAPPDATA) { $AndroidSdkCandidates += (Join-Path $env:LOCALAPPDATA 'Android\Sdk') }
$AndroidSdkCandidates += (Join-Path $HOME 'Android\Sdk')
$AndroidSdkRoot = if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME } else {
    $found = $AndroidSdkCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if ($found) { $found } else { $AndroidSdkCandidates[0] }
}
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

# aqtinstall in its own venv (<repo>\.venv-aqt), from $KlamsyAqtSource (the same as CI).
$AqtVenv = Join-Path (Resolve-Path (Join-Path $PSScriptRoot '..')) '.venv-aqt'
function Ensure-Aqt {
    $aqtExe = Join-Path $AqtVenv 'Scripts\aqt.exe'
    if (Test-Path $aqtExe) { return "& `"$aqtExe`"" }
    if (-not $Install) { return $null }
    $py = Get-KlamsyPackPython
    if (-not $py) {
        Write-Host "  Python $KlamsyPackPython is needed to download Qt (winget install Python.Python.$KlamsyPackPython)"
        return $null
    }
    Write-Host "Installing aqtinstall into $AqtVenv …"
    & $py[0] $py[1] -m venv $AqtVenv
    if ($LASTEXITCODE -ne 0) { return $null }
    & (Join-Path $AqtVenv 'Scripts\python.exe') -m pip install -q $KlamsyAqtSource
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $aqtExe)) {
        Write-Host "  Could not install aqtinstall from $KlamsyAqtSource (needs git on PATH)"
        return $null
    }
    return "& `"$aqtExe`""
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

# MSVC x64 is the supported Windows toolchain for this project (Qt's msvc*_64 kits, CI).
$clTarget = Get-KlamsyClTarget
if ($clTarget -eq 'x64') {
    Write-Ok 'MSVC C++ compiler (cl, x64) on PATH'
} elseif ($clTarget) {
    Write-Miss "MSVC C++ compiler on PATH builds for $clTarget, not x64" 'Open "x64 Native Tools Command Prompt for VS 2022", or in PowerShell run: Enter-VsDevShell -Arch amd64 -HostArch amd64 (or Launch-VsDevShell.ps1 -Arch amd64)'
} else {
    Write-Miss 'MSVC C++ compiler (cl)' 'Install Visual Studio 2022 Build Tools with the Desktop C++ workload, then open "x64 Native Tools Command Prompt for VS 2022"'
}

$qtDesktop = Find-KlamsyQtDesktop
if ($qtDesktop) {
    $missing = Test-QtComponents $qtDesktop
    if ($missing.Count -eq 0) {
        Write-Ok "Qt $(Get-KlamsyQtVersion $qtDesktop) desktop at $qtDesktop (need >= $KlamsyQtDesktopMin)"
        Write-Ok "Qt modules: $QtComponents"
    } else {
        Write-Miss "Qt desktop missing modules: $($missing -join ' ')" "aqt install-qt windows desktop $QtVersion $QtArch -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        if ($Install) {
            $aqt = Ensure-Aqt
            if ($aqt) {
                Invoke-Expression "$aqt install-qt windows desktop $QtVersion $QtArch -O `"$QtRoot`" -m $($AqtModules -join ' ')"
            }
        }
    }
} else {
    Write-Miss "Qt $KlamsyQtDesktopMin or newer, desktop MSVC x64 (looked in CMAKE_PREFIX_PATH, QT_HOST_PATH, $((Get-KlamsyQtRoots) -join ', '))" "Install: pip install aqtinstall; aqt install-qt windows desktop $QtVersion $QtArch -O `"$QtRoot`" -m $($AqtModules -join ' ')"
    if ($Install -and ($Scope -eq 'all' -or $Scope -eq 'desktop' -or $Scope -eq 'android')) {
        $aqt = Ensure-Aqt
        if ($aqt) {
            Invoke-Expression "$aqt install-qt windows desktop $QtVersion $QtArch -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        }
    }
}

Write-Ok "ONNX Runtime $OnnxVersion (desktop: CMake downloads NuGet Microsoft.ML.OnnxRuntime into build-*/_deps/; Android: android\libs\onnxruntime-android-$OnnxVersion.aar)"

if (Get-KlamsyPackPython) {
    Write-Ok "Python $KlamsyPackPython (py -$KlamsyPackPython; for aqtinstall and the coco-demo model pack)"
} else {
    if ($Install) {
        Write-Miss "Python $KlamsyPackPython" "Install: winget install Python.Python.$KlamsyPackPython"
        winget install -e --id "Python.Python.$KlamsyPackPython"
    } else {
        Write-WarnMsg "Python $KlamsyPackPython not found by the py launcher (the model pack's PyTorch has no wheels for newer Python yet). Install: winget install Python.Python.$KlamsyPackPython"
    }
}

$needAndroid = ($Scope -eq 'all' -or $Scope -eq 'android')
if ($needAndroid) {
    Write-Host ''
    Write-Host 'Android'

    $javaHome = $env:JAVA_HOME
    if (-not $javaHome) {
        $candidates = @(
            "C:\Program Files\Eclipse Adoptium\jdk-$JdkMajor*",
            "C:\Program Files\Microsoft\jdk-$JdkMajor*",
            "C:\Program Files\Java\jdk-$JdkMajor*"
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
        if ("$verLine" -match "`"$JdkMajor") {
            Write-Ok "JDK $JdkMajor (JAVA_HOME=$javaHome)"
        } else {
            Write-Miss "JDK at $javaHome is not $JdkMajor" "Install: winget install EclipseAdoptium.Temurin.$JdkMajor.JDK, then set JAVA_HOME to it"
        }
    } else {
        Write-Miss "JDK $JdkMajor" "Install: winget install EclipseAdoptium.Temurin.$JdkMajor.JDK"
        if ($Install) { winget install -e --id "EclipseAdoptium.Temurin.$JdkMajor.JDK" }
    }

    if (Test-Path $AndroidSdkRoot) {
        Write-Ok "Android SDK root $AndroidSdkRoot"
    } else {
        Write-Miss "Android SDK: none found (looked in ANDROID_SDK_ROOT, ANDROID_HOME, $($AndroidSdkCandidates -join ', '))" 'If you have one elsewhere: $env:ANDROID_SDK_ROOT = "D:\path\to\sdk", then run this again. Otherwise install the command-line tools: https://developer.android.com/studio#command-line-tools-only'
        if ($Install) {
            Write-Host "  A new Android SDK goes into $AndroidSdkRoot (set ANDROID_SDK_ROOT first for another folder)"
            New-Item -ItemType Directory -Force -Path $AndroidSdkRoot | Out-Null
        }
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
        Write-Ok "Android NDK $AndroidNdk at $ndk (the NDK Qt $QtVersion is built with)"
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

    # The host Qt of an Android build must be the same version as the Android Qt.
    $qtHost = Find-KlamsyQtDesktop -Exact
    if ($qtHost) {
        Write-Ok "Qt $QtVersion desktop as the Android host Qt at $qtHost"
    } else {
        Write-Miss "Qt $QtVersion desktop (host Qt for Android; Android builds use exactly this version)" "aqt install-qt windows desktop $QtVersion $QtArch -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        if ($Install) {
            $aqt = Ensure-Aqt
            if ($aqt) {
                Invoke-Expression "$aqt install-qt windows desktop $QtVersion $QtArch -O `"$QtRoot`" -m $($AqtModules -join ' ')"
            }
        }
    }

    $qtAndroid = Find-KlamsyQtAndroid
    if ($qtAndroid) {
        Write-Ok "Qt $QtVersion Android (android_arm64_v8a) at $qtAndroid"
    } else {
        Write-Miss "Qt $QtVersion Android (android_arm64_v8a)" "aqt install-qt all_os android $QtVersion android_arm64_v8a -O `"$QtRoot`" -m $($AqtModules -join ' ')"
        if ($Install) {
            $aqt = Ensure-Aqt
            if ($aqt) {
                Invoke-Expression "$aqt install-qt all_os android $QtVersion android_arm64_v8a -O `"$QtRoot`" -m $($AqtModules -join ' ')"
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
