#!/usr/bin/env sh
# ======================================================================
#  Desk Companion Bridge – Start unter Linux/macOS
#   1) legt beim ersten Start .venv an und installiert psutil
#   2) setzt adb reverse tcp:8080 tcp:8080 (Fallback: adb forward + Push,
#      denn Android 4.0.4 kennt adb reverse noch nicht)
#   3) einmalig: su -c 'chmod 666 /sys/class/leds/*/brightness'
#   4) startet server.py (überwacht adb danach selbst weiter)
# ======================================================================
set -u
cd "$(dirname "$0")" || exit 1

if [ ! -x .venv/bin/python ]; then
  echo "Erster Start: lege Python-Umgebung .venv an ..."
  python3 -m venv .venv || { echo "[FEHLER] python3 (mit venv) fehlt – z. B. 'sudo apt install python3-venv'"; exit 1; }
fi
if ! .venv/bin/python -c "import psutil, numpy, soundcard, lameenc, miniaudio" 2>/dev/null; then
  echo "Installiere Abhängigkeiten (psutil) ..."
  .venv/bin/python -m pip install --disable-pip-version-check -q -r requirements.txt || exit 1
fi

ADB="$(command -v adb 2>/dev/null || true)"
for cand in "${ANDROID_HOME:-}/platform-tools/adb" "$HOME/Android/Sdk/platform-tools/adb" \
            "$HOME/Library/Android/sdk/platform-tools/adb" "./platform-tools/adb"; do
  [ -z "$ADB" ] && [ -x "$cand" ] && ADB="$cand"
done

if [ -n "$ADB" ]; then
  echo "adb: $ADB"
  "$ADB" start-server >/dev/null 2>&1
  if "$ADB" reverse tcp:8080 tcp:8080 >/dev/null 2>&1; then
    echo "[OK]   adb reverse tcp:8080 tcp:8080"
  else
    echo "[INFO] adb reverse nicht verfügbar (Android < 5.0 oder kein Gerät) –"
    echo "       nutze adb forward tcp:18090 tcp:8090, die Bridge pusht die Daten."
    "$ADB" forward tcp:18090 tcp:8090 >/dev/null 2>&1
  fi
  echo "[INFO] LED-Rechte per Root setzen (ggf. Superuser-Dialog am Handy bestätigen) ..."
  "$ADB" shell "su -c 'chmod 666 /sys/class/leds/*/brightness' && echo '[OK]   LED-Schreibrechte gesetzt'"
else
  echo "[WARNUNG] adb nicht gefunden – Android SDK Platform-Tools installieren."
fi

echo
echo "Web-Konfigurator: http://localhost:8080/"
exec .venv/bin/python server.py "$@"
