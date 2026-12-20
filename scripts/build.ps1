# Configure and build Klamsy for desktop or Android on Windows.
#
# Usage:
#   .\scripts\build.ps1 desktop [-Release]
#   .\scripts\build.ps1 android [-Release]
#
# Env (optional): QT_ROOT, CMAKE_PREFIX_PATH, QT_HOST_PATH, QT_ANDROID_PATH,
#   ANDROID_SDK_ROOT, ANDROID_NDK, ANDROID_OPENSSL_DIR, JAVA_HOME, BRAND_DIR
#
# Output dirs: build-desktop / build-android for the default brand (see
# CMakePresets.json); build-<brand>-desktop / build-<brand>-android for another
# BRAND_DIR, since one build directory keeps the brand it was configured with.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet('desktop', 'android')]
    [string]$Target,

    [switch]$Release
)

$ErrorActionPreference = 'Stop'

$QtVersion = '6.7.3'
$AndroidMinApi = 24
$AndroidNdkVersion = '26.1.10909125'
$JdkMajor = 17

$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot '..')
$QtRoot = if ($env:QT_ROOT) { $env:QT_ROOT } else { Join-Path $HOME 'Qt' }
$BrandDir = if ($env:BRAND_DIR) { $env:BRAND_DIR } else { 'brand/klamsy' }
$BuildType = if ($Release) { 'Release' } else { 'Debug' }
$env:BRAND_DIR = $BrandDir

