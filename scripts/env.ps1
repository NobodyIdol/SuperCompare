# Puts the locally installed toolchain on PATH for the current shell only.
# Usage:  . .\scripts\env.ps1
#
# Nothing here needs administrator rights; it only prepends directories that
# scripts\setup-dev.ps1 created.

$tools = 'D:\Tools'
$qt    = 'D:\Qt\6.8.3\msvc2022_64'

foreach ($dir in @("$tools\cmake\bin", "$tools\ninja", "$qt\bin")) {
    if (-not (Test-Path $dir)) {
        Write-Host "missing: $dir  (run .\scripts\setup-dev.ps1)" -ForegroundColor Yellow
    } elseif ($env:PATH -notlike "*$dir*") {
        $env:PATH = "$dir;$env:PATH"
    }
}

if (Test-Path "$qt\bin\qmake.exe") {
    $env:CMAKE_PREFIX_PATH = $qt
}

Write-Host "cmake : $((Get-Command cmake -ErrorAction SilentlyContinue).Source)"
Write-Host "ninja : $((Get-Command ninja -ErrorAction SilentlyContinue).Source)"
Write-Host "Qt    : $env:CMAKE_PREFIX_PATH"
Write-Host "cl    : $((Get-Command cl -ErrorAction SilentlyContinue).Source)"
