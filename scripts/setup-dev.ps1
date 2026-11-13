<#
.SYNOPSIS
    Installs the Windows toolchain SuperCompare needs.

.DESCRIPTION
    Everything here is user-scoped and needs no administrator rights:

      - CMake  : portable zip into D:\Tools\cmake
      - Ninja  : single binary into D:\Tools\ninja
      - Qt     : aqtinstall from the Tencent mirror into D:\Qt

    The one thing this script cannot do is the C++ compiler. Visual Studio
    Build Tools needs elevation and several GB, so it prints the exact command
    for you to run in an ADMIN shell.

    Idempotent: every step checks what is already installed.

.PARAMETER QtMirror
    Qt repository base URL. Default is the Tencent mirror, which measured
    ~3.4 MB/s from here versus ~0.3 MB/s from download.qt.io.

.EXAMPLE
    .\scripts\setup-dev.ps1

.EXAMPLE
    .\scripts\setup-dev.ps1 -SkipQt
#>
[CmdletBinding()]
param(
    [string]$ToolsRoot = 'D:\Tools',
    [string]$QtRoot = 'D:\Qt',
    [string]$QtVersion = '6.8.3',
    [string]$QtMirror = 'https://mirrors.cloud.tencent.com/qt',
    [string]$CmakeVersion = '4.5.0',
    [string]$NinjaVersion = '1.13.2',
    [string]$PipIndex = 'https://mirrors.aliyun.com/pypi/simple/',
    [switch]$SkipTools,
    [switch]$SkipQt
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
Add-Type -AssemblyName System.IO.Compression.FileSystem | Out-Null

function Get-Zip([string]$Url, [string]$Destination) {
    if (Test-Path $Destination) { return }
    Write-Host "  downloading $Url" -ForegroundColor Cyan
    & curl.exe -sSL --retry 3 -o $Destination $Url
    if ($LASTEXITCODE -ne 0) { throw "download failed: $Url" }
}

function Expand-Zip([string]$Zip, [string]$Staging, [string]$Target) {
    if (Test-Path $Staging) { Remove-Item $Staging -Recurse -Force }
    [System.IO.Compression.ZipFile]::ExtractToDirectory($Zip, $Staging)
    $inner = Get-ChildItem $Staging | Select-Object -First 1
    if (Test-Path $Target) { Remove-Item $Target -Recurse -Force }
    if ($inner.PSIsContainer) {
        Move-Item $inner.FullName $Target
    } else {
        New-Item -ItemType Directory -Force -Path $Target | Out-Null
        Move-Item $inner.FullName (Join-Path $Target $inner.Name)
    }
}

Write-Host "SuperCompare dev setup" -ForegroundColor Green
Write-Host ""

# ---- 1. CMake (portable) --------------------------------------------------
if ($SkipTools) {
    Write-Host "[1/4] CMake      skipped" -ForegroundColor DarkGray
} elseif (Test-Path "$ToolsRoot\cmake\bin\cmake.exe") {
    Write-Host ("[1/4] CMake      " + (& "$ToolsRoot\cmake\bin\cmake.exe" --version | Select-Object -First 1)) -ForegroundColor DarkGray
} else {
    Write-Host "[1/4] CMake      installing $CmakeVersion"
    $zip = Join-Path $env:TEMP "cmake-$CmakeVersion.zip"
    Get-Zip "https://github.com/Kitware/CMake/releases/download/v$CmakeVersion/cmake-$CmakeVersion-windows-x86_64.zip" $zip
    Expand-Zip $zip (Join-Path $env:TEMP 'cmake-staging') "$ToolsRoot\cmake"
    Write-Host ("      " + (& "$ToolsRoot\cmake\bin\cmake.exe" --version | Select-Object -First 1))
}

# ---- 2. Ninja (portable) --------------------------------------------------
if ($SkipTools) {
    Write-Host "[2/4] Ninja      skipped" -ForegroundColor DarkGray
} elseif (Test-Path "$ToolsRoot\ninja\ninja.exe") {
    Write-Host ("[2/4] Ninja      " + (& "$ToolsRoot\ninja\ninja.exe" --version)) -ForegroundColor DarkGray
} else {
    Write-Host "[2/4] Ninja      installing $NinjaVersion"
    $zip = Join-Path $env:TEMP "ninja-$NinjaVersion.zip"
    Get-Zip "https://github.com/ninja-build/ninja/releases/download/v$NinjaVersion/ninja-win.zip" $zip
    Expand-Zip $zip (Join-Path $env:TEMP 'ninja-staging') "$ToolsRoot\ninja"
    Write-Host ("      " + (& "$ToolsRoot\ninja\ninja.exe" --version))
}

# ---- 3. Qt 6.8 (aqtinstall) ----------------------------------------------
$qtDir = Join-Path $QtRoot "$QtVersion\msvc2022_64"
if ($SkipQt) {
    Write-Host "[3/4] Qt         skipped" -ForegroundColor DarkGray
} elseif (Test-Path (Join-Path $qtDir 'bin\Qt6Core.dll')) {
    Write-Host "[3/4] Qt         already at $qtDir" -ForegroundColor DarkGray
} else {
    Write-Host "[3/4] Qt $QtVersion  installing into $QtRoot (about 1.2 GB)"
    & python -m pip install --user --quiet --index-url $PipIndex aqtinstall
    if ($LASTEXITCODE -ne 0) { throw "pip install aqtinstall failed (try -PipIndex https://pypi.org/simple/)" }

    & python -m aqt install-qt windows desktop $QtVersion win64_msvc2022_64 -O $QtRoot -b $QtMirror
    if ($LASTEXITCODE -ne 0) { throw "aqt install-qt failed" }
}

# ---- 4. MSVC (manual, elevated) ------------------------------------------
$clOnPath = [bool](Get-Command 'cl' -ErrorAction SilentlyContinue)
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if ($clOnPath -or $vsPath) {
    Write-Host "[4/4] MSVC       found" -ForegroundColor DarkGray
} else {
    Write-Host "[4/4] MSVC       NOT installed - run this in an ADMIN PowerShell:" -ForegroundColor Yellow
    Write-Host ""
    Write-Host '      winget install --id Microsoft.VisualStudio.2022.BuildTools -e `'
    Write-Host '        --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"'
    Write-Host ""
    Write-Host "      Or use the Visual Studio Installer: 'Desktop development with C++'."
}

Write-Host ""
Write-Host "Add the tools to this shell:" -ForegroundColor Green
Write-Host "  . .\scripts\env.ps1"
Write-Host ""
Write-Host "Then build:"
Write-Host '  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug `'
Write-Host "        -DCMAKE_PREFIX_PATH=`"$qtDir`""
Write-Host "  cmake --build build"
Write-Host "  ctest --test-dir build --output-on-failure"
