# Configures and builds BareCut with the MSYS2 UCRT64 toolchain.
param([ValidateSet('Release', 'Debug')] [string]$Config = 'Release')
$ErrorActionPreference = 'Stop'
$msys = 'C:\msys64'
$root = Split-Path $PSScriptRoot -Parent

$env:PATH = "$msys\ucrt64\bin;$msys\usr\bin;$env:PATH"
$env:PKG_CONFIG_PATH = "$msys\ucrt64\lib\pkgconfig"

cmake -S $root -B "$root\build" -G Ninja "-DCMAKE_BUILD_TYPE=$Config"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build "$root\build"
exit $LASTEXITCODE
