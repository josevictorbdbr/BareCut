# Collects build\barecut.exe with everything it needs to run on a PC without MSYS2:
# Qt, MLT and its modules, FFmpeg and every DLL they load. Output: dist\BareCut.
# -Zip also makes dist\BareCut-<version>-portable.zip.
param([string]$Out = '', [switch]$Zip, [string]$Msys = 'C:\msys64')
$ErrorActionPreference = 'Stop'
$msys = $Msys
$ucrt = "$msys\ucrt64"
$root = Split-Path $PSScriptRoot -Parent
if (-not $Out) { $Out = "$root\dist\BareCut" }
$env:PATH = "$ucrt\bin;$env:PATH"

if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force $Out | Out-Null
Copy-Item "$root\build\barecut.exe" $Out

# Qt libraries and plugins (platform, styles, image formats, svg).
& "$ucrt\bin\windeployqt6.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
    --no-compiler-runtime --dir $Out "$Out\barecut.exe" | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'windeployqt6 failed' }
New-Item -ItemType Directory -Force "$Out\imageformats" | Out-Null
Copy-Item "$ucrt\share\qt6\plugins\imageformats\*.dll" "$Out\imageformats" -Force

# MLT: only the modules BareCut uses, plus its data files. findMltPrefix() looks next to the exe.
$modules = 'avformat', 'core', 'plus', 'qt6', 'resample', 'rtaudio', 'sdl2', 'xml'
New-Item -ItemType Directory -Force "$Out\lib\mlt" | Out-Null
foreach ($m in $modules) { Copy-Item "$ucrt\lib\mlt\libmlt$m.dll" "$Out\lib\mlt" }
New-Item -ItemType Directory -Force "$Out\share" | Out-Null
Copy-Item -Recurse "$ucrt\share\mlt" "$Out\share\mlt"

# SDL2 here is sdl2-compat, which loads SDL3 at run time rather than importing it.
Copy-Item "$ucrt\bin\SDL3.dll" $Out

# Every DLL the binaries import, found in MSYS2, goes next to the exe.
$queue = [System.Collections.Generic.Queue[string]]::new()
Get-ChildItem $Out -Recurse -Include *.exe, *.dll | ForEach-Object { $queue.Enqueue($_.FullName) }
$seen = @{}
while ($queue.Count -gt 0) {
    $file = $queue.Dequeue()
    foreach ($line in (& "$ucrt\bin\objdump.exe" -p $file | Select-String 'DLL Name: (.+)$')) {
        $dll = $line.Matches[0].Groups[1].Value.Trim()
        $key = $dll.ToLower()
        if ($seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        $src = "$ucrt\bin\$dll"
        if (-not (Test-Path $src)) { continue } # Windows system DLL
        if (-not (Test-Path "$Out\$dll")) {
            Copy-Item $src $Out
            $queue.Enqueue("$Out\$dll")
        }
    }
}

Copy-Item "$root\LICENSE" "$Out\LICENSE.txt"
$size = (Get-ChildItem $Out -Recurse | Measure-Object Length -Sum).Sum / 1MB
"Packaged to $Out ({0:N0} MB)" -f $size

if ($Zip) {
    $version = (Select-String -Path "$root\CMakeLists.txt" -Pattern 'project\(BareCut VERSION ([0-9.]+)').Matches[0].Groups[1].Value
    $zipPath = "$(Split-Path $Out -Parent)\BareCut-$version-portable.zip"
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    Compress-Archive -Path $Out -DestinationPath $zipPath
    "Zipped to $zipPath"
}
