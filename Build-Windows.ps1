[CmdletBinding()]
param(
    [ValidateSet('RelWithDebInfo','Release')]
    [string]$Configuration = 'RelWithDebInfo',
    [switch]$SkipInstaller
)

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$TemplateRoot = Join-Path $ProjectRoot '.obs-template'
$Dist = Join-Path $ProjectRoot 'dist'

function Require-Command([string]$Name, [string]$Hint) {
    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
        throw "$Name is required. $Hint"
    }
}

if (-not $IsWindows) { throw 'This build script must be run on Windows x64.' }
if (-not [Environment]::Is64BitOperatingSystem) { throw 'A 64-bit Windows system is required.' }

Require-Command git 'Install Git for Windows.'
Require-Command cmake 'Install CMake 3.30.5+ and Visual Studio 2022 with Desktop development with C++.'

$RequiredSdk = '10.0.22621.0'
$SdkInclude = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\Include\$RequiredSdk"
if (-not (Test-Path $SdkInclude)) {
    throw "Windows SDK $RequiredSdk is required. Open Visual Studio Installer > Build Tools 2022 > Modify > Individual components and install Windows 11 SDK ($RequiredSdk)."
}

function Remove-TreeWithRetry([string]$Path) {
    if (-not (Test-Path $Path)) { return }

    $attempts = 5
    for ($attempt = 1; $attempt -le $attempts; $attempt++) {
        try {
            Remove-Item $Path -Recurse -Force -ErrorAction Stop
            return
        }
        catch {
            if ($attempt -eq $attempts) {
                throw "Could not remove temporary build folder '$Path' after $attempts attempts. A sync/indexing process (commonly Dropbox or OneDrive) may be holding a Git file open. Pause syncing or copy the project to a local non-synced folder, then retry. Original error: $($_.Exception.Message)"
            }
            Write-Warning "Temporary build folder is locked; retrying cleanup ($attempt/$attempts)..."
            Start-Sleep -Milliseconds (400 * $attempt)
        }
    }
}

Remove-TreeWithRetry $TemplateRoot
New-Item -ItemType Directory -Path $TemplateRoot | Out-Null

Write-Host 'Downloading the official OBS plugin template/build helpers...' -ForegroundColor Cyan
git clone --depth 1 https://github.com/obsproject/obs-plugintemplate.git $TemplateRoot

# The current OBS template's Windows helper requests VERSION.zip for obs-studio.
# This project pins OBS 32.2.2 using the published GitHub source tar.gz SHA-256,
# so switch only that archive filename before invoking the official helper.
$windowsBuildspecHelper = Join-Path $TemplateRoot 'cmake\windows\buildspec.cmake'
$helperText = Get-Content $windowsBuildspecHelper -Raw
$helperText = $helperText.Replace('set(obs-studio_filename "VERSION.zip")', 'set(obs-studio_filename "VERSION.tar.gz")')
if ($helperText -notmatch 'set\(obs-studio_filename "VERSION\.tar\.gz"\)') {
    throw 'Could not adapt the OBS template Windows source archive to VERSION.tar.gz.'
}
Set-Content -Path $windowsBuildspecHelper -Value $helperText -Encoding UTF8

# Keep the official template build infrastructure, then overlay this plugin.
Copy-Item (Join-Path $ProjectRoot 'CMakeLists.txt') $TemplateRoot -Force
Copy-Item (Join-Path $ProjectRoot 'CMakePresets.json') $TemplateRoot -Force
Copy-Item (Join-Path $ProjectRoot 'buildspec.json') $TemplateRoot -Force
Remove-Item (Join-Path $TemplateRoot 'src') -Recurse -Force
Copy-Item (Join-Path $ProjectRoot 'src') $TemplateRoot -Recurse -Force

Push-Location $TemplateRoot
try {
    $env:CI = '1'
    Write-Host 'Building Live Source Preview against OBS 32.2.2...' -ForegroundColor Cyan
    & pwsh -NoProfile -ExecutionPolicy Bypass -File '.github/scripts/Build-Windows.ps1' -Configuration $Configuration
    if ($LASTEXITCODE -ne 0) { throw "OBS template build failed with exit code $LASTEXITCODE" }
}
finally {
    Pop-Location
}

$pluginDll = Get-ChildItem $TemplateRoot -Recurse -Filter 'live-source-preview.dll' |
    Where-Object { $_.FullName -match "release|RelWithDebInfo|Release" } |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1

if (-not $pluginDll) { throw 'Build completed but live-source-preview.dll could not be located.' }

$pluginDest = Join-Path $Dist 'obs-plugins\64bit'
New-Item -ItemType Directory -Path $pluginDest -Force | Out-Null
Copy-Item $pluginDll.FullName (Join-Path $pluginDest 'live-source-preview.dll') -Force
Write-Host "Plugin DLL: $pluginDest\live-source-preview.dll" -ForegroundColor Green

if (-not $SkipInstaller) {
    $iscc = @(
        "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe",
        "$env:ProgramFiles\Inno Setup 7\ISCC.exe",
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
    ) | Where-Object { Test-Path $_ } | Select-Object -First 1

    if (-not $iscc) {
        Write-Warning 'Inno Setup 6 or 7 was not found. The plugin DLL was built successfully.'
        Write-Host 'Install Inno Setup 6 or 7, then run scripts\Build-Installer.ps1.' -ForegroundColor Yellow
        exit 0
    }

    & $iscc (Join-Path $ProjectRoot 'installer\LiveSourcePreview.iss')
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed with exit code $LASTEXITCODE" }

    Write-Host 'Installer created in dist\.' -ForegroundColor Green
}
