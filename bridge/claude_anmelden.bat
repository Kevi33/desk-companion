@echo off
rem ======================================================================
rem  Meldet Claude Code (Terminal-Version) mit deinem Claude-Abo an, damit
rem  das Display die Nutzungslimits (Sitzung / Woche) anzeigen kann.
rem  Es öffnet sich der Browser: dort einfach selbst anmelden und zustimmen.
rem  Die Anmeldung landet in %USERPROFILE%\.claude\.credentials.json –
rem  die Bridge liest sie von dort (nur lesen, nie weitergeben).
rem ======================================================================
setlocal
chcp 65001 >nul
where claude >nul 2>nul || (
  echo [FEHLER] Claude Code ist nicht installiert: https://claude.com/claude-code
  pause
  exit /b 1
)
echo Pruefe Anmeldung ...
claude auth status | findstr /c:"\"loggedIn\": true" >nul && (
  echo Claude Code ist bereits angemeldet.
  goto refresh
)
echo.
echo Gleich oeffnet sich der Browser. Dort mit deinem Claude-Konto anmelden und
echo "Autorisieren" bestaetigen. Danach hier weiter.
echo.
claude auth login --claudeai
claude auth status | findstr /c:"\"loggedIn\": true" >nul || (
  echo [FEHLER] Anmeldung nicht abgeschlossen - einfach noch einmal starten.
  pause
  exit /b 1
)
echo Angemeldet.

:refresh
rem Laufende Bridge sofort neu abfragen lassen (falls sie gerade laeuft)
curl.exe -s -m 3 -X POST -H "Content-Type: application/json" -d "{}" http://127.0.0.1:8080/api/claude/refresh >nul 2>nul && echo Bridge fragt die Limits jetzt neu ab.
echo.
echo Fertig. Das Display zeigt die Claude-Karten, sobald die Bridge laeuft.
pause