function Get-QtDesktopPrefix {
    if ($env:CMAKE_PREFIX_PATH -and (Test-Path (Join-Path $env:CMAKE_PREFIX_PATH 'lib\cmake\Qt6\Qt6Config.cmake'))) {
        return $env:CMAKE_PREFIX_PATH
    }
    if ($env:QT_HOST_PATH -and (Test-Path (Join-Path $env:QT_HOST_PATH 'lib\cmake\Qt6\Qt6Config.cmake'))) {
        if ($env:QT_HOST_PATH -notmatch 'android') { return $env:QT_HOST_PATH }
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

function Get-AndroidSdk {
    if ($env:ANDROID_SDK_ROOT) { return $env:ANDROID_SDK_ROOT }
    if ($env:ANDROID_HOME) { return $env:ANDROID_HOME }
    return (Join-Path $HOME 'Android\Sdk')
}

function Get-AndroidNdk([string]$Sdk) {
    if ($env:ANDROID_NDK -and (Test-Path (Join-Path $env:ANDROID_NDK 'build\cmake\android.toolchain.cmake'))) {
        return $env:ANDROID_NDK
    }
    if ($env:ANDROID_NDK_ROOT -and (Test-Path (Join-Path $env:ANDROID_NDK_ROOT 'build\cmake\android.toolchain.cmake'))) {
        return $env:ANDROID_NDK_ROOT
    }
    $candidate = Join-Path $Sdk "ndk\$AndroidNdkVersion"
    if (Test-Path (Join-Path $candidate 'build\cmake\android.toolchain.cmake')) { return $candidate }
    return $null
}

# PowerShell does not stop on a failed native command, so every cmake call goes through here
function Invoke-CMake {
    & cmake @args
    if ($LASTEXITCODE -ne 0) { throw "cmake $($args -join ' ') failed with exit code $LASTEXITCODE" }
}

# CMake that reads CMakePresets.json (schema version 2)
$CMakePresetsMinVersion = [version]'3.20'
function Test-CMakeReadsPresets {
    $line = (& cmake --version | Select-Object -First 1)
    if ($line -match '(\d+)\.(\d+)') {
        return ([version]"$($Matches[1]).$($Matches[2])") -ge $CMakePresetsMinVersion
    }
    return $false
}

$BrandName = Split-Path -Leaf $BrandDir
$DirPrefix = if ($BrandName -eq 'klamsy') { 'build' } else { "build-$BrandName" }

# The presets write to build-desktop / build-android, which belong to the default brand
$UsePresets = (Test-Path (Join-Path $RepoRoot 'CMakePresets.json')) `
    -and ($DirPrefix -eq 'build') `
    -and [bool](Get-Command ninja -ErrorAction SilentlyContinue) `
    -and (Test-CMakeReadsPresets)

# A build directory configured for another brand cannot be reused (cmake/Brand.cmake)
# The build packages the brand's packs/ folder only when it has manifest.json.
function Write-NoPackWarning {
    $packDir = if ([System.IO.Path]::IsPathRooted($BrandDir)) { Join-Path $BrandDir 'packs' } else { Join-Path $RepoRoot "$BrandDir\packs" }
    if (Test-Path (Join-Path $packDir 'manifest.json')) { return }
    Write-Warning @"
no model pack in $BrandDir/packs (manifest.json not found).
The app will build and run, but recognition finds nothing until a pack is added.
Build the COCO demo pack (80 everyday objects) with Python 3.10+:
  py -3.12 -m venv .venv-coco; .\.venv-coco\Scripts\Activate.ps1
  pip install -r packs/coco-demo/requirements.txt
  python packs/coco-demo/make_pack.py $BrandDir/packs --force
"@
}

function Assert-BuildDirBrand([string]$Dir) {
    $cache = Join-Path $Dir 'CMakeCache.txt'
    if (-not (Test-Path $cache)) { return }
    $line = Select-String -Path $cache -Pattern '^BRAND_DIR:[A-Z]*=(.*)$' | Select-Object -First 1
    if (-not $line) { return }
    $cached = $line.Matches[0].Groups[1].Value
    if ((Split-Path -Leaf $cached) -ne $BrandName) {
        throw "$Dir was configured for $cached, not $BrandDir. Delete it, or build this brand into its own directory."
    }
}

$GenArgs = @()
if (Get-Command ninja -ErrorAction SilentlyContinue) {
    $GenArgs = @('-G', 'Ninja')
}

if ($Target -eq 'desktop') {
    $BuildDir = Join-Path $RepoRoot "$DirPrefix-desktop"
    Assert-BuildDirBrand $BuildDir
    $QtDesktop = Get-QtDesktopPrefix
    if (-not $QtDesktop) { throw "Qt $QtVersion desktop not found. Run .\scripts\bootstrap.ps1" }
    $env:CMAKE_PREFIX_PATH = $QtDesktop
    $env:QT_HOST_PATH = $QtDesktop

    Write-NoPackWarning
    Write-Host "Configuring desktop → $BuildDir (brand=$BrandDir, $BuildType)"
    Write-Host "  CMAKE_PREFIX_PATH=$QtDesktop"

    $preset = if ($Release) { 'desktop-release' } else { 'desktop' }
    if ($UsePresets) {
        Push-Location $RepoRoot
        try {
            Invoke-CMake -S $RepoRoot --preset $preset
        } finally {
            Pop-Location
        }
    } else {
        Invoke-CMake -S $RepoRoot -B $BuildDir @GenArgs `
            "-DCMAKE_PREFIX_PATH=$QtDesktop" `
            "-DCMAKE_BUILD_TYPE=$BuildType" `
            "-DBRAND_DIR=$BrandDir"
    }

    # --config picks Debug/Release with a multi-config generator (Visual Studio)
    Invoke-CMake --build $BuildDir --config $BuildType --parallel
    Write-Host ''
    Write-Host 'Desktop build OK.'
    $exe = Join-Path $BuildDir 'bin\klamsy.exe'
    if (Test-Path $exe) {
        Write-Host "  Run: $exe"
    } else {
        Write-Host "  Binaries: $(Join-Path $BuildDir 'bin')"
    }
    exit 0
}

# Android
$BuildDir = Join-Path $RepoRoot "$DirPrefix-android"
Assert-BuildDirBrand $BuildDir
$QtAndroid = Get-QtAndroidPrefix
$QtHost = Get-QtDesktopPrefix
$Sdk = Get-AndroidSdk
$Ndk = Get-AndroidNdk $Sdk
$Openssl = if ($env:ANDROID_OPENSSL_DIR) { $env:ANDROID_OPENSSL_DIR } else { Join-Path $HOME 'android_openssl' }
$JavaHome = $env:JAVA_HOME

