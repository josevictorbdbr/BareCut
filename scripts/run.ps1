# Runs the dev build with MSYS2's DLLs (Qt, MLT, FFmpeg, SDL2) on PATH.
$msys = 'C:\msys64'
$root = Split-Path $PSScriptRoot -Parent
$env:PATH = "$msys\ucrt64\bin;$env:PATH"
& "$root\build\barecut.exe" @args
