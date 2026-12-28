# Hinweise für Claude-Sitzungen

## Arbeitsweise
- **Ausnahme Branch `esp32-display`:** Firmware fürs ESP32-Touchdisplay (Nachfolger des Xperia U). Dieser Branch wird
  **nicht** nach `main` gemergt, bis der Nutzer es sagt (`main` behält die Android-APK). Nur den Branch pushen;
  `main` bei Bedarf hier hineinmergen, nicht umgekehrt.
- **Immer in `main` mergen:** Nach jedem Commit auf einem Arbeits-Branch (z. B. `claude/...` im Worktree)
  den Branch ohne Nachfrage in `main` übernehmen. Ist `main` im Haupt-Checkout `F:\Deesk companion`
  ausgecheckt: `git -C "F:/Deesk companion" merge --ff-only --autostash <branch>` (per Bash), damit dort
  offene, nicht committete Änderungen erhalten bleiben. Geht kein Fast-Forward, normal mergen und
  Konflikte sauber lösen.
- **Immer pushen:** Nach dem Merge `main` (und den Arbeits-Branch) ohne Nachfrage zu GitHub pushen
  (`git -C "F:/Deesk companion" push origin main`). Vorher `git fetch` und neue Commits auf `origin/main`
  zuerst übernehmen.
- **Cloud-Sitzungen (claude.ai/code):** Dort gibt es den Haupt-Checkout nicht. Nach dem Push einen PR anlegen und
  ihn ohne Nachfrage direkt in `main` mergen (Squash). Die APK dort nicht nach `dist/` legen – sie ist mit einem
  fremden Debug-Schlüssel signiert und ließe sich nicht über die installierte App spielen; bauen am PC.
- Antworten, Commit-Nachrichten und Kommentare auf Deutsch mit korrekten Umlauten.

## Projekt
- `android-app/`: Kiosk-App für das Sony Xperia U (Android 4.0.4, API 15, kein Root). Bauen:
  `cd android-app && ./gradlew.bat assembleDebug lintDebug`. Bei Änderungen `versionCode`/`versionName`
  in `app/build.gradle` hochzählen und die APK als `dist/desk-companion-<version>-debug.apk` ablegen
  (alte APK aus `dist/` entfernen; `handy_einrichten.py` nimmt die neueste). Reihenfolge: erst die neue APK
  kopieren, dann die alte mit `git rm` entfernen – sonst löscht `git rm` den leeren Ordner und `cp` schlägt fehl.
- `bridge/`: Python-Bridge am PC, spricht über adb mit dem Handy. adb liegt unter
  `%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe` (in Git-Bash `MSYS_NO_PATHCONV=1`
  setzen, sonst werden Pfade wie `/sdcard` umgebogen). Das Handy kennt `input keyevent`, aber kein `input tap`.
- `esp32-display/gehaeuse/`: Gehäuse fürs CrowPanel 5" (`quelle/crowpanel5_case.scad`), gleicher Ablauf wie `enclosure/`.
- `enclosure/`: Gehäuse in OpenSCAD (`quelle/xperia_u_case.scad`, OpenSCAD 2021.01). STLs über
  `quelle/export_stl.sh` bzw. `.bat` neu erzeugen; OpenSCAD mit `-D part="..."` per Bash aufrufen,
  PowerShell verschluckt die Anführungszeichen.
