[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$Dll = Join-Path $ProjectRoot 'dist\obs-plugins\64bit\live-source-preview.dll'
if (-not (Test-Path $Dll)) { throw 'dist\obs-plugins\64bit\live-source-preview.dll does not exist. Run Build-Windows.ps1 first.' }

$iscc = @(
    "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 7\ISCC.exe",
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 or 7 was not found.' }

& $iscc (Join-Path $ProjectRoot 'installer\LiveSourcePreview.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed with exit code $LASTEXITCODE" }
