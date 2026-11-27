@echo off
rem Beendet eine (auch unsichtbar gestartete) Bridge ueber ihre PID-Datei.
setlocal
cd /d "%~dp0"
if not exist bridge.pid (
  echo Keine laufende Bridge gefunden ^(bridge.pid fehlt^).
  goto :end
)
set /p PID=<bridge.pid
taskkill /PID %PID% /T /F >nul 2>nul && echo Bridge ^(PID %PID%^) beendet. || echo Prozess %PID% laeuft nicht mehr.
del bridge.pid >nul 2>nul
:end
timeout /t 3 >nul
