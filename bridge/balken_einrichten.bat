@echo off
rem Automatische Fortschrittsbalken einrichten: alle Gradle-Builds (APK/AAB) + DaVinci Resolve.
rem Entfernen: balken_einrichten.bat --entfernen
setlocal
chcp 65001 >nul
cd /d "%~dp0"
set "PYEXE=%~dp0.venv\Scripts\python.exe"
if not exist "%PYEXE%" (
  where py >nul 2>nul && (set "PYEXE=py -3") || (set "PYEXE=python")
)
%PYEXE% balken_einrichten.py %*
echo.
pause
