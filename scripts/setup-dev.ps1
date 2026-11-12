<#
.SYNOPSIS
    Installs the Windows toolchain SuperCompare needs (CMake, Ninja, Qt 6.8).

.DESCRIPTION
    Idempotent: every step checks before installing. The Visual Studio C++
    Build Tools step is NOT automated on purpose - it needs an elevated shell
    and downloads several GB, so the script prints the exact command instead.

    Run it from an ordinary PowerShell window; restart the shell afterwards so
    PATH changes take effect.

.PARAMETER QtVersion
    Qt version to install through aqtinstall. Default 6.8.3 (LGPL, 6.8 LTS line).

.PARAMETER QtRoot
    Directory aqtinstall installs into. Default C:\Qt.

.EXAMPLE
    .\scripts\setup-dev.ps1

.EXAMPLE
    .\scripts\setup-dev.ps1 -SkipQt
#>
[CmdletBinding()]
param(
    [string]$QtVersion = '6.8.3',
    [string]$QtRoot = 'C:\Qt',
    [switch]$SkipCMake,
    [switch]$SkipQt
)

$ErrorActionPreference = 'Stop'

function Test-Command([string]$Name) {
    return [bool](Get-Command $Name -ErrorAction SilentlyContinue)
}

function Install-WingetPackage([string]$Id) {
    if (-not (Test-Command 'winget')) {
        throw "winget not found. Install 'App Installer' from the Microsoft Store, then re-run."
    }
    Write-Host "  winget install $Id" -ForegroundColor Cyan
    & winget install --id $Id -e --accept-package-agreements --accept-source-agreements --silent
    if ($LASTEXITCODE -ne 0) {
        throw "winget failed for $Id (exit code $LASTEXITCODE)"
    }
}

Write-Host "SuperCompare dev setup" -ForegroundColor Green
Write-Host ""

# ---- 1. Visual Studio C++ Build Tools (manual, elevated) -------------------
if (Test-Command 'cl') {
    Write-Host "[1/4] MSVC                  already available" -ForegroundColor DarkGray
} else {
    Write-Host "[1/4] MSVC                  NOT installed - run this in an ADMIN shell:" -ForegroundColor Yellow
    Write-Host ""
    Write-Host '        winget install --id Microsoft.VisualStudio.2022.BuildTools -e `'
    Write-Host '          --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"'
    Write-Host ""
    Write-Host "      (or install 'Desktop development with C++' from the Visual Studio Installer)"
    Write-Host ""
}

# ---- 2. CMake -------------------------------------------------------------
if ($SkipCMake) {
    Write-Host "[2/4] CMake                 skipped" -ForegroundColor DarkGray
} elseif (Test-Command 'cmake') {
    Write-Host ("[2/4] CMake                 " + (cmake --version | Select-Object -First 1)) -ForegroundColor DarkGray
} else {
    Write-Host "[2/4] CMake                 installing"
    Install-WingetPackage 'Kitware.CMake'
}

# ---- 3. Ninja -------------------------------------------------------------
if (Test-Command 'ninja') {
    Write-Host ("[3/4] Ninja                 " + (ninja --version)) -ForegroundColor DarkGray
} else {
    Write-Host "[3/4] Ninja                 installing"
    Install-WingetPackage 'Ninja-build.Ninja'
}

# ---- 4. Qt 6.8 via aqtinstall --------------------------------------------
$qtDir = Join-Path $QtRoot "$QtVersion\msvc2022_64"
if ($SkipQt) {
    Write-Host "[4/4] Qt $QtVersion          skipped" -ForegroundColor DarkGray
} elseif (Test-Path $qtDir) {
    Write-Host "[4/4] Qt $QtVersion          already at $qtDir" -ForegroundColor DarkGray
} else {
    if (-not (Test-Command 'python')) {
        throw "python not found. Install Python 3.10+ (aqtinstall runs on it)."
    }
    Write-Host "[4/4] Qt $QtVersion          installing into $QtRoot (several hundred MB)"
    & python -m pip install --user --upgrade aqtinstall
    if ($LASTEXITCODE -ne 0) { throw "pip install aqtinstall failed" }

    & python -m aqt install-qt windows desktop $QtVersion win64_msvc2022_64 -O $QtRoot
    if ($LASTEXITCODE -ne 0) { throw "aqt install-qt failed" }
}

Write-Host ""
Write-Host "Next steps (open a NEW shell first):" -ForegroundColor Green
Write-Host ""
Write-Host '  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug `'
Write-Host "        -DCMAKE_PREFIX_PATH=`"$qtDir`""
Write-Host "  cmake --build build"
Write-Host "  ctest --test-dir build --output-on-failure"
Write-Host ""
Write-Host "Without Qt (core + CLI + tests only):" -ForegroundColor DarkGray
Write-Host '  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug'
