@echo off
setlocal
cd /d "%~dp0"
where pwsh >nul 2>nul
if errorlevel 1 (
  echo PowerShell 7 ^(pwsh^) was not found.
  echo Install PowerShell 7, Visual Studio 2022 C++ tools, CMake 3.30.5+ and Git, then run this again.
  pause
  exit /b 1
)
pwsh -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Build-Windows.ps1"
set ERR=%ERRORLEVEL%
echo.
if %ERR%==0 (
  echo Build finished. Check the dist folder for the plugin and installer.
) else (
  echo Build failed with exit code %ERR%.
)
pause
exit /b %ERR%