if (-not $QtAndroid) { throw "Qt Android $QtVersion not found. Run .\scripts\bootstrap.ps1" }
if (-not $QtHost) { throw "Qt host (desktop) $QtVersion not found. Run .\scripts\bootstrap.ps1" }
if (-not $Ndk) { throw "Android NDK $AndroidNdkVersion not found. Run .\scripts\bootstrap.ps1" }
if (-not (Test-Path $Sdk)) { throw "ANDROID_SDK_ROOT not found: $Sdk" }
if (-not (Test-Path (Join-Path $Openssl 'CMakeLists.txt'))) {
    throw "android_openssl not found at $Openssl (git clone https://github.com/KDAB/android_openssl.git)"
}
if (-not $JavaHome) { throw "JAVA_HOME not set (need JDK $JdkMajor). Run .\scripts\bootstrap.ps1" }

$env:JAVA_HOME = $JavaHome
$env:PATH = "$(Join-Path $JavaHome 'bin');$env:PATH"
$env:ANDROID_SDK_ROOT = $Sdk
$env:ANDROID_HOME = $Sdk
$env:ANDROID_NDK = $Ndk
$env:ANDROID_NDK_ROOT = $Ndk
$env:QT_HOST_PATH = $QtHost
$env:QT_ANDROID_PATH = $QtAndroid
$env:ANDROID_OPENSSL_DIR = $Openssl

Write-NoPackWarning
Write-Host "Configuring android → $BuildDir (brand=$BrandDir, $BuildType)"
Write-Host "  QT_ANDROID_PATH=$QtAndroid"
Write-Host "  QT_HOST_PATH=$QtHost"
Write-Host "  ANDROID_SDK_ROOT=$Sdk"
Write-Host "  ANDROID_NDK=$Ndk"
Write-Host "  ANDROID_OPENSSL_DIR=$Openssl"
Write-Host "  JAVA_HOME=$JavaHome"

$preset = if ($Release) { 'android-release' } else { 'android' }
if ($UsePresets) {
    Push-Location $RepoRoot
    try {
        Invoke-CMake -S $RepoRoot --preset $preset
    } finally {
        Pop-Location
    }
} else {
    Invoke-CMake -S $RepoRoot -B $BuildDir @GenArgs `
        "-DCMAKE_TOOLCHAIN_FILE=$Ndk\build\cmake\android.toolchain.cmake" `
        "-DANDROID_PLATFORM=android-$AndroidMinApi" `
        '-DANDROID_ABI=arm64-v8a' `
        "-DANDROID_SDK_ROOT=$Sdk" `
        "-DCMAKE_PREFIX_PATH=$QtAndroid" `
        "-DQT_HOST_PATH=$QtHost" `
        "-DANDROID_OPENSSL_DIR=$Openssl" `
        '-DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH' `
        "-DCMAKE_BUILD_TYPE=$BuildType" `
        "-DBRAND_DIR=$BrandDir"
}

Invoke-CMake --build $BuildDir --config $BuildType --parallel
Invoke-CMake --build $BuildDir --config $BuildType --target apk --parallel

if ($Release) {
    $Apk = Join-Path $BuildDir 'android-build\build\outputs\apk\release\android-build-release-unsigned.apk'
    Write-Host ''
    Write-Host 'Android Release APK (unsigned):'
    Write-Host "  $Apk"
    Write-Host 'Sign / ship with scripts/make-release.sh (maintainer tree) or your own keystore.'
} else {
    $Apk = Join-Path $BuildDir 'android-build\build\outputs\apk\debug\android-build-debug.apk'
    Write-Host ''
    Write-Host 'Android Debug APK:'
    Write-Host "  $Apk"
    Write-Host "Install: adb install -r `"$Apk`""
}

if (-not (Test-Path $Apk)) { throw "APK not found at $Apk" }
