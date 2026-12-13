@echo off
rem Entfernt den Autostart der Bridge (Aufgabe und ggf. alten Eintrag im Autostart-Ordner).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0autostart.ps1" -Remove
pause
