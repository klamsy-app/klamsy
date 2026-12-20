# Shared toolchain constants and detection for the Windows scripts (bootstrap.ps1, build.ps1,
# setup-and-build.ps1). Dot-source it; it defines variables and functions only.
# The values match scripts/lib/toolchain.sh and .github/workflows/build.yml.

$KlamsyQtVersion = '6.12.1'          # exact version for Android builds (host Qt + Android Qt)
$KlamsyQtDesktopMin = '6.8'          # desktop builds take any Qt 6 at or above this (previous LTS)
$KlamsyCMakeMin = '3.18'
$KlamsyJdkMajor = 21
$KlamsyAndroidMinApi = 28
$KlamsyAndroidTargetApi = 36
$KlamsyAndroidBuildTools = '36.0.0'
$KlamsyAndroidNdk = '30.0.16248370'
$KlamsyOnnxVersion = '1.16.3'
# torch in packs/coco-demo/requirements.txt has wheels for this Python on Windows; newer
# releases (3.14) have none yet.
$KlamsyPackPython = '3.12'
$KlamsyAqtModules = @('qtmultimedia')   # Qt SVG is part of the base kit in Qt 6
# The aqtinstall release (3.3.0) cannot find Qt 6.11+ for Windows or Android; this commit can.
$KlamsyAqtSource = 'git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4'
$KlamsyQtDesktopArch = 'win64_msvc2022_64'
$KlamsyQtDesktopDir = 'msvc2022_64'

function Get-KlamsyQtRoots {
    $roots = @()
    if ($env:QT_ROOT) { $roots += $env:QT_ROOT }
    $roots += (Join-Path $HOME 'Qt')
    $roots += 'C:\Qt'
    return $roots | Where-Object { Test-Path $_ } | Select-Object -Unique
}

# Directory that holds Qt6\Qt6Config.cmake under a Qt prefix, or $null.
function Get-KlamsyQtCMakeDir([string]$Prefix) {
    if (-not $Prefix) { return $null }
    $dir = Join-Path $Prefix 'lib\cmake'
    if (Test-Path (Join-Path $dir 'Qt6\Qt6Config.cmake')) { return $dir }
    return $null
}

# Qt version of a prefix, or $null. Qt6ConfigVersion.cmake sets PACKAGE_VERSION itself in some
# builds and includes Qt6ConfigVersionImpl.cmake, which sets it, in others (the Qt online installer).
function Get-KlamsyQtVersion([string]$Prefix) {
    $dir = Get-KlamsyQtCMakeDir $Prefix
    if (-not $dir) { return $null }
    foreach ($name in @('Qt6ConfigVersionImpl.cmake', 'Qt6ConfigVersion.cmake')) {
        $file = Join-Path $dir "Qt6\$name"
        if (-not (Test-Path $file)) { continue }
        $m = Select-String -Path $file -Pattern 'set\(PACKAGE_VERSION "([0-9.]+)"\)' | Select-Object -First 1
        if ($m) { return $m.Matches[0].Groups[1].Value }
    }
    return $null
}

function Test-KlamsyVersionAtLeast([string]$Have, [string]$Need) {
    try { return ([version]$Have -ge [version]$Need) } catch { return $false }
}

function Test-KlamsyQtUsable([string]$Prefix, [switch]$Exact) {
    $ver = Get-KlamsyQtVersion $Prefix
    if (-not $ver) { return $false }
    if ($Exact) { return ($ver -eq $KlamsyQtVersion) }
    return ($ver.StartsWith('6.') -and (Test-KlamsyVersionAtLeast $ver $KlamsyQtDesktopMin))
}

# Desktop (MSVC x64) Qt prefix. -Exact: only $KlamsyQtVersion (the host Qt of an Android build).
# Otherwise any Qt 6.5+: CMAKE_PREFIX_PATH, QT_HOST_PATH, then the newest msvc*_64 kit under
# QT_ROOT, %USERPROFILE%\Qt and C:\Qt.
function Find-KlamsyQtDesktop([switch]$Exact) {
    foreach ($p in @($env:CMAKE_PREFIX_PATH, $env:QT_HOST_PATH)) {
        if ($p -and $p -notmatch 'android' -and (Test-KlamsyQtUsable $p -Exact:$Exact)) { return $p }
    }
    $best = $null
    $bestVer = $null
    foreach ($root in Get-KlamsyQtRoots) {
        foreach ($verDir in Get-ChildItem -Path $root -Directory -Filter '6.*' -ErrorAction SilentlyContinue) {
            foreach ($kit in @('msvc2022_64', 'msvc2019_64')) {
                $prefix = Join-Path $verDir.FullName $kit
                if (-not (Test-KlamsyQtUsable $prefix -Exact:$Exact)) { continue }
                $ver = Get-KlamsyQtVersion $prefix
                if (-not $bestVer -or ([version]$ver -gt [version]$bestVer)) {
                    $best = $prefix
                    $bestVer = $ver
                }
            }
        }
    }
    return $best
}

function Find-KlamsyQtAndroid {
    if ($env:QT_ANDROID_PATH -and (Test-KlamsyQtUsable $env:QT_ANDROID_PATH -Exact)) { return $env:QT_ANDROID_PATH }
    foreach ($root in Get-KlamsyQtRoots) {
        $prefix = Join-Path $root "$KlamsyQtVersion\android_arm64_v8a"
        if (Test-KlamsyQtUsable $prefix -Exact) { return $prefix }
    }
    return $null
}

# Target architecture of the cl.exe on PATH ('x64', 'x86', 'arm64'), or $null when there is none.
# A plain "Developer PowerShell for VS" often puts the x86 compiler first; Qt's msvc*_64 kits need x64.
function Get-KlamsyClTarget {
    $cl = Get-Command cl -ErrorAction SilentlyContinue
    if (-not $cl) { return $null }
    if ($env:VSCMD_ARG_TGT_ARCH) { return $env:VSCMD_ARG_TGT_ARCH.ToLower() }
    return (Split-Path (Split-Path $cl.Source -Parent) -Leaf).ToLower()
}

# Command for the pack's Python (py launcher with $KlamsyPackPython), or $null.
function Get-KlamsyPackPython {
    if (Get-Command py -ErrorAction SilentlyContinue) {
        & py "-$KlamsyPackPython" -c 'import sys' 2>$null
        if ($LASTEXITCODE -eq 0) { return @('py', "-$KlamsyPackPython") }
    }
    return $null
}
