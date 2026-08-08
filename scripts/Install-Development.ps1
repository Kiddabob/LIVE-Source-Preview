[CmdletBinding()]
param(
    [string]$ObsPath = "$env:ProgramFiles\obs-studio"
)

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$Dll = Join-Path $ProjectRoot 'dist\obs-plugins\64bit\live-source-preview.dll'
$ObsExe = Join-Path $ObsPath 'bin\64bit\obs64.exe'

if (-not (Test-Path $Dll)) { throw 'Plugin DLL not found. Run scripts\Build-Windows.ps1 first.' }
if (-not (Test-Path $ObsExe)) { throw "OBS was not found at $ObsPath" }
if (Get-Process obs64 -ErrorAction SilentlyContinue) { throw 'Close OBS Studio before installing the plugin.' }

$Dest = Join-Path $ObsPath 'obs-plugins\64bit'
New-Item -ItemType Directory -Path $Dest -Force | Out-Null
Copy-Item $Dll (Join-Path $Dest 'live-source-preview.dll') -Force
Write-Host 'Live Source Preview installed. Start OBS Studio.' -ForegroundColor Green
