@echo off
rem ======================================================================
rem  Richtet das Xperia U als reines Desk-Companion-Display ein.
rem  Zeigt zuerst nur den Plan und fragt dann, ob er ausgefuehrt werden soll.
rem  Optionen: --los  --deinstallieren  --rueckgaengig  --alle   (siehe README)
rem ======================================================================
setlocal
chcp 65001 >nul
cd /d "%~dp0"
set "PYEXE=%~dp0.venv\Scripts\python.exe"
if not exist "%PYEXE%" (
  where py >nul 2>nul && (set "PYEXE=py -3") || (set "PYEXE=python")
)
%PYEXE% handy_einrichten.py %*
echo.
pause
