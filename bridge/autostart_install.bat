@echo off
rem Startet die Bridge kuenftig unsichtbar bei jeder Windows-Anmeldung - ueber eine Aufgabe der
rem Aufgabenplanung, damit sie nicht hinter den anderen Autostart-Programmen warten muss.
rem Rueckgaengig: autostart_uninstall.bat
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0autostart.ps1"
pause
