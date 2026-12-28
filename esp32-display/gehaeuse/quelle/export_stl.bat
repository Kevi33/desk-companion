@echo off
rem Nur noetig, wenn du Masse in crowpanel5_case.scad aenderst: erzeugt alle STLs neu in gehaeuse\.
setlocal
cd /d "%~dp0"
set "OS="
for %%A in (openscad.com openscad.exe) do if not defined OS if not "%%~$PATH:A"=="" set "OS=%%~$PATH:A"
if not defined OS if exist "%ProgramFiles%\OpenSCAD\openscad.com" set "OS=%ProgramFiles%\OpenSCAD\openscad.com"
if not defined OS (
  echo [FEHLER] OpenSCAD nicht gefunden. Installieren: winget install OpenSCAD.OpenSCAD
  pause
  exit /b 1
)
call :one calibration 1_kalibrierrahmen
call :one front       2_frontschale
call :one base        3_boden_mit_rueckwand
call :one diffuser    4_led_diffusor_weiss
call :one led_lid     5_led_traeger
rem Variante mit zusaetzlichen seitlichen Oeffnungen fuer gerade USB-C-Stecker
call :one front       2_frontschale_usb_seitlich "-D usb_side=true"
echo Fertig. STL-Dateien liegen in %~dp0..\
pause
exit /b 0

:one
echo Exportiere %2.stl ...
"%OS%" -o "..\%2.stl" -D part=\"%1\" %~3 crowpanel5_case.scad
exit /b 0
