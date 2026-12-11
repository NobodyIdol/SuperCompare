# Packages a Windows build the way the updater expects it.
#
#   .\scripts\package.ps1                 # build, stage, zip, write latest.json
#   .\scripts\package.ps1 -SkipBuild      # reuse an existing build tree
#   .\scripts\package.ps1 -Channel beta   # a separate feed
#
# Output:
#   dist\SuperCompare\            the install tree (kernel + ui\<ver>\ once the
#                                 interface is a separate module)
#   dist\packages\full-<ver>.zip  everything, for a first install or a kernel bump
#   dist\packages\ui-<ver>.zip    the replaceable interface, once it exists
#   dist\packages\latest.json     the signed-manifest-to-be that the updater reads
#
# The version comes from version.hpp, the same file CMake reads, so a package can
# never disagree with the binary about what it is.

[CmdletBinding()]
param(
    [string]$BuildDir,
    [string]$OutDir,
    [string]$Channel = 'stable',
    [string]$QtBin,
    # RSA private key (PEM) that signs latest.json. Without it the feed is
    # unsigned, and a shipped launcher refuses an unsigned feed on purpose.
    [string]$SigningKey,
    [string]$OpenSsl = 'openssl',
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (-not $BuildDir) { $BuildDir = Join-Path $repo 'build' }
if (-not $OutDir) { $OutDir = Join-Path $repo 'dist' }

function Get-Version {
    $header = Get-Content (Join-Path $repo 'src\core\include\supercompare\version.hpp') -Raw
    $parts = foreach ($name in 'Major', 'Minor', 'Patch') {
        if ($header -notmatch "kVersion$name\{(\d+)\}") { throw "cannot read kVersion$name" }
        $Matches[1]
    }
    ($parts -join '.')
}

function Get-QtVersion {
    param([string]$Prefix)
    if ($Prefix -match 'Qt[\\/](\d+\.\d+\.\d+)') { return $Matches[1] }
    return 'unknown'
}

function Get-Toolchain {
    param([string]$Cache)
    # CMake writes STRING when the compiler came from -D and FILEPATH when it
    # detected it, so both spellings have to be accepted.
    $line = Select-String -Path $Cache -Pattern '^CMAKE_CXX_COMPILER:[A-Z]+=(.+)$' |
        Select-Object -First 1
    $compiler = if ($line) { $line.Matches[0].Groups[1].Value } else { '' }
    # A detected MinGW compiler is recorded as c++.exe, not g++.exe; both mean the
    # same toolchain, and the module's Qt build key enforces it at load time.
    if ($compiler -match '(?i)(g\+\+|c\+\+|mingw)') { return 'mingw' }
    if ($compiler -match '(?i)cl\.exe') { return 'msvc' }
    return 'unknown'
}

function Get-ReleaseNotes {
    param([string]$Version)
    $lines = Get-Content (Join-Path $repo 'CHANGELOG.md')
    $start = $lines | Select-String -Pattern "^## \[$([regex]::Escape($Version))\]" | Select-Object -First 1
    if (-not $start) { return '' }
    for ($i = $start.LineNumber; $i -lt $lines.Count; $i++) {
        $line = $lines[$i].Trim()
        if ($line -and -not $line.StartsWith('![') -and -not $line.StartsWith('#')) { return $line }
    }
    return ''
}

function New-Zip {
    # Zip the tree with '/' separators: Compress-Archive on Windows PowerShell
    # writes '\' entry names, which non-Windows extractors turn into file names.
    # A freshly copied executable can also be locked for a moment by the on-access
    # scanner, so retry instead of failing a release.
    param([string]$SourceDir, [string]$ZipPath)
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $root = (Resolve-Path $SourceDir).Path
    for ($attempt = 1; $attempt -le 5; $attempt++) {
        try {
            if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
            $zip = [System.IO.Compression.ZipFile]::Open(
                $ZipPath, [System.IO.Compression.ZipArchiveMode]::Create)
            try {
                Get-ChildItem $SourceDir -Recurse -File | ForEach-Object {
                    $entry = $_.FullName.Substring($root.Length + 1) -replace '\\', '/'
                    [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                        $zip, $_.FullName, $entry,
                        [System.IO.Compression.CompressionLevel]::Optimal)
                }
            } finally {
                $zip.Dispose()
            }
            return
        } catch {
            if ($attempt -eq 5) { throw }
            Write-Host "  zip busy, retrying ($attempt/5): $($_.Exception.Message)" -ForegroundColor Yellow
            Start-Sleep -Seconds 2
        }
    }
}

function Get-FileRecord {
    param([string]$Path, [string]$Kind, [string]$Version, [string]$QtVersion, [string]$Toolchain)
    # The full package replaces the kernel, so its range is itself. A module is
    # compatible with every kernel that speaks the same API, so its range is the
    # API's rather than the build's; the Qt build key and the API number are what
    # actually refuse an incompatible module.
    $minKernel = if ($Kind -eq 'ui') { '0.0.0' } else { $Version }
    $maxKernel = if ($Kind -eq 'ui') { '9999.0.0' } else { $Version }
    @{
        kind      = $Kind
        api       = 1
        version   = $Version
        minKernel = $minKernel
        maxKernel = $maxKernel
        qt        = $QtVersion
        toolchain = $Toolchain
        file      = Split-Path -Leaf $Path
        size      = (Get-Item $Path).Length
        sha256    = (Get-FileHash $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    }
}

$version = Get-Version
$cache = Join-Path $BuildDir 'CMakeCache.txt'
if (-not (Test-Path $cache)) { throw "no CMake cache in $BuildDir; configure first or drop -SkipBuild" }
$qtVersion = Get-QtVersion (Select-String -Path $cache -Pattern '^Qt6_DIR:PATH=(.+)$' |
                            Select-Object -First 1).Matches.Groups[1].Value
$toolchain = Get-Toolchain $cache
if (-not $QtBin) {
    # Qt6_DIR is <kit>\lib\cmake\Qt6; walk up to the kit root and use its bin.
    $qt6Dir = (Select-String -Path $cache -Pattern '^Qt6_DIR:PATH=(.+)$' |
               Select-Object -First 1).Matches.Groups[1].Value
    $kitRoot = Split-Path (Split-Path (Split-Path $qt6Dir))
    $QtBin = Join-Path $kitRoot 'bin'
}
# The kit root is where Qt's translations/ directory lives; a caller that passed
# -QtBin still gets it derived from that path.
if (-not $kitRoot) { $kitRoot = Split-Path -Parent $QtBin }

Write-Host "SuperCompare $version  (Qt $qtVersion, $toolchain)" -ForegroundColor Cyan

if (-not $SkipBuild) {
    & cmake --build $BuildDir
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

$stage = Join-Path $OutDir 'SuperCompare'
$packages = Join-Path $OutDir 'packages'
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
if (Test-Path $packages) { Remove-Item $packages -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage, $packages | Out-Null

# ---- stage the install tree ---------------------------------------------------
$exe = Join-Path $BuildDir 'src\shell\SuperCompare.exe'
$cli = Join-Path $BuildDir 'src\cli\supercompare-cli.exe'
foreach ($file in @($exe, $cli)) {
    if (-not (Test-Path $file)) { throw "missing $file; build the project first" }
    Copy-Item $file $stage
}
Copy-Item (Join-Path $repo 'LICENSE') $stage
Copy-Item (Join-Path $repo 'NOTICE') $stage
Copy-Item (Join-Path $repo 'THIRD_PARTY_NOTICES.md') $stage

# The ui-pack is the replaceable part; it must not pick up build-tree strays.
$packSource = Join-Path $repo 'src\ui-pack'
$packStage = Join-Path $stage 'ui-pack'
Copy-Item $packSource $packStage -Recurse
$legalStage = Join-Path $packStage 'legal'
New-Item -ItemType Directory -Force -Path $legalStage | Out-Null
Copy-Item (Join-Path $repo 'LICENSE') $legalStage
Copy-Item (Join-Path $repo 'NOTICE') $legalStage
Copy-Item (Join-Path $repo 'THIRD_PARTY_NOTICES.md') $legalStage

$windeployqt = Join-Path $QtBin 'windeployqt.exe'
if (-not (Test-Path $windeployqt)) { throw "windeployqt not found at $windeployqt; pass -QtBin" }
& $windeployqt --no-translations --no-opengl-sw --no-quick-import `
    (Join-Path $stage 'SuperCompare.exe')
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }

# Qt's own widget strings (message-box buttons, the line-edit menu) come from
# Qt's catalogues, not from our language packs. Only the ones a shipped pack asks
# for are copied, into the pack so a pack update can change them too.
$qtTranslations = Join-Path $kitRoot 'translations'
$qtTranslationStage = Join-Path $packStage 'i18n\qt'
$packFiles = @(Get-ChildItem (Join-Path $packSource 'i18n') -Filter *.json -ErrorAction SilentlyContinue)
$wantedCatalogues = @()
foreach ($packFile in $packFiles) {
    $document = Get-Content -Raw -Encoding UTF8 $packFile.FullName | ConvertFrom-Json
    if ($document.qtTranslation) { $wantedCatalogues += "$($document.qtTranslation).qm" }
}
if ($wantedCatalogues.Count -gt 0) {
    New-Item -ItemType Directory -Force -Path $qtTranslationStage | Out-Null
    foreach ($catalogue in $wantedCatalogues) {
        $source = Join-Path $qtTranslations $catalogue
        if (-not (Test-Path $source)) {
            Write-Host "warning: Qt catalogue $catalogue not found next to the kit" -ForegroundColor Yellow
            continue
        }
        Copy-Item $source $qtTranslationStage
    }
}

# ---- the replaceable interface ------------------------------------------------
# The interface is a module under ui\<version>\, so a package can carry a newer
# one without touching the launcher. The module is also published on its own in
# ui-<version>.zip, together with the ui-pack it was built against.
$uiModule = Join-Path $BuildDir 'src\ui\supercompare_ui.dll'
$uiArtifacts = @()
if (-not (Test-Path $uiModule)) {
    throw "missing $uiModule; the build did not produce the interface module"
}
$moduleStage = Join-Path $stage "ui\$version"
New-Item -ItemType Directory -Force -Path $moduleStage | Out-Null
Copy-Item $uiModule $moduleStage

$uiZipStage = Join-Path $OutDir 'ui-package'
if (Test-Path $uiZipStage) { Remove-Item $uiZipStage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $uiZipStage | Out-Null
Copy-Item $uiModule $uiZipStage
Copy-Item $packStage (Join-Path $uiZipStage 'ui-pack') -Recurse
$uiZip = Join-Path $packages "ui-$version.zip"
New-Zip -SourceDir $uiZipStage -ZipPath $uiZip
Remove-Item $uiZipStage -Recurse -Force
$uiArtifacts += Get-FileRecord $uiZip 'ui' $version $qtVersion $toolchain

# ---- packages and manifest ----------------------------------------------------
$fullZip = Join-Path $packages "full-$version.zip"
New-Zip -SourceDir $stage -ZipPath $fullZip

$artifacts = @(Get-FileRecord $fullZip 'full' $version $qtVersion $toolchain) + $uiArtifacts

$manifest = [ordered]@{
    schema    = 1
    generated = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    channel   = $Channel
    kernel    = [ordered]@{ version = $version; api = 1 }
    artifacts = $artifacts
    notes     = Get-ReleaseNotes $version
    signature = $null   # signing lands with the updater; see docs/DESIGN_UPDATE.md
}
$manifestPath = Join-Path $packages 'latest.json'
# Written without a BOM: the signature covers these exact bytes.
[System.IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 6),
                               [System.Text.UTF8Encoding]::new($false))

# ---- sign the feed ------------------------------------------------------------
# The launcher refuses an unsigned feed, so a release needs this. Signing happens
# here rather than in the app: the private key never ships.
$signaturePath = Join-Path $packages 'latest.json.sig'
if (Test-Path $signaturePath) { Remove-Item $signaturePath -Force }
if ($SigningKey) {
    if (-not (Test-Path $SigningKey)) { throw "signing key not found: $SigningKey" }
    $opensslExe = (Get-Command $OpenSsl -ErrorAction SilentlyContinue).Source
    if (-not $opensslExe -and (Test-Path 'D:\Program Files\Git\usr\bin\openssl.exe')) {
        $opensslExe = 'D:\Program Files\Git\usr\bin\openssl.exe'
    }
    if (-not $opensslExe) { throw "openssl not found; pass -OpenSsl <path>" }

    $rawSignature = Join-Path $packages 'latest.json.sig.bin'
    & $opensslExe dgst -sha256 -sign $SigningKey -out $rawSignature $manifestPath
    if ($LASTEXITCODE -ne 0) { throw "openssl dgst failed" }
    $encoded = [Convert]::ToBase64String([System.IO.File]::ReadAllBytes($rawSignature))
    [System.IO.File]::WriteAllText($signaturePath, $encoded, [System.Text.UTF8Encoding]::new($false))
    Remove-Item $rawSignature -Force
    Write-Host "signed       : latest.json.sig" -ForegroundColor Green
} else {
    Write-Warning 'feed is unsigned; a shipped launcher will refuse it (pass -SigningKey)'
}

Write-Host ''
Write-Host "install tree : $stage" -ForegroundColor Green
Get-ChildItem $packages | ForEach-Object {
    '{0,-22} {1,10:N0} bytes' -f $_.Name, $_.Length
}
