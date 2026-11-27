@echo off
setlocal
set "VBS=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup\DeskCompanionBridge.vbs"
if exist "%VBS%" (
  del "%VBS%"
  echo Autostart entfernt.
) else (
  echo Kein Autostart-Eintrag gefunden.
)
pause
