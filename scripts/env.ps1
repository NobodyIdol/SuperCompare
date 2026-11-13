# Puts the locally installed toolchain on PATH for the current shell only.
# Usage:  . .\scripts\env.ps1
#
# Nothing here needs administrator rights; it only prepends directories that
# scripts\setup-dev.ps1 / install-qt-robust.ps1 created.

$tools = 'D:\Tools'

# Prefer the Qt kit that exists; MinGW kit lives in mingw_64, MSVC in msvc2022_64.
$qtKit = $null
foreach ($cand in 'D:\Qt\6.8.3\mingw_64', 'D:\Qt\6.8.3\msvc2022_64') {
    if (Test-Path (Join-Path $cand 'bin\Qt6Core.dll')) { $qtKit = $cand; break }
}

$paths = @("$tools\cmake\bin", "$tools\ninja")

# The MinGW compiler that Qt 6.8 was built against (installed via aqtinstall).
foreach ($mgw in 'D:\Qt\Tools\mingw1310_64\bin', 'D:\Qt\Tools\mingw1310\bin') {
    if (Test-Path $mgw) { $paths += $mgw }
}

foreach ($dir in $paths) {
    if (-not (Test-Path $dir)) {
        Write-Host "missing: $dir  (run .\scripts\setup-dev.ps1)" -ForegroundColor Yellow
    } elseif ($env:PATH -notlike "*$dir*") {
        $env:PATH = "$dir;$env:PATH"
    }
}

if ($qtKit) {
    $env:CMAKE_PREFIX_PATH = $qtKit
}

# MinGW needs its DLLs reachable by tools it spawns; PATH above covers it.
if (Get-Command gcc -ErrorAction SilentlyContinue) {
    Write-Host ("gcc   : " + (gcc --version | Select-Object -First 1))
}

Write-Host "cmake : $((Get-Command cmake -ErrorAction SilentlyContinue).Source)"
Write-Host "ninja : $((Get-Command ninja -ErrorAction SilentlyContinue).Source)"
Write-Host "Qt    : $env:CMAKE_PREFIX_PATH"
