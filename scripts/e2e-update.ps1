# End-to-end test of the update loop, without a network and without a release.
#
#   .\scripts\e2e-update.ps1
#
# It builds this tree twice — once at the current version and once with the patch
# bumped — packages both, installs the old one into a temp directory, points it at
# the new feed and drives the update:
#
#   --check-update   → "available <new>"
#   --update-now     → "ready <new>"
#   --diagnose       → applies it, "applied <new>", module under ui/<new>/
#
# and finally asserts that the kernel executable did not change. The version in
# version.hpp is restored even when a step fails.

[CmdletBinding()]
param(
    [string]$QtBin,
    [string]$WorkRoot,
    [string]$CMakePrefixPath
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (-not $WorkRoot) { $WorkRoot = Join-Path $repo 'build\e2e' }
if (-not $CMakePrefixPath) {
    $CMakePrefixPath = $env:CMAKE_PREFIX_PATH
    if (-not $CMakePrefixPath) { throw "pass -CMakePrefixPath or set CMAKE_PREFIX_PATH" }
}
if (-not $QtBin) {
    $kit = Split-Path (Split-Path (Split-Path $CMakePrefixPath))
    $QtBin = Join-Path $kit 'bin'
}

$versionHeader = Join-Path $repo 'src\core\include\supercompare\version.hpp'

function Get-Version {
    $header = Get-Content $versionHeader -Raw
    $parts = foreach ($name in 'Major', 'Minor', 'Patch') {
        if ($header -notmatch "kVersion$name\{(\d+)\}") { throw "cannot read kVersion$name" }
        $Matches[1]
    }
    ($parts -join '.')
}

function Set-Version([string]$version) {
    $parts = $version.Split('.')
    $text = Get-Content $versionHeader -Raw
    $text = $text -replace 'kVersionMajor\{\d+\}', "kVersionMajor{$($parts[0])}"
    $text = $text -replace 'kVersionMinor\{\d+\}', "kVersionMinor{$($parts[1])}"
    $text = $text -replace 'kVersionPatch\{\d+\}', "kVersionPatch{$($parts[2])}"
    # Write UTF-8 without a BOM: a BOM would show up as a change in git.
    [System.IO.File]::WriteAllText($versionHeader, $text, [System.Text.UTF8Encoding]::new($false))
}

function Invoke-Step([string]$what, [scriptblock]$body) {
    Write-Host "== $what" -ForegroundColor Cyan
    & $body
}

function Build-And-Package([string]$buildDir, [string]$outDir) {
    # No unit tests here: the e2e only needs the two binaries, and skipping them
    # keeps FetchContent out of the loop.
    & cmake -S $repo -B $buildDir -G Ninja -DCMAKE_BUILD_TYPE=Release `
        -DSUPERCOMPARE_BUILD_TESTS=OFF "-DCMAKE_PREFIX_PATH=$CMakePrefixPath"
    if ($LASTEXITCODE -ne 0) { throw "configure failed: $buildDir" }
    & cmake --build $buildDir
    if ($LASTEXITCODE -ne 0) { throw "build failed: $buildDir" }
    # package.ps1 throws on failure; a script call does not set $LASTEXITCODE.
    & (Join-Path $repo 'scripts\package.ps1') -BuildDir $buildDir -OutDir $outDir -QtBin $QtBin -SkipBuild
}

function Run-Exe([string]$exe, [string]$arguments, [string]$outFile) {
    Start-Process -FilePath $exe -ArgumentList $arguments -NoNewWindow -Wait `
        -RedirectStandardOutput $outFile
    Start-Sleep -Milliseconds 200
    if (-not (Test-Path $outFile)) { return '' }
    Get-Content $outFile -Raw
}

$original = Get-Version
$parts = $original.Split('.')
$newVersion = "$($parts[0]).$($parts[1]).$([int]$parts[2] + 1)"
$oldBuild = Join-Path $WorkRoot 'build-old'
$newBuild = Join-Path $WorkRoot 'build-new'
$oldDist = Join-Path $WorkRoot 'dist-old'
$feed = Join-Path $WorkRoot 'feed'
$install = Join-Path $WorkRoot 'install'

Write-Host "SuperCompare update E2E: $original -> $newVersion" -ForegroundColor Green

try {
    Remove-Item $WorkRoot -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force -Path $WorkRoot | Out-Null

    Invoke-Step "build and package $original" { Build-And-Package $oldBuild $oldDist }

    Set-Version $newVersion
    $built = $false
    try {
        Invoke-Step "build and package $newVersion" { Build-And-Package $newBuild $feed }
        $built = $true
    } finally {
        Set-Version $original
    }
    if (-not $built) { throw "the new build failed" }

    $oldZip = Join-Path $oldDist "packages\full-$original.zip"
    if (-not (Test-Path $oldZip)) { throw "missing $oldZip" }
    Expand-Archive -Path $oldZip -DestinationPath $install -Force
    $exe = Join-Path $install 'SuperCompare.exe'
    $before = (Get-FileHash $exe -Algorithm SHA256).Hash

    $env:SUPERCOMPARE_UPDATE_SOURCE = (Join-Path $feed 'packages')

    $check = Run-Exe $exe '--check-update' (Join-Path $WorkRoot 'check.txt')
    Write-Host "   check: $($check.Trim())"
    if ($check -notmatch "available $([regex]::Escape($newVersion))") {
        throw "check did not offer $newVersion"
    }

    $download = Run-Exe $exe '--update-now' (Join-Path $WorkRoot 'download.txt')
    Write-Host "   download: $($download.Trim())"
    if ($download -notmatch "ready $([regex]::Escape($newVersion))") {
        throw "download did not stage $newVersion"
    }

    $apply = Run-Exe $exe '--diagnose' (Join-Path $WorkRoot 'apply.txt')
    Write-Host "   apply: $(($apply -split "`n")[0].Trim())"
    if ($apply -notmatch "applied $([regex]::Escape($newVersion))") {
        throw "the staged update was not applied"
    }
    if ($apply -notmatch "ui/$([regex]::Escape($newVersion))/supercompare_ui.dll") {
        throw "the module under ui/$newVersion was not loaded"
    }

    $after = (Get-FileHash $exe -Algorithm SHA256).Hash
    if ($before -ne $after) { throw "the kernel executable changed during an interface update" }

    Write-Host ''
    Write-Host "PASS: $original -> $newVersion, kernel unchanged, module ui/$newVersion" -ForegroundColor Green
    exit 0
} catch {
    Write-Host ''
    Write-Host "FAIL: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host $_.ScriptStackTrace
    exit 1
} finally {
    Set-Version $original
}
