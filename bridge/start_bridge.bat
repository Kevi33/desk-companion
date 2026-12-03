@echo off
rem ======================================================================
rem  Desk Companion Bridge – Start unter Windows
rem   1) legt beim ersten Start .venv an und installiert psutil
rem   2) setzt adb reverse tcp:8080 tcp:8080 (Fallback: adb forward + Push,
rem      denn Android 4.0.4 kennt adb reverse noch nicht)
rem   3) einmalig: su -c 'chmod 666 /sys/class/leds/*/brightness'
rem   4) startet server.py (der Server ueberwacht adb danach selbst weiter:
rem      Handy ab-/anstecken, Neustart usw.)
rem ======================================================================
setlocal EnableExtensions
chcp 65001 >nul
title Desk Companion Bridge
cd /d "%~dp0"

rem ---- 1) Python + venv ---------------------------------------------------
if not exist ".venv\Scripts\python.exe" (
  echo Erster Start: lege Python-Umgebung .venv an ...
  where py >nul 2>nul && (py -3 -m venv .venv) || (python -m venv .venv)
)
if not exist ".venv\Scripts\python.exe" (
  echo [FEHLER] Python 3.8+ nicht gefunden. Bitte von https://www.python.org/downloads/ installieren.
  if not defined DC_HIDDEN pause
  exit /b 1
)
set "PYEXE=%~dp0.venv\Scripts\python.exe"
"%PYEXE%" -c "import psutil, numpy, soundcard, lameenc, miniaudio" >nul 2>nul || (
  echo Installiere Abhaengigkeiten ^(psutil, Audio^) ...
  "%PYEXE%" -m pip install --disable-pip-version-check -q -r requirements.txt
)

rem ---- 2) adb suchen ------------------------------------------------------
set "ADB="
for %%A in (adb.exe) do if not "%%~$PATH:A"=="" set "ADB=%%~$PATH:A"
if not defined ADB if defined ANDROID_HOME if exist "%ANDROID_HOME%\platform-tools\adb.exe" set "ADB=%ANDROID_HOME%\platform-tools\adb.exe"
if not defined ADB if exist "%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe" set "ADB=%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe"
if not defined ADB if exist "%~dp0platform-tools\adb.exe" set "ADB=%~dp0platform-tools\adb.exe"

if defined ADB (
  echo adb: %ADB%
  "%ADB%" start-server >nul 2>nul
  "%ADB%" reverse tcp:8080 tcp:8080 >nul 2>nul && (
    echo [OK]   adb reverse tcp:8080 tcp:8080
  ) || (
    echo [INFO] adb reverse nicht verfuegbar ^(Android unter 5.0 oder kein Geraet^) -
    echo        nutze adb forward tcp:18090 tcp:8090, die Bridge pusht die Daten.
    "%ADB%" forward tcp:18090 tcp:8090 >nul 2>nul
  )
  echo [INFO] LED-Rechte per Root setzen ^(ggf. Superuser-Dialog am Handy bestaetigen^) ...
  "%ADB%" shell "su -c 'chmod 666 /sys/class/leds/*/brightness' && echo [OK]   LED-Schreibrechte gesetzt"
) else (
  echo [WARNUNG] adb nicht gefunden - Android SDK Platform-Tools installieren
  echo           oder adb.exe nach "%~dp0platform-tools\" kopieren.
)

rem ---- 3) Server ----------------------------------------------------------
echo.
echo Web-Konfigurator: http://localhost:8080/
"%PYEXE%" "%~dp0server.py" %*
if errorlevel 1 if not defined DC_HIDDEN pause
