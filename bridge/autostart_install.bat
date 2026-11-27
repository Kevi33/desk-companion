@echo off
rem Startet die Bridge kuenftig unsichtbar bei jeder Windows-Anmeldung
rem (Verknuepfung im Autostart-Ordner). Rueckgaengig: autostart_uninstall.bat
setlocal
set "STARTUP=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup"
set "VBS=%STARTUP%\DeskCompanionBridge.vbs"
set "BAT=%~dp0start_bridge.bat"
> "%VBS%" echo Set sh = CreateObject("WScript.Shell")
>> "%VBS%" echo sh.CurrentDirectory = "%~dp0"
>> "%VBS%" echo sh.Environment("PROCESS")("DC_HIDDEN") = "1"
>> "%VBS%" echo sh.Run """%BAT%""", 0, False
echo Autostart eingerichtet: %VBS%
echo Die Bridge startet ab der naechsten Anmeldung im Hintergrund (Log: %~dp0bridge.log).
echo Beenden: stop_bridge.bat
pause
