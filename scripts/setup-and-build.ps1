# Set up everything a Klamsy build needs and build it, with one command (Windows).
# Run from a VS Developer PowerShell (cl on PATH).
#
# Usage:
#   .\scripts\setup-and-build.ps1 desktop [-Release] [-Yes]
#   .\scripts\setup-and-build.ps1 android [-Release] [-Yes]
#
# Steps, stopping with a message at the first one that fails:
#   1. check the toolchain (scripts\bootstrap.ps1);
#   2. show what is missing and where it would go, ask once, then install it
#      (scripts\bootstrap.ps1 -Install) and build the COCO demo model pack if the brand has none;
#   3. build the app (scripts\build.ps1).
#
# -Yes  install without asking.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [ValidateSet('desktop', 'android')]
    [string]$Target,

    [switch]$Release,
    [switch]$Yes
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'lib\toolchain.ps1')
$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot '..')
$BrandDir = if ($env:BRAND_DIR) { $env:BRAND_DIR } else { 'brand/klamsy' }
$PackDir = if ([System.IO.Path]::IsPathRooted($BrandDir)) { Join-Path $BrandDir 'packs' } else { Join-Path $RepoRoot "$BrandDir\packs" }
$Venv = Join-Path $RepoRoot '.venv-coco'
$QtRoot = if ($env:QT_ROOT) { $env:QT_ROOT } else { Join-Path $HOME 'Qt' }
$AndroidSdkRoot = if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME } else {
    $found = @((Join-Path $env:LOCALAPPDATA 'Android\Sdk'), (Join-Path $HOME 'Android\Sdk')) | Where-Object { Test-Path $_ } | Select-Object -First 1
    if ($found) { $found } else { Join-Path $env:LOCALAPPDATA 'Android\Sdk' }
}

# What step 2 would install, from the same checks bootstrap.ps1 makes. Each line names the
# item and where it goes.
function Get-InstallPlan {
    $plan = @()
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    if (-not $cmake) {
        $plan += '  CMake:              through winget (Kitware.CMake)'
    } else {
        $cmakeVer = (cmake --version | Select-Object -First 1) -replace '.* ([0-9.]+).*', '$1'
        if (-not (Test-KlamsyVersionAtLeast $cmakeVer $KlamsyCMakeMin)) {
            $plan += "  CMake:              newer than $cmakeVer, through winget (Kitware.CMake)"
        }
    }
    if (-not (Get-Command ninja -ErrorAction SilentlyContinue)) {
        $plan += '  Ninja:              through winget (Ninja-build.Ninja)'
    }
    $needPython = -not (Get-KlamsyPackPython)
    if ($needPython) {
        $plan += "  Python ${KlamsyPackPython}:        through winget (Python.Python.$KlamsyPackPython)"
    }
    $needQt = @()
    if (-not (Find-KlamsyQtDesktop)) { $needQt += "desktop ($KlamsyQtDesktopArch)" }
    if ($Target -eq 'android') {
        if (-not (Find-KlamsyQtDesktop -Exact) -and $needQt.Count -eq 0) { $needQt += "desktop ($KlamsyQtDesktopArch, host for Android)" }
        if (-not (Find-KlamsyQtAndroid)) { $needQt += 'android_arm64_v8a' }
    }
    if ($needQt.Count -gt 0) {
        $aqtReady = Test-Path (Join-Path $RepoRoot '.venv-aqt\Scripts\aqt.exe')
        $plan += "  Qt ${KlamsyQtVersion}:         $($needQt -join ', ') into $QtRoot   (QT_ROOT)"
        if (-not $aqtReady) { $plan += "  aqtinstall:         into $(Join-Path $RepoRoot '.venv-aqt') (needs git), to download Qt" }
    }
    if ($Target -eq 'android') {
        $plan += "  Android SDK, NDK:   missing packages into $AndroidSdkRoot   (ANDROID_SDK_ROOT)"
        $plan += "  JDK ${KlamsyJdkMajor}, android_openssl: when missing (winget; git clone)"
    }
    return $plan
}

function Write-Step([int]$Number, [string]$Text) {
    Write-Host ''
    Write-Host "==> [$Number/3] $Text"
}

function Stop-At([int]$Number, [string]$Reason, [string]$Hint) {
    Write-Host ''
    Write-Host "Stopped at step ${Number}: $Reason" -ForegroundColor Red
    if ($Hint) { Write-Host $Hint }
    exit 1
}

