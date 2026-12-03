@echo off
rem Installiert das Soundboard-Plugin in die Ajazz-Stream-Dock-Software und startet sie neu.
setlocal
cd /d "%~dp0"
set "PY=%~dp0.venv\Scripts\python.exe"
if not exist "%PY%" set "PY=python"
"%PY%" streamdock_plugin_installieren.py %*
pause
