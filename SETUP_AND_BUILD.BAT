@echo off
setlocal
cd /d "%~dp0"
rem SPDX-License-Identifier: GPL-3.0-or-later
 echo Discovering Secrets 2.0.6 - complete dependency setup (development PC only)
 echo Downloads build tools, Python, Windows SDK with WPD, libraries including PDFium and AI model; installs missing tools.
 echo Administrator consent may be required by official installers.
 echo Never run this setup on an evidence computer. Internet is required here.
choice /M "Proceed with dependency setup and build"
if errorlevel 2 exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\setup_build.ps1"
if errorlevel 1 (echo Setup or build failed. See SETUP_BUILD.log. & pause & exit /b 1)
echo Open portable-2.0.6\DiscoveringSecrets.exe on a Windows test computer.
pause
