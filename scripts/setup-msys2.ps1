# Installs MSYS2 (if missing) and the UCRT64 packages BareCut needs: GCC, CMake, Ninja, Qt 6, MLT, FFmpeg, SDL2.
$ErrorActionPreference = 'Stop'
$msys = 'C:\msys64'

if (-not (Test-Path "$msys\usr\bin\bash.exe")) {
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        Write-Host 'Installing MSYS2 with winget...'
        winget install --id MSYS2.MSYS2 -e --accept-package-agreements --accept-source-agreements
    } else {
        # No winget: official installer from GitHub, silent mode.
        Write-Host 'Downloading the MSYS2 installer...'
        $installer = "$env:TEMP\msys2-x86_64-latest.exe"
        Invoke-WebRequest 'https://github.com/msys2/msys2-installer/releases/latest/download/msys2-x86_64-latest.exe' -OutFile $installer
        Write-Host 'Installing MSYS2...'
        & $installer in --confirm-command --accept-messages --root C:/msys64 | Out-Host
        Remove-Item $installer
    }
    if (-not (Test-Path "$msys\usr\bin\bash.exe")) { throw 'MSYS2 was not installed.' }
}

$bash = "$msys\usr\bin\bash.exe"
$packages = @(
    'mingw-w64-ucrt-x86_64-toolchain',
    'mingw-w64-ucrt-x86_64-cmake',
    'mingw-w64-ucrt-x86_64-ninja',
    'mingw-w64-ucrt-x86_64-pkgconf',
    'mingw-w64-ucrt-x86_64-qt6-base',
    'mingw-w64-ucrt-x86_64-mlt',
    'mingw-w64-ucrt-x86_64-ffmpeg',
    'mingw-w64-ucrt-x86_64-SDL2',
    # Optional MLT module deps (plus, qt6, resample, rtaudio modules fail to load without them)
    'mingw-w64-ucrt-x86_64-libebur128',
    'mingw-w64-ucrt-x86_64-fftw',
    'mingw-w64-ucrt-x86_64-qt6-svg',
    'mingw-w64-ucrt-x86_64-qt6-imageformats',
    'mingw-w64-ucrt-x86_64-libsamplerate',
    'mingw-w64-ucrt-x86_64-rtaudio'
) -join ' '

# Core update first (may need a second run if pacman updates itself).
& $bash -lc 'pacman -Syu --noconfirm'
& $bash -lc 'pacman -Syu --noconfirm'
& $bash -lc "pacman -S --needed --noconfirm $packages"

Write-Host "Done. Build with: .\scripts\build.ps1"
