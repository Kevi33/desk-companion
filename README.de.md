# Desk Companion – Sony Xperia U als PC-Statusdisplay

[![English](https://img.shields.io/badge/lang-English-blue?style=for-the-badge)](README.md)
[![Deutsch](https://img.shields.io/badge/Sprache-Deutsch-black?style=for-the-badge)](README.de.md)

Ein ausrangiertes **Sony Xperia U (ST25i, Android 4.0.4)** wird zum Tischdisplay neben dem PC:
CPU/GPU/RAM, Downloads, Task-Fortschritt und **Claude-Code-Nutzungslimits** im Aktiv-Modus –
eine animierte **„Slime“-Punktmatrix** (Metaballs) im Idle-Modus. Die transparente RGB-LED-Leiste
zeigt Fortschritt und Status, das Display geht mit dem PC an und aus. Alles läuft über **ein
USB-Kabel** (Strom + Daten), WLAN und Mobilfunk am Handy bleiben aus.

Die Funktionen orientieren sich an [Clawdmeter](https://github.com/HermannBjorgvin/Clawdmeter)
(Session-/Wochenlimit mit Reset-Countdown, Pace-Marker, Fable-Anteil, Attention-Alerts über
Claude-Code-Hooks, Aktivität, Glocke, Statuszeile, Paletten) – plus eigene Erweiterungen wie Wetter-Seite,
3D-Punktanimationen, LED-Leiste und Gehäuse. Von Clawdmeter wurden **keine** Assets (Clawd-Figur, Schriften) übernommen.

| Idle: Slime-Matrix | Aktiv: Metriken + Task | Claude braucht dich |
|---|---|---|
| ![Idle](docs/screenshots/display_idle_matrix.png) | ![Aktiv](docs/screenshots/display_aktiv_task.png) | ![Alert](docs/screenshots/display_alert.png) |

| Morph Aktiv → Idle (1 s) | Hochkant: Metriken | Hochkant: Matrix 8 × 14 |
|---|---|---|
| ![Morph](docs/screenshots/display_morph.png) | ![Hochkant](docs/screenshots/display_hochkant.png) | ![Hochkant Matrix](docs/screenshots/display_hochkant_matrix.png) |

| Hülle (Kabel unten) | Rückseite: Klickrahmen + 4 Füße | Hochkant (beide Richtungen) |
|---|---|---|
| ![Gehäuse](docs/screenshots/gehaeuse_front.png) | ![Rückseite](docs/screenshots/gehaeuse_hinten.png) | ![Hochkant](docs/screenshots/gehaeuse_hochkant.png) |

*(Display-Screenshots aus dem Android-Emulator, skaliert; das Xperia U zeigt 854 × 480 bzw. hochkant 480 × 854 Pixel 1:1.)*

![Wetter-Seite](docs/screenshots/wetter.jpg)

*Wetter-Seite: klar, Sonnenuntergang, Regen, Gewitter, Sternennacht und Schnee (Zeichenroutinen der App am PC mit
Beispieldaten gerendert; am Handy ist alles animiert).*

---

## Inhalt

```
android-app/   Kiosk-App (Java, API 15, reines Android-SDK, Canvas + ValueAnimator)
bridge/        PC-Bridge (Python + psutil): /stats, Web-Konfigurator, adb, Claude, Hooks
streamdock-plugin/  Soundboard-Plugin für das Stream Deck (Ajazz/MiraBox)
enclosure/     fertige STL-Dateien fürs Gehäuse (Bambu Lab), Quelle in enclosure/quelle/
dist/          fertig gebaute APK
docs/          Screenshots
```

```mermaid
flowchart LR
    subgraph PC
        M[psutil + GPU-PDH] --> S[server.py :8080]
        H[Claude-Code-Hooks<br/>claude_hook.py] -->|POST /hook| S
        T[Builds/Skripte<br/>progress.py] -->|POST /progress| S
        C[Claude-Usage<br/>api.anthropic.com] --> S
        W[Browser<br/>localhost:8080] <--> S
    end
    S <-->|USB: adb forward 18090→8090<br/>Push alle 300 ms| A
    S -.->|ab Android 5: adb reverse 8080<br/>App pollt /stats| A
    subgraph Xperia U
        A[Kiosk-App] --> D[Canvas 60 FPS]
        A --> L[/sys/class/leds RGB/]
    end
```

> **Wichtig zu `adb reverse`:** Den Befehl gibt es erst ab **Android 5.0** – auf dem Xperia U
> (Android 4.0.4) schlägt er fehl. Deshalb ist alles doppelt gebaut: Die App pollt wie gewünscht
> `http://localhost:8080/stats` per `HttpURLConnection` (funktioniert mit `adb reverse`), **und**
> sie lauscht auf `127.0.0.1:8090`. Die Bridge erkennt den Fehler und schaltet automatisch auf
> `adb forward tcp:18090 tcp:8090` um und **pusht** dieselben JSON-Frames alle 300 ms. Für dich
> ändert sich nichts – es läuft einfach.

---

## Schnellstart

1. **Handy vorbereiten** (einmalig, siehe unten): USB-Debugging an, Bildschirmsperre aus, Root für die LEDs.
2. **Handy einrichten:** `bridge\handy_einrichten.bat` – zeigt erst nur den Plan (APK installieren, unnötige Apps
   umkehrbar deaktivieren, Desk Companion als Startbildschirm, WLAN/Daten aus) und fragt dann nach.
   Von Hand geht es auch: `adb install -r dist\desk-companion-<version>-debug.apk`, Home drücken → „Desk Companion“ → **Immer**.
3. **Bridge starten:** `bridge\start_bridge.bat` (Windows) bzw. `./bridge/start_bridge.sh` (Linux/macOS).
4. **Konfigurieren:** <http://localhost:8080/> öffnen – Paletten, Animation, LEDs usw. greifen live.
5. **Claude-Hooks einrichten:** `python bridge\install_hooks.py` (zeigt die Änderungen und fragt nach).
6. **Gehäuse drucken:** `enclosure\komplett_platte.stl` in Bambu Studio ziehen (vorher die Kalibrierblende).

---

## 1. Handy vorbereiten (Sony Xperia U, Android 4.0.4)

| Schritt | Wo |
|---|---|
| USB-Debugging einschalten | Einstellungen → Entwickleroptionen → **USB-Debugging** |
| „Wach bleiben (beim Laden)“ **aus** lassen | Entwickleroptionen – sonst kann das Display nie automatisch ausgehen (die App setzt es zusätzlich selbst auf aus) |
| Bildschirmsperre auf **Keine** | Einstellungen → Sicherheit → Bildschirmsperre |
| WLAN/Mobilfunk/Bluetooth aus | wird nicht gebraucht |
| ADB-Treiber (Windows) | Windows 11 richtet den Treiber für das Xperia U selbst ein (WinUSB); USB-Debugging an und einmal neu einstecken. Nur wenn `adb devices` leer bleibt: Sony-ADB-Treiber |
| Root (nur für die LED-Leiste) | ohne Root gehören die LED-Dateien `root` und lassen sich nicht schreiben (auch `pm disable`/`svc wifi` scheitern dann). Root-Verfahren passend zur Firmware (6.1.1.B.1.54, Android 4.0.4) selbst wählen; Superuser muss `su` für **Shell** und die App erlauben, danach Bridge neu starten |

Android 4.0.4 fragt **nicht** nach einer RSA-Freigabe für adb – nach dem Einstecken genügt `adb devices`.

### Automatisch einrichten: `handy_einrichten.bat`

```powershell
bridge\handy_einrichten.bat
```

Das Skript liest die App-Liste des Handys und zeigt zuerst nur den **Plan** – geändert wird erst nach deinem „j“:

| Schritt | Umkehrbar? |
|---|---|
| Desk Companion installieren bzw. aktualisieren (neueste APK aus `dist\`) | – |
| Vorinstallierte Apps ohne Aufgabe **deaktivieren** (`pm disable`: Google-Apps, Sony-Musik/Album/Kamera/Timescape/Update-Center, Facebook, McAfee, OfficeSuite …). Sie bleiben auf dem Handy, starten aber nie wieder. | ja |
| Sony-Launcher deaktivieren → Desk Companion ist der einzige Startbildschirm (mit Root; sonst einmal „Immer“ antippen) | ja |
| WLAN und mobile Daten aus | ja |
| **Nur auf ausdrücklichen Wunsch** (`--deinstallieren` bzw. zweite Frage): selbst installierte Apps endgültig löschen – mit eigener Rückfrage „JA“ | **nein** |

Nie angefasst werden Systemkomponenten, Telefon-/Einstellungs-Dienste, Tastatur, Sperrbildschirm, die Treiber von
ST-Ericsson und die Root-Verwaltung (Superuser/SuperSU). Was geändert wurde, steht in `bridge\handy_einrichtung.json`.

```powershell
bridge\handy_einrichten.bat --alle          # Plan inkl. aller Pakete, die bleiben
bridge\handy_einrichten.bat --los           # ohne Rückfrage ausführen (umkehrbar)
bridge\handy_einrichten.bat --rueckgaengig  # alles Deaktivierte wieder einschalten, WLAN/Daten wieder an
```

Bei der ersten Root-Abfrage am Handy „Zulassen“ (und „Merken“) antippen.

### Von Hand

```powershell
adb install -r dist\desk-companion-<version>-debug.apk
```

Danach Home drücken → „Desk Companion“ → **Immer**. Die App ist jetzt der Launcher (Kiosk).
**Notausgang:** 3 Sekunden oben links aufs Display drücken (oder im Web-UI „Android-Einstellungen“)
öffnet die Android-Einstellungen. Schiebt sich eine andere App davor (z. B. eine Absturzmeldung), holt die dauerhafte
Benachrichtigung „Desk Companion – zurück zur App“ (Statusleiste vom oberen Rand herunterziehen) die App wieder nach vorn. Zurück zum normalen Launcher: Einstellungen → Apps → Desk Companion →
„Standardeinstellungen löschen“.

### Was die App selbst einstellt
* Bildschirm-Timeout = `display.sleep_timeout_s` (Standard **15 s**) und „Wach bleiben beim Laden“ = aus
  (`WRITE_SETTINGS` ist unter Android 4.0 eine normale Berechtigung).
* Medienlautstärke auf Maximum (die Glocke wird über die eigene Lautstärke-Einstellung skaliert).
* Tastensperre wird deaktiviert. Die Anzeige dreht mit dem Lagesensor: quer (USB-Buchse unten) oder hochkant in
  beide Richtungen – unabhängig von „Automatisch drehen“ in den Android-Einstellungen (festlegbar über `display.orientation`).

---

## 2. APK selbst bauen

Voraussetzungen: **JDK 17 oder neuer** (getestet mit JDK 21) und Android SDK mit **Platform 36** und
**Build-Tools 35+** (Android Studio installiert beides). Der SDK-Pfad steht in
`android-app/local.properties` (`sdk.dir=…`) oder in der Umgebungsvariablen `ANDROID_HOME`.

```powershell
cd android-app
.\gradlew.bat assembleDebug
```

Linux/macOS:

```sh
cd android-app && ./gradlew assembleDebug
```

Ergebnis: `android-app/app/build/outputs/apk/debug/app-debug.apk`

```powershell
adb install -r android-app\app\build\outputs\apk\debug\app-debug.apk
```

Technik: `minSdkVersion 15` / `targetSdkVersion 15`, reines Java, **kein** AndroidX/Kotlin/Compose,
keine externen Bibliotheken. Android-Lint prüft beim Build auf API-Level-Verstöße (`./gradlew lintDebug`;
`NewApi` ist als Fehler eingestellt). Die APK ist klein (~130 KB) und JAR-signiert (v1), wie Android 4.0 es braucht.

> Eine Debug-APK ist mit dem Debug-Schlüssel des Rechners signiert, auf dem sie gebaut wurde. Zum Aktualisieren einer
> installierten App also auf demselben Rechner bauen (oder die alte App vorher deinstallieren).

---

## 3. PC-Bridge

```powershell
bridge\start_bridge.bat
```

```sh
./bridge/start_bridge.sh
```

Das Skript
1. legt beim ersten Start `bridge/.venv` an und installiert `psutil`,
2. setzt `adb reverse tcp:8080 tcp:8080` – und fällt automatisch auf `adb forward tcp:18090 tcp:8090` zurück,
3. führt einmalig `adb shell "su -c 'chmod 666 /sys/class/leds/*/brightness'"` aus
   (Superuser-Dialog am Handy bestätigen; das verschachtelte Quoting ist nötig, damit `su -c` den ganzen Befehl bekommt),
4. startet `server.py`. **Der Server überwacht adb danach selbst:** Wird das Handy neu eingesteckt oder neu gestartet,
   setzt er reverse/forward und die LED-Rechte erneut und schickt einen Wake-Broadcast.

Web-Konfigurator: <http://localhost:8080/>

Direkt starten (ohne Skript): `bridge\.venv\Scripts\python.exe bridge\server.py` (Optionen: `--port`, `--host`, `--no-adb`, `-v`).

### Automatisch mit Windows starten
* `bridge\autostart_install.bat` – startet die Bridge künftig unsichtbar bei jeder Anmeldung (Log: `bridge\bridge.log`).
  Dafür legt es eine Aufgabe „DeskCompanionBridge“ in der Aufgabenplanung an (einmal Adminrechte bestätigen); anders
  als der Autostart-Ordner wartet sie nicht, bis Windows alle anderen Autostart-Programme gestartet hat.
* `bridge\autostart_uninstall.bat` – entfernt das wieder. `bridge\stop_bridge.bat` beendet eine laufende Bridge.

Linux (systemd-User-Dienst), z. B. `~/.config/systemd/user/desk-companion.service`:

```ini
[Unit]
Description=Desk Companion Bridge
[Service]
ExecStart=%h/Desk-Companion/bridge/start_bridge.sh
Restart=on-failure
[Install]
WantedBy=default.target
```

`systemctl --user enable --now desk-companion`

### Endpunkte

| Methode | Pfad | Zweck |
|---|---|---|
| GET | `/stats` | Frame fürs Handy (CPU, RAM, GPU, Netz, Tasks, Claude, Alerts, `idle`, Konfiguration und Wetter bei Änderung) |
| GET | `/` | Web-Konfigurator |
| GET/POST | `/api/config` | Konfiguration lesen / teilweise ändern (wird in `bridge/config.json` gespeichert) |
| POST | `/progress` | Task-Fortschritt melden |
| POST | `/idle` | `{"idle": false, "seconds": 300}` hält das Display aktiv, `{"mode": "auto"}` zurück auf Automatik |
| POST | `/hook` | Ereignisse von `claude_hook.py` |
| POST | `/api/focus` | aktuellen Alarm „öffnen“ (Programm nach vorn), optional `{"seq": n}` |
| POST | `/api/dismiss` | aktuellen Alarm verwerfen, optional `{"seq": n}` |
| POST | `/api/weather/refresh` | Wetter sofort abrufen |
| GET | `/api/state` | alles für das Web-UI (Geräte, adb, Verlauf, Wetter-Status) |

Der Server lauscht nur auf `127.0.0.1`. Schreibende Anfragen mit fremdem `Origin` und fremde `Host`-Header
werden abgewiesen (Schutz gegen bösartige Webseiten im Browser).

### Wann ist der PC „aktiv“?
Aktiv, sobald mindestens eins zutrifft: CPU ≥ 25 %, GPU ≥ 30 %, Download ≥ 1,5 MB/s (jeweils ≥ 2 s lang),
ein Task läuft, Claude Code arbeitet (Hooks) oder ein Alert ist offen. Nach 30 s Ruhe morpht das
Display in die Matrix. Alle Schwellen sind im Web-UI einstellbar; dort gibt es auch „Immer Metriken“/„Immer Matrix“.
GPU-Last kommt unter Windows herstellerunabhängig aus den Leistungsindikatoren („GPU Engine“, wie im Task-Manager),
unter Linux aus `gpu_busy_percent` (AMD) bzw. `nvidia-smi`.

---

## 4. Task-Fortschritt melden

```powershell
# Prozentwert (Balken, LED-Verlauf Orange → Cyan → Grün)
curl.exe -X POST localhost:8080/progress -H "Content-Type: application/json" -d "{\"id\":\"build\",\"label\":\"Gradle Build\",\"progress\":42}"
# fertig / Fehler / entfernen
curl.exe -X POST localhost:8080/progress -H "Content-Type: application/json" -d "{\"id\":\"build\",\"state\":\"done\"}"
```

Bequemer mit dem Hilfsskript:

```powershell
python bridge\progress.py set render 63 --label "Blender" --eta 120
python bridge\progress.py run --label "npm install" -- npm install
python bridge\progress.py idle off 600
```

`run` markiert den Befehl als laufenden Task (Lauflicht), setzt danach „fertig“/„Fehler“ und gibt den Exit-Code durch.
Ohne Prozentangabe zeigt das Display ein Lauflicht, die LED pulsiert in der Akzentfarbe.

### Automatische Balken: Builds und Renders
Einmal `bridge\balken_einrichten.bat` ausführen (entfernen: `balken_einrichten.bat --entfernen`). Danach erscheinen
Balken ohne weiteres Zutun:

| Was | Erkennung | Anzeige |
|---|---|---|
| **APK/AAB bauen – jedes Gradle-Projekt**, egal ob aus VS Code, Terminal, Android Studio, `expo run:android`, Flutter | globales Gradle-Skript `~/.gradle/init.d/desk-companion.gradle` | „MeineApp · AAB bauen“ mit echten Prozent (erledigte / alle Gradle-Schritte) und aktuellem Schritt, am Ende „fertig“ oder „Fehler“ |
| **DaVinci-Resolve-Render** | Skript in Resolve: einmal pro Sitzung *Arbeitsbereich → Skripte → Desk Companion Render-Balken* starten | „DaVinci · Timeline“ mit Prozent und Restzeit |
| beliebiger Befehl | `python bridge\progress.py run --label "npm install" -- npm install` | Lauflicht, danach fertig/Fehler |
| eigene Skripte | `progress.py set <id> <prozent> --label … --eta …` oder `POST /progress` | echte Prozent, Restzeit |

Ist etwas fertig, läutet die Glocke am Handy (bei Fehlern der Alarmton) und das Ergebnis bleibt 1,5–2 Minuten stehen
(abschaltbar im Web-UI: „Glocke, wenn ein Build/Render fertig ist“). Läuft die Bridge nicht, merken Builds nichts davon;
ein einzelner Build ohne Balken: `-PdeskProgress=false`. Bei DaVinci geht es nur über das Skript in Resolve, weil sich die
kostenlose Version nicht von außen abfragen lässt. Bis zu drei Balken gleichzeitig, der wichtigste steht unten auf dem
Display (weitere als „+2“).

---

## 5. Claude Code: Nutzungslimits und Alerts

### Limits (Sitzung 5 h, Woche, Fable, Spend)
Wie bei Clawdmeter liest die Bridge die Anmeldung von Claude Code (nur lesen, nie erneuern) und fragt
`api.anthropic.com/api/oauth/usage` ab – höchstens alle 2 Minuten, standardmäßig alle 5 Minuten
(schneller während Claude arbeitet, langsamer ohne laufendes 5-h-Fenster; ein 429 pausiert genau so lange,
wie der Server verlangt). Ohne lesbares Token fragt sie `claude -p /usage` (sendet keine Nachricht).

Damit das klappt, muss **Claude Code im Terminal** mit deinem Abo angemeldet sein:

```powershell
claude
```

… und dort `/login` – oder einfach `bridge\claude_anmelden.bat` doppelklicken (öffnet den Browser, du meldest dich selbst an). Alternativ ein langlebiges Token:

```powershell
claude setup-token
setx CLAUDE_CODE_OAUTH_TOKEN "<Token aus setup-token>"
```

(Danach die Bridge neu starten.) Die Anmeldung der Claude-Desktop-App allein reicht nicht. Solange keine
Terminal-Anmeldung gefunden wird, zeigt das Display rechts die große Uhr mit „Claude: Nicht angemeldet“;
sobald sie da ist, erscheinen die Karten mit Prozent, Balken, Pace-Marker und Reset-Countdown.
Mehrere Konten: im Web-UI bzw. `config.json` unter `claude.config_dirs` eintragen.

### Hooks (Alerts, Aktivität)

```powershell
python bridge\install_hooks.py
```

Trägt `claude_hook.py` für `UserPromptSubmit`, `PostToolUse`, `Stop`, `Notification`, `PreToolUse(AskUserQuestion)`,
`SessionEnd` und `PermissionRequest` in `~/.claude/settings.json` ein (zeigt vorher ein Diff, legt `settings.json.bak` an, lässt fremde Hooks in Ruhe).
Entfernen: `python bridge\install_hooks.py --uninstall`.

Dann zeigt das Display: **„Frage an dich“**, **„Erlaubnis nötig!“**, **„MCP-Anfrage!“** (optional „Wartet auf dich!“)
als pulsierendes Banner, die LED blinkt, ein einzelner weicher Hinweiston erklingt (Marimba, Win11-Stil). Das Maskottchen (drei Slime-Punkte oben links) hüpft
bei jedem neuen Prompt und atmet schneller, je mehr Tools laufen. Übertragen werden nur Ereignisname, Sitzungs-ID,
Projektordner und – bei Alerts – die Prozesskette des Hooks (PIDs + Programmnamen, siehe unten); keine Prompts, keine Tool-Daten.
Ausnahme ist das Genehmigungs-Pop-up (nächster Abschnitt): Dafür geht der Inhalt der Anfrage ans Handy.

### Am Handy genehmigen

Braucht Claude Code eine Erlaubnis, erscheint am Handy ein Pop-up mit Ton: Befehl, Datei oder Plan stehen darin, dazu
**Genehmigen**, **Ablehnen** und **Am PC** (schließt das Pop-up und holt Claude nach vorn). Eine Rückfrage mit einer
einzelnen Frage zeigt ihre Antworten als Knöpfe; mehrere Fragen auf einmal oder Mehrfachauswahl bleiben am PC.

* Der Dialog am PC steht gleichzeitig offen. **Die erste Antwort zählt**; antwortest du am PC, verschwindet das Pop-up.
* „Genehmigen“ gilt nur für diese eine Anfrage, es wird keine dauerhafte Regel angelegt.
* Das Pop-up nimmt die Farben der gewählten Palette an; „Ablehnen“ bleibt immer rot.
* Langer Text lässt sich ziehen. Über 4000 Zeichen steht „Gekürzt“ dabei – dann besser am PC nachsehen.
* In den ersten 0,7 s nimmt das Pop-up keinen Tipp an, damit nichts aus Versehen genehmigt wird.
* **Sicherheit:** Anfrage und Antwort laufen nur über die USB-Verbindung (adb), nie über HTTP – auch nicht im LAN-Modus.
  Der Inhalt wird nicht gespeichert und nicht ins Log geschrieben.
* Nach 30 Minuten ohne Antwort verschwindet das Pop-up; der Dialog am PC wartet weiter.
* Der Ton hat einen eigenen Schalter („Ton beim Genehmigungs-Pop-up“, `alerts.approve_chime`) und kommt auch, wenn die
  Alarmglocke aus ist. Nachts bleibt er mit der Nachtruhe stumm.
* Abschalten: Web-UI „Genehmigen per Pop-up am Handy“ bzw. `alerts.approve`. Nach einem Update der Bridge einmal
  `install_hooks.py` ausführen, damit der Hook `PermissionRequest` eingetragen ist.

### Antippen = zum Programm springen

Tippen auf den Alarm (das Banner, nicht das Pop-up) bestätigt **nichts** – es holt das Programm, das auf dich wartet, am PC in den Vordergrund:

* **Claude Code:** Der Hook merkt sich beim Alarm, in welcher Prozesskette er läuft (Hook → Claude Code → Windows
  Terminal / VS Code / Claude-Desktop-App). Die Bridge holt das erste Programm dieser Kette mit sichtbarem Fenster nach
  vorn. Das Banner wird danach ruhig („geöffnet“), die LED hört auf zu blinken. **Erledigt** ist der Alarm automatisch,
  sobald Claude weitermacht (nächstes Tool, Antwort fertig, neuer Prompt, Sitzungsende).
* **Mitteilungen anderer Apps:** Neue Windows-Benachrichtigungen (Teams, Outlook, Smartphone-Link, Discord …) erscheinen
  als „App · Titel“ – der Nachrichtentext wird nie übertragen. Tippen holt die App nach vorn; erledigt ist die
  Mitteilung, sobald die App im Vordergrund ist oder du sie im Info-Center entfernst. Mehrere Mitteilungen derselben App
  werden zusammengefasst („Teams (3)“), weitere offene stehen als „+2“ im Banner. Claude-Alarme haben Vorrang.
* **Lange drücken** verwirft einen Alarm; spätestens nach `alerts.max_age_min` (Standard 10 min) verfällt er.

Einstellbar im Web-UI unter „Alarme & Mitteilungen“: Tippen = „Programm öffnen“ oder „Erledigt“ (altes Verhalten),
Verfallszeit, App-Mitteilungen an/aus, Titel an/aus, Glocke, Ignorier-Liste. Die Bridge liest dafür die
Benachrichtigungs-Datenbank von Windows (`%LOCALAPPDATA%\Microsoft\Windows\Notifications\wpndatabase.db`) nur lesend.
Mitteilungen der Claude-App werden übersprungen, solange die Hooks laufen (die melden dasselbe genauer).
Nach vorn holen funktioniert nur unter Windows; unter Linux/macOS bleibt der Alarm sichtbar, bis er erledigt ist.

---

## 6. Display, LEDs, An/Aus

### Aktiv-Modus
Punkt-Ringe für CPU/GPU/RAM, Netz-Kachel mit 60-s-Verlauf, Claude-Karten (Clawdmeter-Stil, Pace-Marker,
Fable-Streifen), unten Task-Balken bzw. Alert-Banner, oben Status (deutsche „Werkelt …/Tüftelt …“-Verben während Claude
arbeitet), PC-Uhrzeit und klein Wettersymbol mit Temperatur. Alle Werte gleiten per `ValueAnimator`.

### Idle-Modus
14 × 8 Punkte (hochkant 8 × 14) auf reinem Schwarz. Nur **gleichfarbige** Nachbarn (waagrecht, senkrecht, diagonal)
bilden zähflüssige Metaball-Hälse, die wachsen, halten, „atmen“, sich zusammenziehen und abreißen; isolierte Punkte
atmen und wechseln gelegentlich per Pop die Farbe. Regeln für die Formen:

* **Immer eine Linie:** höchstens zwei Verbindungen pro Punkt – keine Zweige, keine Ringe, keine spitzen 45°-Knicke.
  Ketten wachsen bevorzugt an ihren Enden weiter (wie ein Virus), gerade und über Eck gemischt.
* **Abstand zu allem anderen:** Waagrechte und senkrechte Hälse dürfen bis zur vollen Kapsel wachsen, diagonale bleiben
  schlanker – nur so dick, dass sie zu den beiden fremden Punkten ihrer Zelle mindestens 95 % des normalen
  Punktabstands halten. Nichts berührt etwas, mit dem es nicht verbunden ist.

Der Übergang dauert 1 s: die Punkte der Ringe fliegen ins Raster (und zurück). Paletten: Terracotta & Ice,
Cyberpunk Neon, Emerald Matrix, Amber Monochrome oder eigene Farben (2–6) – Wechsel läuft als Welle über das Raster.

### Weitere Idle-Animationen
Im Web-UI unter „Animation → Idle-Animation“ (Live-Vorschau oben zeigt sie gleich):

| Auswahl | Was passiert |
|---|---|
| **Matrix** | die Slime-Punktmatrix (Standard) |
| **Kugel** | 360 Punkte auf einer Kugel, die sich langsam dreht – vorne größer und heller, Farbbänder aus der Palette, ab und zu läuft eine Lichtwelle von Pol zu Pol |
| **Formen** | 12 echte 3D-Punktwolken: Kugel, Donut, Kleeblattknoten, Galaxie, DNA, Wellenfeld, Möbiusband, Lorenz-Attraktor, Atom, Würfel, Herz, Tornado – alle 7 s fließen die Punkte im Raum in die nächste Form |
| **Wechsel** | Matrix → Kugel → Formen, alle `cycle_min` Minuten (Standard 5) |

**Mit dem Finger drehen:** Kugel und Formen lassen sich durch Wischen in jede Richtung drehen, mit Schwung; danach
übernimmt langsam wieder die Eigendrehung. Hoch/runter ist invertiert (Finger nach oben kippt die Form nach unten),
seitlich dreht sie mit dem Finger. Tippen schaltet weiterhin 20 s auf die Metriken. In der Web-Vorschau geht
dasselbe mit der Maus. Beim Umschalten fliegen die Punkte aus der Matrix in die Kugel bzw. die Formen (und zurück),
beim Wechsel in die Aktiv-Ansicht fliegen sie in die Ringe. Farben und Tempo kommen aus Palette und „Geschwindigkeit“.

![3D-Formen](docs/screenshots/formen_3d.jpg)

### Hochkant
Steht das Handy auf einer Schmalseite (Gehäuse-Füße für beide Richtungen), dreht die App mit: oben die vier Kacheln
CPU/GPU/RAM/Netz, darunter die Claude-Karten bzw. die große Uhr, unten Task/Alert; die Matrix wird 8 × 14. Lange Texte
werden dabei gekürzt. Im Web-UI unter „Ausrichtung“ lässt sich Auto/Quer/Hochkant fest einstellen.

### Bedienung am Display
| Geste | Wirkung |
|---|---|
| Tippen | bei Alarm: wartendes Programm am PC nach vorn holen – sonst 20 s zwischen Matrix und Metriken umschalten |
| Lange drücken | bei Alarm: verwerfen – sonst konfigurierbar: nichts, Ansicht 10 min umschalten, Leertaste (Claude-Sprachmodus), Shift+Tab, Enter, Esc, Medientasten |
| 3 s oben links | Android-Einstellungen (Notausgang) |
| vom oberen Rand nach unten wischen | Statusleiste/Benachrichtigungen aufklappen (danach wieder Vollbild) |
| Benachrichtigung „Desk Companion – zurück zur App“ | Notausgang, falls sich eine andere App davorschiebt (Absturzmeldung, Play-Store-Bericht, Einstellungen): holt die App nach vorn und beendet alle Hintergrund-Apps. Die Benachrichtigung ist dauerhaft und lässt sich nicht wegwischen; Leiste von oben herunterziehen und antippen |
| waagerecht wischen | Seiten im Kreis: PC-Werte → **Wetter** → **Dieses Handy** → **Einstellungen** → PC-Werte (in beide Richtungen; nicht während Kugel/Formen gedreht werden) |

**Seite „Wetter“:** animierter Himmel passend zum Wetter und zur Tageszeit – Sonne mit Strahlen und Mond in seiner
echten Phase stehen da, wo sie gerade wirklich stehen, nachts funkeln Sterne (ab und zu eine Sternschnuppe), Wolken
ziehen mit dem Wind, Regen fällt schräg und spritzt auf, Schnee tanzt, Nebel wabert, bei Gewitter blitzt es doppelt.
In der Dämmerung färbt sich der Himmel orange-rosa, ein Wetterwechsel blendet in einigen Sekunden über. Darüber:
Ort, Temperatur, Max/Min/gefühlt, die nächsten Stunden als Kurve mit Regenwahrscheinlichkeit, 7 Tage mit
Temperaturbalken (Farbverlauf kalt → warm, heute mit Punkt für jetzt), Sonnenbogen mit Auf-/Untergang, Wind, Feuchte
und UV. Die Daten holt die Bridge alle 15 min von [Open-Meteo](https://open-meteo.com) (kostenlos, ohne Konto); den Ort
trägt man im Web-UI ein („Köln“, „Springfield, US“) – leer = grob über die Internet-Adresse. Klein steht das Wetter
auch in der Kopfzeile der PC-Seite. Die Seite läuft mit höchstens 30 FPS; „Animierter Himmel“ aus = stehendes Bild.

**Seite „Dieses Handy“:** Akku (Stand, Laden/Quelle), CPU-Last und -Takt, RAM, interner Speicher, Akkutemperatur und
-spannung, Laufzeit, Verbindung zur Bridge, App-Version/FPS – alles vom Xperia selbst, ohne Root.

**Seite „Einstellungen“:** fast alles aus dem Web-UI, nach Kategorien (Anzeige, Werte, Automatik, Animation, Töne,
Alarme, Nacht, Wetter, Strom, LEDs, Claude) – quer als Leiste links, hochkant als Kacheln oben; was gerade nichts
bewirkt (z. B. Nachtzeiten bei ausgeschaltetem Nachtmodus), ist ausgeblendet. Schalter
schalten beim Antippen um; Zahlen und Uhrzeiten haben „−“/„+“ (gedrückt halten wiederholt); was mehrere Möglichkeiten
hat (Palette mit Farbvorschau, Idle-Animation, Lange drücken, Claude-Alarm bei … usw.), öffnet eine Auswahlliste.
Welche Einstellungen es gibt, schickt die Bridge mit (`bridge/companion/device_settings.py`) – neue Einträge braucht
es nur dort. Änderungen gehen gesammelt als `type: "set"` an die Bridge, werden wie im Web-UI geprüft und gespeichert
und stehen sofort auch im Browser. Nicht am Handy: eigene Palettenfarben, Ignorierliste, Claude-Ordner, adb und
Server, Wetter-Ort (Texteingaben bzw. Gefahr, sich die Verbindung abzuschneiden). Ohne PC-Verbindung ist die Liste gesperrt.

Nach einer Minute ohne Berührung und bei jedem neuen Alarm springt das Display zurück auf die PC-Seite.

### RGB-LED-Leiste
`/sys/class/leds/<zone>{red,green,blue}/brightness` – die App sucht alle RGB-Zonen und steuert sie gemeinsam
(Xperia U: `l-key-*`, `m-key-*`, `r-key-*` = links/Mitte/rechts der Leiste; die Lade-LED `pwr-*` bleibt beim System).
Was gefunden wurde, steht im Web-UI.
Aktiv: Fortschritt Orange → Cyan → Grün mit sanftem Pulsieren (ohne Task: CPU-Last Grün → Orange → Rot), Idle: langsamer
Farbverlauf durch die Palette, Alerts: Blinken in der Akzentfarbe. Max-Helligkeit und Nachtmodus einstellbar.
Ohne Schreibrechte versucht die App einmal selbst `su -c chmod …`; klappt das nicht, bleibt die Leiste aus und das Web-UI
meldet „keine Rechte“ – sobald die Bridge die Rechte setzt, geht es ohne Neustart los.

### Automatisch an und aus
* **PC fährt hoch** → USB liefert Strom → `ACTION_POWER_CONNECTED` → Display sofort an
  (`ACQUIRE_CAUSES_WAKEUP` + `FLAG_TURN_SCREEN_ON` + `FLAG_KEEP_SCREEN_ON`). Bis die Bridge läuft (Windows-Start),
  zeigt es „Warte auf PC …“ – höchstens `boot_grace_s` (Standard 90 s).
* **Bridge meldet sich** → Wake-Broadcast über adb, Daten fließen, Display bleibt an.
* **PC fährt herunter** (mit BIOS-Option *ErP Ready* schaltet USB ab) oder **> 10 s keine Daten** →
  `FLAG_KEEP_SCREEN_ON` wird entfernt, LEDs auf 0, Bild blendet aus; Android schaltet das TFT nach 15 s ab.

Im BIOS „ErP Ready“ (bzw. „Deep Sleep“/„USB Power in S5: off“) aktivieren, sonst bleibt USB nach dem Herunterfahren an
und das Handy merkt es erst über die 10-s-Regel. Das schont auch den Akku: **Das Handy lädt dann nur, solange der PC
läuft.** Für den Energiesparmodus in Windows zusätzlich im Geräte-Manager beim USB-Hub/Root-Hub unter „Energieverwaltung“
erlauben, dass der Computer das Gerät ausschalten darf (sonst lädt es im Standby weiter).

---

## Sound-Clips & Stream-Deck-Soundboard

Die Bridge hält die **letzten 20 Sekunden PC-Ton** im Speicher (WASAPI-Loopback des Standard-Ausgabegeräts und
gleichnamiger Geräte, z. B. *A50 Game* und *A50 Voice*; optional das Mikrofon). Auf die Platte kommt nichts, bis
du am Stream Deck (Ajazz / MiraBox Stream Dock) **„Clip aufnehmen“** drückst.

1. **Aufnehmen:** Die Taste friert den Puffer ein, am Display öffnet sich der **Schnitt-Editor** über allen Seiten.
2. **Am Handy schneiden:** Wellenform mit Griffen für Anfang/Ende, **Schneiden** nimmt Stücke heraus (Tippen auf
   Rot holt sie zurück), Tippen auf die Wellenform spielt ab dort – abgespielt wird **am PC** (Headset).
3. **Nur Stimme** (optionale KI): Demucs (`htdemucs`) trennt die Stimme von Musik/Spielton – nur im gewählten
   Bereich, auf der CPU (≈ 3× so lang wie die Auswahl; das Modell lädt schon, während du schneidest).
4. **Speichern:** Eine MP3 landet in `Musik\Desk Companion Sounds` und auf dem **ersten freien „Sound-Platz“**
   der gerade sichtbaren Stream-Deck-Seite (nach Zeile/Spalte). Drücken = abspielen (nochmal = stoppen),
   2 s halten = entfernen (die MP3 wandert in den Unterordner `Papierkorb`).

Plugin installieren: `bridge\streamdock_plugin_installieren.bat` (kopiert `streamdock-plugin/…sdPlugin` nach
`%APPDATA%\HotSpot\StreamDock\plugins`, trägt den Bridge-Schlüssel ein und startet die Stream-Dock-Software neu).
Dann **„Clip aufnehmen“** auf eine Taste ziehen und **„Sound-Platz“** auf beliebig viele freie Tasten – z. B. eine
oder zwei ganze Seiten. Ein Plugin kann keine Tasten selbst anlegen (SDK-Grenze), deshalb füllen sich freie Plätze.

**Titel- und Bildvorschläge:** Nach dem Speichern schreibt Whisper (`faster-whisper`, lokal, CPU) den Clip mit –
mehrsprachig, unzensiert, der Ton verlässt den PC nicht. Am Handy erscheinen dann Titel und Bilder zur Auswahl: Der
erste Titel ist immer wörtlich das Gesagte; weitere Titel und sechs Emojis kommen von Claude über die installierte
Claude-Code-CLI (`claude -p`, Modell `haiku`; nur der Text wird gesendet). Titel und Emoji wählen (die Bridge rendert
es als Bild) oder die Wellenform behalten; „Überspringen“ lässt „Sound N“. Ohne Sprache gibt es nur die Bildauswahl.
Einstellungen: `clips.suggest`, `clips.suggest_claude`, `clips.whisper_model`, `clips.title_model`.

Abhängigkeiten: `numpy`, `soundcard`, `lameenc`, `miniaudio` (in `requirements.txt`, werden automatisch installiert).
Die KI-Stimme ist optional und groß (~1 GB):
`bridge\.venv\Scripts\python -m pip install torch torchaudio --index-url https://download.pytorch.org/whl/cpu`,
danach `… -m pip install demucs`. Einstellungen: `clips` in `bridge/config.json` (Länge, Geräte, Mikrofon,
Abspielgerät, Lautstärke, Ordner). Das Plugin spricht mit `/api/plugin/*` und einem Schlüssel aus
`bridge/plugin_token.txt`.

### Text mit Datum

Die Stream-Dock-Taste **„Text mit Datum“** schreibt einen festen Text ins gerade aktive Fenster. `{datum}` im Text wird
beim Drücken zum heutigen Datum (`TT.MM.JJ`), z. B. `{datum} Meier: Kunde informiert`. Den Text stellst du in den
Eigenschaften der Taste ein; Bild und Titel sind frei wählbar. Die Zwischenablage bleibt unberührt. Getippt wird über
die Bridge – ist sie aus, zeigt die Taste ein Warnzeichen.

### Musik ins Mikro (YouTube Music)

Die Stream-Dock-Taste **„Musik ins Mikro“** lässt die anderen (Discord & Co.) die Musik über dein Mikrofon hören.
Abgegriffen wird **nur das YouTube-Music-Fenster**, nicht andere Tabs, Spiele oder Discord. Dafür startet die Bridge
YouTube Music als eigenes Edge-Fenster mit eigenem Profil (`%LOCALAPPDATA%\DeskCompanion\YouTubeMusic`, einmal
bei Google anmelden). Windows liefert den Ton genau dieses Fensters (Process Loopback, ab Windows 10 2004), die Bridge
spielt ihn wie das Soundboard auf den Mikrofon-Eingang (Voicemod „Dummy Output“). Du selbst hörst die Musik
ganz normal.

- Drücken: an/aus (startet das Fenster, falls es nicht offen ist). 2 s halten: nur das Fenster öffnen.
- Die Taste zeigt „IM MIKRO“ mit Pegel, „WARTE …“ (Fenster noch nicht offen) oder „MIKRO AUS“.
- Einstellungen: `clips.music_volume` (Lautstärke für die anderen, Standard 60 %), `clips.music_source`
  (`app` = YouTube-Music-Fenster, `browser` = ganzer Browser). Beides auch am Display unter „Sound-Clips“.
- In Discord die Rauschunterdrückung (Krisp) ausschalten, sonst wird Musik weggefiltert.

## 7. Gehäuse – fertige STL-Dateien für Bambu Lab

Die STL-Dateien liegen **direkt in `enclosure\`** – einfach in Bambu Studio ziehen und drucken. Du brauchst kein
OpenSCAD. Alle Teile liegen schon in Druckrichtung, sind geprüft (geschlossene Netze, flach auf dem Bett, keine
Überschneidung im Zusammenbau) und brauchen **keine Stützen**.

| Datei | Teil |
|---|---|
| `1_kalibrierblende.stl` | 1,2-mm-Testblende (≈ 10 min): zuerst drucken und aufs Handy legen |
| `komplett_platte.stl` | **Hülle + Rückrahmen auf einer Platte** (116 × 148 mm – passt auch aufs A1 mini) |
| `2_huelle.stl` | schlanke Hülle mit Frontblende – sichtbar sind nur Display und LED-Leiste |
| `3_rueckrahmen_mit_fuessen.stl` | offener Rückrahmen mit 4 Dreiecksfüßen |
| `optional_rueckrahmen_ohne_fuesse.stl` | Rückrahmen ohne Füße (zum Hinlegen oder für eine Wandhalterung) |
| `optional_led_lichtleiter.stl` | Lichtleiter für den LED-Schlitz (weißes/transparentes PETG) |
| `komplett_platte_ohne_schlitz.stl` | wie `komplett_platte.stl`, aber Front **ohne LED-Schlitz** |
| `2_huelle_ohne_schlitz.stl` | wie `2_huelle.stl`, aber Front **ohne LED-Schlitz** |

**Ohne Root** bleibt die LED-Leiste aus, und der Schlitz zeigt nur das dunkle Band. Dann besser die Varianten
`…_ohne_schlitz` drucken: Vorne ist nur das Displayfenster offen, Lichtleiter und seitlicher Schlitz entfallen.
Rückrahmen und Kalibrierblende sind bei beiden Varianten gleich. (In der SCAD-Datei: `led_slot = false`.)

**Hülle:** wie eine Handyhülle – 1,8 mm Wand, 1,6 mm Frontblende, insgesamt nur **116 × 71 × 17 mm**. Das Handy sitzt
oben, darunter bleiben 13 mm Kinn für den USB-Stecker. Das Displayfenster hat eine 45°-Fase und die Blende überdeckt die
aktive Fläche um 0,6 mm – kein schwarzer Rand, Sony-Logo und Sensortasten sind verdeckt. Dazu ein schmaler Lichtschlitz
für die LED-Leiste (auch von oben sichtbar) und Aussparungen über Power-, Lautstärke- und Kamerataste – nichts drückt
darauf, die Power-Taste bleibt erreichbar.

**Zusammenbau ohne Schrauben:**
1. Handy mit dem Display nach vorn in die Hülle legen.
2. Rückrahmen mit der **Tastenseite zuerst** unter die zwei Nasen an der oberen Wand schieben.
3. Die Unterkante eindrücken, bis die zwei **Rastzungen** unten klicken.

Lösen: die beiden Zungen unten (zwischen den Schlitzen) mit dem Fingernagel leicht nach außen ziehen und den Rahmen unten
herausheben. Hat das Handy hinten etwas Spiel, einen Streifen Klebeband auf die Rahmenstreben kleben.

**Rückrahmen und Füße:** Der Rahmen ist fast komplett offen (Rand und drei Streben – man sieht ihn ja nicht). Darauf
sitzen **vier einzelne Dreiecke**, nicht miteinander verbunden: zwei fürs **Querformat** (Kabel zeigt nach unten) und je
eins an beiden Schmalseiten fürs **Hochformat** – es kann also auf beiden Schmalseiten stehen. Neigung jeweils 60° (in der SCAD-Datei `tilt`).
Die App dreht ihre Anzeige mit (Abschnitt 6).

**Kabel:** Der Micro-USB-Port sitzt an der Unterkante nahe der Hörmuschel – von vorn gesehen links, von hinten rechts.
Der Stecker sitzt im Kinn, das Kabel geht hinten raus. Am besten passt ein **Micro-USB-Winkelstecker (90°)** mit Kabel
nach hinten (getestet: Kopf 10,7 mm breit, Knickschutz Ø 8 mm). Der Stecker drückt die linke untere Rastzunge leicht nach
außen. Deshalb ist der Rückrahmen am Stecker bis zur Kante offen und liegt trotzdem flach auf. Er hält an den zwei
oberen Nasen und der anderen unteren Rastzunge. Der Fuß neben dem Kabel sitzt 4 mm weiter innen, damit das Kabel Platz hat. Ein gerader Stecker ist für 13 mm meist zu lang – dann in der SCAD-Datei `chin = 24`
setzen und die STLs neu erzeugen (siehe unten).

### Maße
Display, LED-Leiste und Tasten sind aus Sonys maßstäblichen Produkt-Renderings im offiziellen White Paper vermessen
(Display ab Oberkante 11,6 mm, LED-Band 11,3 mm über der Unterkante, Power-Taste 9–18 mm, Lautstärke 37–63 mm,
Kamerataste 81–90 mm; Genauigkeit etwa ±0,7 mm). Darum zuerst `1_kalibrierblende.stl` drucken und auflegen: Die Rille
zeigt den Handy-Umriss, das Fenster muss vollständig im Bild liegen, der Schlitz auf dem transparenten Band.
Passt etwas nicht, die Maße oben in `enclosure/quelle/xperia_u_case.scad` anpassen und die STLs neu erzeugen.

### Drucken (Bambu Lab)
* Material **PETG** (wärmefester als PLA, Handy wird im Dauerbetrieb warm, und die Rastzungen federn besser),
  0,2 mm Schicht, 3 Wände, 15 % Infill.
* Ausrichtung nicht ändern: Hülle mit der Sichtseite nach unten (texturierte PEI-Platte gibt eine schöne Front),
  Rückrahmen mit der Innenseite nach unten – die Füße stehen senkrecht nach oben.

<details>
<summary>Nur für Änderungen: Quelle (OpenSCAD)</summary>

Die Geometrie stammt aus `enclosure/quelle/xperia_u_case.scad` (alle Maße oben in der Datei: Kinn, Wandstärke,
Hakentiefe, Fußlänge, Neigung …). `enclosure\quelle\export_stl.bat` bzw. `export_stl.sh` erzeugt alle STLs neu,
(OpenSCAD 2021.01); Ansichten aller Standrichtungen liegen in `enclosure\quelle\vorschau\`. Für den normalen Druck ist das nicht nötig.
</details>

---

## 8. Konfiguration (`bridge/config.json`)

Wird beim ersten Start angelegt, vom Web-UI geschrieben und bei Handänderungen automatisch neu geladen.

| Bereich | Wichtige Schlüssel |
|---|---|
| `palette`, `custom_palette` | Preset-ID oder `custom`; eigene Farben `dots` (2–6 × `#RRGGBB`), `accent` |
| `animation` | `idle` (matrix/kugel/formen/wechsel), `cycle_min`, `speed`, `cols`, `rows`, `dot_size`, `diagonal`, `density`, `fps` (30/45/60), `morph_ms` |
| `led` | `enabled`, `max_brightness` (0–255), `active_mode` (progress/load/accent/off), `idle_mode` (palette/accent/off), `alert_blink` |
| `night` | `enabled`, `start`, `end`, `led_off`, `display_brightness`, `mute` |
| `alerts` | `approve` (Genehmigen am Handy), `approve_chime` (Ton dazu), `tap` (focus/dismiss), `max_age_min`, `apps` (Windows-Mitteilungen), `apps_title`, `apps_chime`, `apps_ignore` |
| `display` | `brightness`, `clock` (24h/12h/off), `orientation` (auto/quer/hoch), `pace_marker`, `sleep_timeout_s`, `link_timeout_s`, `boot_grace_s` |
| `metrics` | `cpu`, `gpu`, `ram`, `net`, `tasks`, `claude` |
| `idle` | `mode` (auto/active/idle), `cpu_threshold`, `gpu_threshold`, `net_threshold_mbs`, `idle_after_s`, `active_after_s` |
| `claude` | `enabled`, `config_dirs`, `cli_path`, `poll_seconds`, `alert_on`, `alert_chime`, `reset_chime`, `volume` |
| `touch` | `long_press` |
| `weather` | `enabled`, `city` (leer = per IP), `refresh_min` (5–120), `anim` |
| `adb` | `enabled`, `path`, `mode` (auto/forward/reverse), `device_port`, `forward_base_port`, `push_interval_ms`, `root_chmod`, `wake_on_attach` |
| `server` | `host`, `port` |

---

## 9. Fehlersuche

| Problem | Lösung |
|---|---|
| Web-UI zeigt „Display: nicht verbunden“ | `adb devices` prüfen (Treiber, Kabel mit Datenleitungen, USB-Debugging). Im Web-UI steht der adb-Modus. |
| „USB ok, App antwortet nicht“ | App einmal öffnen (Home-Taste) bzw. im Web-UI „Wecken“. |
| LEDs bleiben aus | Web-UI → „Root/LED-Rechte“. Ohne Root keine LEDs. `adb shell ls /sys/class/leds` zeigt die vorhandenen Namen. |
| Claude: „Nicht angemeldet“ | `bridge\claude_anmelden.bat` starten – öffnet den Browser, dort selbst anmelden (oder Abschnitt 5). |
| Display geht nicht aus | „Wach bleiben beim Laden“ aus? BIOS ErP? Im Web-UI „Schlafen“ testen. |
| Bridge startet nicht (Port belegt) | läuft schon eine? `bridge\stop_bridge.bat`, oder `--port 8081`. |
| Handy zeigt ständig „… wurde beendet“ (Hangouts, Play Store …) | der Flash-Speicher des Handys hatte Fehler, Android hat `/data` schreibgeschützt eingehängt (`adb shell mount`). Die Bridge prüft das alle 5 min und startet das Handy dann selbst neu (höchstens einmal in 30 min; `adb.auto_reboot_ro`, am Handy unter Einstellungen → Strom). Häufen sich die Fehler, verschleißt der Flash-Speicher. |
| Anzeige dreht nicht / falsch herum | Web-UI → Display → „Ausrichtung“ auf Auto bzw. fest auf Quer/Hochkant stellen. |
| Eine deaktivierte App fehlt doch | `bridge\handy_einrichten.bat --rueckgaengig` schaltet alles wieder ein. |
| Wetter-Seite zeigt „Wetter wird geladen …“ | Die Wetter-Karte im Web-UI zeigt den letzten Fehler; Ort prüfen oder „Aktualisieren“ drücken. |
| Rahmen rastet nicht ein | Rahmen zuerst oben unter die Nasen schieben, dann unten drücken. Klemmt es, ist das Handy dicker als 12 mm → in der SCAD-Datei `z_gap` erhöhen. |
| Tippen holt nichts nach vorn | Läuft die Bridge unter Windows? Bei Claude-Alarmen muss der Hook aktuell sein (`install_hooks.py` einmal neu ausführen schadet nicht). Im Web-UI zeigt „Öffnen“ im Alarm-Kasten dasselbe. |
| Zu viele App-Mitteilungen | Web-UI → „Alarme & Mitteilungen“ → App unter „Ignorieren“ eintragen (Namen stehen dort unter „zuletzt gesehen“) oder App-Mitteilungen ausschalten. |
| Tests | `cd bridge && .venv\Scripts\python -m unittest discover -s tests` |

---

## 10. Was getestet ist – und was nicht

* **Bridge:** auf Windows 11 getestet (AMD RX 7900 XTX über PDH, psutil, Web-UI, Config, Tasks, Hooks, CSRF-Schutz);
  36 Unit-Tests für Validierung, Idle-Hysterese, Alerts, Fensterziele, Windows-Mitteilungen (nachgebaute
  Datenbank), Tasks, Usage-Parser und Wetter. Live geprüft: Hook-Alarm → Tippen im Emulator → Claude-Fenster kommt nach vorn →
  Alarm verschwindet beim nächsten Claude-Schritt; echte Windows-Mitteilung erscheint am Display und verschwindet beim
  Entfernen; langes Drücken verwirft.
* **App:** baut mit Gradle (AGP 8.12, minSdk/targetSdk 15), Lint ohne API-15-Verstöße. Im Android-Emulator getestet:
  Poll- und Push-Transport (adb reverse und adb forward), Aktiv-Ansicht, Morph, Slime-Matrix, Task-Balken, Alert +
  Wegtippen, Auto-Sleep nach 10 s, Auto-Wake per Broadcast, Fernbefehle – stabil ~58 FPS; Version 1.1 zusätzlich
  Hochkant (Metriken, Task, Alert, Matrix 8 × 14) und Drehen zurück ins Querformat.
* **Matrix-Regeln:** in der Web-Vorschau über 30 000 Schritte geprüft – nie mehr als zwei Verbindungen pro Punkt,
  keine Ringe, keine spitzen Knicke.
* **Gehäuse:** alle STLs geschlossen (keine offenen Kanten), flach auf z = 0; Hülle und Rahmen überschneiden sich im
  Zusammenbau nicht, die Füße berühren in jeder Standrichtung nur den Tisch.
* **Einrichtungsskript:** Plan-Modus am Emulator geprüft.
* **Nicht vollständig auf echter Hardware geprüft:** die echten LED-Namen unter `/sys/class/leds`, die Bildrate auf dem
  Mali-400 (die Zeichenroutinen sind auf den Hardware-Renderer von Android 4.0 zugeschnitten: gecachte Pfade/Kreise
  statt Neuberechnung) und die Ausschnittpositionen im Gehäuse (aus Sony-Renderings vermessen, → Kalibrierblende; die
  USB-Position ist nicht genau bekannt, das Kinn ist darum überall frei). Die Claude-Abfrage ist gegen die bekannten
  Antwortformate getestet.

---

## Lizenz

[MIT](LICENSE) – frei verwendbar, veränderbar und weitergebbar, solange der Copyright-Hinweis erhalten bleibt.
