# Packages the app (scripts\package.ps1) and compiles installer\barecut.iss with Inno Setup 6.
# Output: dist\BareCut-<version>-setup.exe
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot\package.ps1"

$iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
          "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
          "$env:ProgramFiles\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 not found: winget install JRSoftware.InnoSetup' }
& $iscc /Q "$root\installer\barecut.iss"
if ($LASTEXITCODE -ne 0) { throw 'ISCC failed' }
Get-ChildItem "$root\dist\*-setup.exe" | ForEach-Object { '{0} ({1:N0} MB)' -f $_.FullName, ($_.Length / 1MB) }