function Test-Pack { Test-Path (Join-Path $PackDir 'manifest.json') }

function Invoke-Bootstrap([switch]$WithInstall) {
    $bootstrapArgs = @{ Scope = $Target }
    if ($WithInstall) { $bootstrapArgs.Install = $true }
    try {
        # Out-Host keeps installer output on screen instead of in this function's result.
        & (Join-Path $PSScriptRoot 'bootstrap.ps1') @bootstrapArgs | Out-Host
    } catch {
        Write-Host $_ -ForegroundColor Red
        return $false
    }
    return ($LASTEXITCODE -eq 0)
}

Write-Step 1 "Checking the toolchain for $Target"
$toolchainOk = Invoke-Bootstrap
$packOk = Test-Pack

Write-Step 2 'Installing what is missing'
if ($toolchainOk -and $packOk) {
    Write-Host 'Nothing to install.'
} else {
    if (-not $toolchainOk -and (Get-KlamsyClTarget) -ne 'x64') {
        Stop-At 2 'no x64 MSVC compiler on PATH' 'Open "x64 Native Tools Command Prompt for VS 2022" (or run Enter-VsDevShell with -Arch amd64), then run this script again. This script cannot install Visual Studio for you.'
    }
    Write-Host 'This step would install:'
    if (-not $toolchainOk) {
        Get-InstallPlan | ForEach-Object { Write-Host $_ }
    }
    if (-not $packOk) {
        Write-Host "  Model pack:         $PackDir"
        Write-Host "  Python venv:        $Venv   (large download: PyTorch and the model checkpoint)"
    }
    Write-Host 'Only the items reported as missing above are installed. To use other folders, set the'
    Write-Host 'variables in brackets and run this script again.'
    if (-not $Yes) {
        $answer = Read-Host 'Install these now? [y/N]'
        if ($answer -notmatch '^(y|yes)$') {
            Stop-At 2 'nothing was installed' 'Install the missing items by hand with the hints in step 1, then run this script again.'
        }
    }
    if (-not $toolchainOk) {
        if (-not (Invoke-Bootstrap -WithInstall)) {
            Stop-At 2 'the toolchain is still incomplete' 'See the [MISS] lines above for what is left and how to install it.'
        }
    }
    if (-not (Test-Pack)) {
        Write-Host "Building the COCO demo pack into $PackDir (venv: $Venv) ..."
        $venvPython = Join-Path $Venv 'Scripts\python.exe'
        if (-not (Test-Path $venvPython)) {
            # PyTorch for the pack has no wheels for the newest Python, so use $KlamsyPackPython.
            $py = Get-KlamsyPackPython
            if (-not $py) { Stop-At 2 "Python $KlamsyPackPython not found" "Install it (winget install Python.Python.$KlamsyPackPython) and run this script again." }
            & $py[0] $py[1] -m venv $Venv
            if ($LASTEXITCODE -ne 0) { Stop-At 2 'could not create the Python venv' "See the output above; the venv needs Python $KlamsyPackPython." }
        }
        & $venvPython -m pip install -q --upgrade pip
        & $venvPython -m pip install -q -r (Join-Path $RepoRoot 'packs\coco-demo\requirements.txt')
        if ($LASTEXITCODE -ne 0) { Stop-At 2 'could not install the Python packages for the model pack' 'See the pip output above.' }
        Push-Location $RepoRoot
        try {
            & $venvPython 'packs\coco-demo\make_pack.py' $PackDir --force
        } finally {
            Pop-Location
        }
        if ($LASTEXITCODE -ne 0) { Stop-At 2 'the model pack could not be built' 'See the Python output above; packs\coco-demo\README.md has the manual steps.' }
    }
}

Write-Step 3 "Building Klamsy ($Target)"
$buildArgs = @{ Target = $Target }
if ($Release) { $buildArgs.Release = $true }
try {
    & (Join-Path $PSScriptRoot 'build.ps1') @buildArgs
} catch {
    Write-Host $_ -ForegroundColor Red
    Stop-At 3 'the build failed' 'See the compiler or CMake output above; BUILDING.md lists common fixes.'
}

Write-Host ''
Write-Host "Done: Klamsy for $Target is built (the path is printed above)."
