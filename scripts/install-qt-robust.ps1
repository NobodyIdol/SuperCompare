<#
.SYNOPSIS
    Robust Qt installer for unreliable connections.

.DESCRIPTION
    aqt assumes downloads complete in one shot. On a connection that keeps
    truncating mid-transfer, every archive fails its checksum. This script

      1. reads the archive list from the repository Updates.xml,
      2. downloads each archive with curl resume (-C -) until the on-disk
         size matches the server's Content-Length,
      3. verifies SHA-256 against the official .sha256 sidecar,
      4. extracts with py7zr (installed alongside aqtinstall).

    Everything is user-scoped; no administrator rights needed.

.EXAMPLE
    .\scripts\install-qt-robust.ps1
#>
[CmdletBinding()]
param(
    [string]$QtRoot = 'D:\Qt',
    [string]$QtVersion = '6.8.3',
    [string]$Mirror = 'https://mirrors.cloud.tencent.com/qt',
    [string]$SidecarMirror = 'https://download.qt.io',
    [string]$Kit = 'win64_msvc2022_64',
    [string]$KitDir = '',   # empty = derive from $Kit (msvc2022_64 / mingw_64)
    [int]$MaxAttemptsPerFile = 40
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$versionDir = "qt6_" + ($QtVersion -replace '\.', '')
$versionTag = $null   # e.g. 6.8.3-0-202503201308, read from Updates.xml
$repo = "$Mirror/online/qtsdkrepository/windows_x86/desktop/$versionDir/$versionDir/qt.qt6.$($QtVersion -replace '\.','').$Kit"

# ---- read the archive list (Updates.xml sits one level above the kit dir) ----
$updatesUrl = "$Mirror/online/qtsdkrepository/windows_x86/desktop/$versionDir/$versionDir/Updates.xml"
Write-Host "reading $updatesUrl"
$xml = (Invoke-WebRequest -UseBasicParsing -Uri $updatesUrl -TimeoutSec 120).Content
$block = [regex]::Matches($xml, '(?s)<PackageUpdate>.*?</PackageUpdate>') |
    Where-Object { $_.Value -match "<Name>qt\.qt6\.[^.]+\.$([regex]::Escape($Kit))</Name>" } |
    Select-Object -First 1
if (-not $block) { throw "kit $Kit not found in Updates.xml" }
$versionTag = [regex]::Match($block.Value, '<Version>([^<]+)</Version>').Groups[1].Value
$archives = [regex]::Match($block.Value, '<DownloadableArchives>([^<]*)</DownloadableArchives>').Groups[1].Value -split ',\s*' |
    Where-Object { $_ }
Write-Host "version tag: $versionTag"
Write-Host "archives   : $($archives -join ', ')"

if (-not $KitDir) {
    if ($Kit -match 'msvc2022') { $KitDir = 'msvc2022_64' }
    elseif ($Kit -match 'mingw') { $KitDir = 'mingw_64' }
    else { throw "cannot derive install dir from kit name '$Kit'; pass -KitDir" }
}
$dest = Join-Path $QtRoot "$QtVersion\$KitDir"
$destBin = Join-Path $dest 'bin'
New-Item -ItemType Directory -Force -Path $dest, $destBin, (Join-Path $env:TEMP 'sc-qt-archives') | Out-Null

function Get-RemoteLength([string]$Url) {
    for ($i = 0; $i -lt 5; $i++) {
        $head = & curl.exe -sIL --max-time 60 $Url
        $len = ($head | Select-String -Pattern '^content-length:\s*(\d+)' | Select-Object -Last 1)
        if ($len) { return [int64]$len.Matches[0].Groups[1].Value }
    }
    throw "cannot determine size of $Url"
}

function Get-VerifiedArchive([string]$Url, [string]$Out, [string]$ExpectedSha256, [int64]$RemoteLength) {
    $attempt = 0
    while ($true) {
        $attempt++
        if ($attempt -gt $MaxAttemptsPerFile) { throw "gave up on $Url after $MaxAttemptsPerFile attempts" }

        & curl.exe -sSL -C - --retry 3 --connect-timeout 30 --max-time 1800 -o $Out $Url
        $size = 0
        if (Test-Path $Out) { $size = (Get-Item $Out).Length }

        if ($size -eq $RemoteLength) {
            $actual = (Get-FileHash $Out -Algorithm SHA256).Hash.ToLower()
            if ($actual -eq $ExpectedSha256) {
                Write-Host "  ok  $([System.IO.Path]::GetFileName($Out))  ($([math]::Round($size/1MB,1)) MB, $attempt attempt(s))"
                return
            }
            if ($attempt -ge $MaxAttemptsPerFile) {
                throw "hash mismatch on $Url after $attempt attempts (expected $ExpectedSha256, got $actual)"
            }
            Write-Host "  hash mismatch (complete but wrong content) - redownloading" -ForegroundColor Yellow
            Remove-Item $Out -Force
        }
    }
}

$downloadDir = Join-Path $env:TEMP 'sc-qt-archives'
foreach ($archive in $archives) {
    $remoteName = "$versionTag$archive"
    $url = "$repo/$remoteName"
    $out = Join-Path $downloadDir $archive

    # Only download.qt.io carries .sha256 sidecars; fetch them from there.
    $sidecar = $null
    for ($i = 0; $i -lt 5 -and -not $sidecar; $i++) {
        try {
            $sidecar = (Invoke-WebRequest -UseBasicParsing -Uri "$SidecarMirror/online/qtsdkrepository/windows_x86/desktop/$versionDir/$versionDir/qt.qt6.$($QtVersion -replace '\.','').$Kit/$remoteName.sha256" -TimeoutSec 60).Content
            if ($sidecar -isnot [string]) { $sidecar = [System.Text.Encoding]::UTF8.GetString($sidecar) }
        } catch { Start-Sleep -Seconds 2 }
    }
    if (-not $sidecar) { throw "cannot fetch sidecar for $archive" }
    $expected = ($sidecar -split '\s+')[0].Trim().ToLower()
    if ($expected -notmatch '^[0-9a-f]{64}$') { throw "bad sidecar for $archive : $sidecar" }

    $remoteLength = Get-RemoteLength $url
    if (Test-Path $out) {
        $h = (Get-FileHash $out -Algorithm SHA256).Hash.ToLower()
        if ($h -eq $expected) { Write-Host "  ok  $archive (cached)"; continue }
        Remove-Item $out -Force
    }
    Write-Host "  get $archive ($([math]::Round($remoteLength/1MB,1)) MB)"
    Get-VerifiedArchive $url $out $expected $remoteLength
}

# ---- extract ---------------------------------------------------------------
# Targets come from Updates.xml Operations (e.g. d3dcompiler goes to bin);
# no per-archive special cases here.
Write-Host "extracting into $dest"
foreach ($archive in $archives) {
    $out = Join-Path $downloadDir $archive
    $m = [regex]::Match($block.Value, "(?s)<Argument>([^<]+)</Argument>\s*<Argument>[^<]*$([regex]::Escape($archive))</Argument>")
    if (-not $m.Success) { throw "no extract operation found for $archive" }
    $target = $m.Groups[1].Value -replace '@TargetDir@', $QtRoot
    & python -c "import py7zr,sys; py7zr.SevenZipFile(sys.argv[1]).extractall(sys.argv[2])" $out $target
    if ($LASTEXITCODE -ne 0) { throw "extraction failed for $archive" }
    Write-Host "  extracted $archive -> $target"
}

# ---- verify ----------------------------------------------------------------
foreach ($f in 'Qt6Core.dll', 'qmake.exe') {
    if (-not (Test-Path (Join-Path $destBin $f))) { throw "install incomplete: $f missing" }
}
Remove-Item (Join-Path $env:TEMP 'sc-qt-archives') -Recurse -Force -ErrorAction SilentlyContinue
Write-Host ""
Write-Host "Qt $QtVersion installed at $dest" -ForegroundColor Green
