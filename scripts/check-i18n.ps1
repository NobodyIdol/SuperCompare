# Copyright 2026 江忠毅 (Jiang Zhongyi)
# SPDX-License-Identifier: Apache-2.0
#
# Language pack checker: the guard rail behind "every string lives in a pack".
#
#   .\scripts\check-i18n.ps1                  # code vs packs, all official packs
#   .\scripts\check-i18n.ps1 -Pack .\ja.json  # one pack on its own (translators)
#
# What it enforces
#   1. every key the code asks for exists in the reference pack (zh-Hans);
#   2. every official pack has exactly the reference key set;
#   3. placeholders (%1..%99) match the reference for every key;
#   4. no user-visible Chinese string literal is left in the interface sources.
#
# Exit code 1 on any error, so CI can gate a pull request on it.

[CmdletBinding()]
param(
  # Defaults to the repository this script lives in; the parameter exists so CI
  # and a translator's local copy can point at another checkout.
  [string]$RepositoryRoot,
  # Check a single pack file instead of the repository (no exit code on warnings,
  # errors only). Useful for a translator who just wrote one.
  [string]$Pack,
  # Skip the source scan (used when only the packs changed).
  [switch]$PacksOnly
)

if (-not $RepositoryRoot) { $RepositoryRoot = Split-Path -Parent (Split-Path -Parent $PSCommandPath) }
$RepositoryRoot = (Resolve-Path $RepositoryRoot).Path.TrimEnd([System.IO.Path]::DirectorySeparatorChar,
                                                             [System.IO.Path]::AltDirectorySeparatorChar)

$ErrorActionPreference = 'Stop'
$referencePath = Join-Path $RepositoryRoot 'src\ui-pack\i18n\zh-Hans.json'
$problems = [System.Collections.Generic.List[string]]::new()
$warnings = [System.Collections.Generic.List[string]]::new()

function Read-Pack([string]$Path) {
  if (-not (Test-Path $Path)) { throw "language pack not found: $Path" }
  $document = Get-Content -Raw -Encoding UTF8 $Path | ConvertFrom-Json
  $map = @{}
  foreach ($property in $document.strings.PSObject.Properties) {
    $map[$property.Name] = [string]$property.Value
  }
  [pscustomobject]@{
    Path = $Path
    Id = [string]$document.id
    Name = [string]$document.name
    Base = [string]$document.base
    Format = [int]$document.format
    Strings = $map
  }
}

# Placeholders as a sorted list: "%2 of %1" and "%1 of %2" supply the same values
# in a different order, which is a translation choice, not an error.
function Get-Placeholders([string]$Text) {
  $found = [regex]::Matches($Text, '%([0-9]{1,2})') | ForEach-Object { $_.Groups[1].Value }
  return @($found | Sort-Object -Unique)
}

$reference = Read-Pack $referencePath
if ($reference.Format -lt 1) { $problems.Add("$($reference.Path): format is $($reference.Format)") }

# --- 1. keys the code asks for ---------------------------------------------
$usedKeys = [System.Collections.Generic.HashSet[string]]::new()
if (-not $PacksOnly) {
  $sources = @(Get-ChildItem (Join-Path $RepositoryRoot 'src\ui') -Recurse -File -Include *.cpp, *.h) +
             @(Get-ChildItem (Join-Path $RepositoryRoot 'src\shell') -Recurse -File -Include *.cpp)
  foreach ($file in $sources) {
    $text = Get-Content -Raw -Encoding UTF8 $file.FullName
    foreach ($match in [regex]::Matches($text, '\bt\(\s*"([a-zA-Z0-9_.]+)"')) {
      [void]$usedKeys.Add($match.Groups[1].Value)
    }
    # The shortcut table stores keys as bare literals next to their Id.
    foreach ($match in [regex]::Matches($text, '"(shortcuts\.[a-zA-Z0-9_.]+)"')) {
      [void]$usedKeys.Add($match.Groups[1].Value)
    }
  }

  foreach ($key in ($usedKeys | Sort-Object)) {
    if (-not $reference.Strings.ContainsKey($key)) {
      $problems.Add("the code asks for '$key' but zh-Hans.json has no such key")
    }
  }
  foreach ($key in ($reference.Strings.Keys | Sort-Object)) {
    if (-not $usedKeys.Contains($key)) {
      $warnings.Add("zh-Hans.json has '$key' but no source file uses it")
    }
  }

  # --- 4. no user-visible Chinese literal left in the interface --------------
  # The README of the language folder is deliberately bilingual, and comments are
  # stripped first, so only real literals are reported.
  $allowList = @('src\ui\src\language.cpp')
  foreach ($file in $sources) {
    $relative = $file.FullName.Substring($RepositoryRoot.Length + 1)
    if ($allowList -contains $relative) { continue }
    $text = Get-Content -Raw -Encoding UTF8 $file.FullName
    $text = [regex]::Replace($text, '/\*.*?\*/', '', 'Singleline')
    $text = [regex]::Replace($text, '//[^\n]*', '')
    foreach ($line in ($text -split "`n")) {
      if ($line -match '"[^"\n]*[\u4e00-\u9fff][^"\n]*"') {
        $problems.Add("$relative still has a Chinese string literal: $($line.Trim())")
      }
    }
  }
}

# --- 2 + 3. every pack against the reference ---------------------------------
$packs = if ($Pack) { @(Read-Pack (Resolve-Path $Pack)) } else {
  Get-ChildItem (Join-Path $RepositoryRoot 'src\ui-pack\i18n') -Filter *.json |
    Sort-Object Name | ForEach-Object { Read-Pack $_.FullName }
}

foreach ($languagePack in $packs) {
  $label = Split-Path -Leaf $languagePack.Path
  if ($languagePack.Id -and $languagePack.Id -ne [System.IO.Path]::GetFileNameWithoutExtension($label)) {
    $problems.Add("${label}: id '$($languagePack.Id)' does not match the file name")
  }
  if (-not $languagePack.Name) { $problems.Add("${label}: name is empty") }

  foreach ($key in ($reference.Strings.Keys | Sort-Object)) {
    if (-not $languagePack.Strings.ContainsKey($key)) {
      $problems.Add("$label is missing '$key'")
      continue
    }
    $expected = Get-Placeholders $reference.Strings[$key]
    $actual = Get-Placeholders $languagePack.Strings[$key]
    if (($expected -join ',') -ne ($actual -join ',')) {
      $problems.Add("$label '$key' placeholders differ: expected [$($expected -join ',')] found [$($actual -join ',')]")
    }
  }
  foreach ($key in ($languagePack.Strings.Keys | Sort-Object)) {
    if (-not $reference.Strings.ContainsKey($key)) {
      $problems.Add("$label has '$key', which zh-Hans.json does not define")
    }
  }
}

foreach ($warning in $warnings) { Write-Host "warning: $warning" -ForegroundColor Yellow }
foreach ($problem in $problems) { Write-Host "error:   $problem" -ForegroundColor Red }

Write-Host ("checked {0} pack(s), {1} key(s): {2} error(s), {3} warning(s)" -f `
  @($packs).Count, $reference.Strings.Count, $problems.Count, $warnings.Count)
if ($problems.Count -gt 0) { exit 1 }
