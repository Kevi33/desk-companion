@echo off
rem ======================================================================
rem  Nur noetig, wenn du Masse in xperia_u_case.scad aenderst:
rem  erzeugt alle STL-Dateien neu in enclosure\ (eine Ebene hoeher).
rem  Voraussetzung: OpenSCAD (https://openscad.org) im PATH oder Standardpfad.
rem ======================================================================
setlocal
cd /d "%~dp0"
set "OS="
for %%A in (openscad.com openscad.exe) do if not defined OS if not "%%~$PATH:A"=="" set "OS=%%~$PATH:A"
if not defined OS if exist "%ProgramFiles%\OpenSCAD\openscad.com" set "OS=%ProgramFiles%\OpenSCAD\openscad.com"
if not defined OS if exist "%ProgramFiles%\OpenSCAD (Nightly)\openscad.com" set "OS=%ProgramFiles%\OpenSCAD (Nightly)\openscad.com"
if not defined OS (
  echo [FEHLER] OpenSCAD nicht gefunden. Installieren: winget install OpenSCAD.OpenSCAD
  pause
  exit /b 1
)
set "BACKEND="
"%OS%" --help 2>&1 | findstr /c:"backend" >nul && set "BACKEND=--backend=manifold"
call :one calibration 1_kalibrierblende
call :one front       2_huelle
call :one back        3_rueckrahmen_mit_fuessen
call :one plate       komplett_platte
call :one back_flat   optional_rueckrahmen_ohne_fuesse
call :one diffuser    optional_led_lichtleiter
call :one front       2_huelle_ohne_schlitz        "-D led_slot=false"
call :one plate       komplett_platte_ohne_schlitz "-D led_slot=false"
echo.
echo Fertig. STL-Dateien liegen in %~dp0..\
pause
exit /b 0

:one
echo Exportiere %2.stl ...
"%OS%" %BACKEND% -o "..\%2.stl" -D part=\"%1\" %~3 xperia_u_case.scad
exit /b 0
