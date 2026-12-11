# ESP32-Display – Nachfolger des Xperia U

> **Branch `esp32-display`:** Hier entsteht die Version für das ESP32-P4-Touchdisplay. `main` behält die
> Android-App fürs Xperia U. Dieser Branch wird erst nach `main` gemergt, wenn der Nutzer es sagt.

## Warum

Der Flash-Speicher des Xperia U fällt aus: `/data` wird schreibgeschützt eingehängt, und Apps stürzen ab. Ein
ESP32-P4-Board mit Touchdisplay hat keinen Akku, kein Android und keinen verschleißenden Datenspeicher. Es hängt
nur am USB-Kabel des PCs und startet in 1–2 s.

## Board

**Elecrow CrowPanel Advance 5" ESP32-P4 HMI AI Display**
- Modell DHE04005D, ohne Kamera.
- Chip ESP32-P4NRW32, Funkmodul ESP32-C6-MINI-1.
- Display: 5" IPS, 800×480 im Querformat, RGB-Schnittstelle mit 16 Datenleitungen (RGB565), 16,7 Mio. Farben.
  Das Herstellerbeispiel taktet mit 18 MHz (etwa 42 Bilder/s). Die Firmware nimmt 26 MHz für etwa 61 Bilder/s;
  ob das Panel das mitmacht, zeigt erst das echte Board.
- Touch: GT911 (I2C 0x5D/0x14), bis zu 5 Finger.
- Koprozessor STC8H1K (I2C 0x2F): Hintergrundlicht (PWM 0–100), Freigabe des Verstärkers, Touch-Reset.
- Ton: Verstärker NS4168 (I2S) mit Lautsprecheranschluss „SPK“ (PH2.0, 2-polig). Ein Lautsprecher liegt nicht
  bei. Bestellt ist der AZDelivery-Minilautsprecher 3 W / 8 Ω mit JST-PH2.0-Stecker. Damit laufen die
  Hinweistöne wie beim Handy (`Chime.java`: Glaston bei Alert, hellerer Ton bei Limit-Reset bzw. Build fertig).
- Zwei Lautsprecher: Der Nutzer hat zwei der AZDelivery-Lautsprecher. Der NS4168 ist ein Mono-Verstärker mit nur
  einem Ausgang. Beide Lautsprecher parallel an „SPK“ ergeben 4 Ω; dafür ist der NS4168 ausgelegt (2,5 W an 5 V).
  Beide spielen dann denselben Ton, und es wird etwas lauter. Polung bei beiden gleich, sonst löschen sie sich aus.
  Echtes Stereo bräuchte einen zweiten I2S-Verstärker (z. B. MAX98357A) an freien Pins, für Hinweistöne unnötig.
- Lautsprecher-Maße (laut AZ-Delivery-Datenblatt): 70 × 30 × 16,5 mm ohne Laschen, ca. 23 g, Kabel 420 mm.
  Er steckt in einer eigenen geschlossenen Kunststoffbox mit vier Schraublaschen; das Gehäuse braucht also nur
  Schallöffnungen vor der ovalen Membran und Schraubpunkte, keinen eigenen Resonanzraum. Laschenabstand und
  Lochdurchmesser stehen nicht im Datenblatt – am echten Teil nachmessen. Ob der weiße Stecker wirklich PH2.0
  (2 mm Raster) ist, an der „SPK“-Buchse prüfen.
- LED-Leiste (geplant, ersetzt die LEDs des Xperia): adressierbarer Streifen WS2812B oder SK6812 mit 5 V, dicht
  (144 LEDs/m), z. B. 15–20 cm (≈ 22–29 LEDs). Der ESP32-P4 treibt ihn über RMT (`espressif/led_strip`); ein
  Bild für 30 LEDs dauert unter 1 ms, 60 Bilder/s sind leicht. Anzeigen wie in `LedController.java`
  (Task-Fortschritt als Ladebalken, Last, Claude arbeitet, Alert blinkt, Palette im Leerlauf), nur je LED einzeln.
  Anschluss: 5 V und GND vom GPIO-Header, Daten an einen freien Pin (z. B. IO26 laut espboards.dev; am Schaltplan
  prüfen). Strom: Das Board will 5 V / 2 A, also die Helligkeit in der Firmware begrenzen (≈ 30 LEDs bei 40 %
  ≈ 0,4 A). Ein 330-Ω-Widerstand in der Datenleitung und ein Kondensator (≈ 470 µF) an 5 V schützen den Streifen.
- Zwei USB-C-Buchsen: UART-Adapter (Flashen und Verbindung zur Bridge) und USB 2.0 Device (Logs der Firmware).
- Strom: 5 V / 2 A laut Hersteller. Ein normaler USB-A-Port am PC liefert oft nur 0,5–0,9 A. Besser ist ein
  USB-C-Port am PC oder ein Hub mit eigenem Netzteil.
- Maße 131 × 80 × 15 mm, aktive Fläche 108 × 65 mm, M3-Befestigungslöcher ringsum.
- Je nach Board-Version steckt ein ESP32-P4 in Revision 1.x (V1.0) oder 3.x (V2.0). Die beiden brauchen
  getrennte Builds (siehe unten).
- Beispiele des Herstellers:
  https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen

Das Board kommt zu Weihnachten 2026, der Lautsprecher ist bestellt. Bis dahin ist die Firmware nur gebaut, nicht
am Gerät getestet.

## Stand

- [x] Protokoll festgelegt ([PROTOKOLL.md](PROTOKOLL.md))
- [x] Bridge: USB-Seriell-Verbindung (`bridge/companion/serial_link.py`, Einstellungen `esp32.*`), mit Tests
- [x] Board festgelegt (Elecrow 5")
- [x] ESP-IDF 6.1.1 eingerichtet (`C:\Espressif`)
- [x] Firmware-Grundgerüst: Display mit zwei Bildpuffern, Touch, USB-Verbindung, Töne (baut, ungetestet)
- [ ] Szenen portieren:
  - [x] 3D-Punktfiguren (Kugel und Formen, mit Finger drehbar)
  - [x] Punktmatrix mit Slime-Brücken, „Wechsel“ zwischen Matrix, Kugel und Formen (Punkte fliegen um)
  - [x] Stats (Ringe, Netz, Claude-Limits, Task/Alert, große Uhr; Tippen öffnet den Alert bzw. zeigt 20 s die
        andere Ansicht, langes Drücken verwirft ihn). Beim Wechsel in den Leerlauf fliegen die Punkte aus
        Ringen und Balken in die Figur, kleines Wetter in der Kopfzeile
  - [x] Wisch-Seiten (Einrasten, Wischen mit Schwung, nach 60 s zurück, neuer Alert springt heim)
  - [x] Wetter (Himmel, Wolken, Regen, Schnee, Gewitter, Nebel, Sonne/Mond; Stunden, 7 Tage, Sonnenbogen)
  - [x] Seite „Dieses Display“ statt Handy-Seite (Renderlast, PSRAM, RAM, Helligkeit, Chiptemperatur, System)
  - [x] Einstellungen (Kategorien, Schalter, −/+ mit Halten, Auswahlliste, Änderungen als `set` an die Bridge)
  - [ ] Clip-Editor
  - [ ] Auswahl
- [ ] Gehäuse fürs 5"-Board: Platz für zwei Lautsprecher (je 70 × 30 × 16,5 mm plus Laschen, mit Schallöffnungen) und eine LED-Leiste mit
      milchigem Streifen davor; Öffnungen für beide USB-C-Buchsen
- [ ] LED-Leiste (WS2812B/SK6812) in der Firmware

## Am echten Board prüfen

1. Chip-Revision: `esptool.py chip_id` zeigt sie. Revision 1.x mit `build-rev1` flashen, sonst mit `build`.
2. Beim Start erscheinen 1,5 s lang Farbbalken Rot, Grün, Blau, Weiß. Sind die Farben vertauscht oder flackert
   das Bild, stimmen Farbreihenfolge oder Pixeltakt nicht (`LCD_PCLK_HZ` in `board_elecrow_p4_50.c`).
3. Touch: Die Kugel muss sich mit dem Finger drehen lassen, Tippen wechselt für 20 s in die Stats-Ansicht.
   Sonst Adresse und Reset prüfen (GPIO 36 bzw. STC8).
4. Ton: Pegel der Verstärker-Freigabe (`STC8_OUT_AUDIO_SD`) ist geraten. Bleibt es still, umdrehen.
5. Bilder pro Sekunde: Die Firmware meldet sie im `status` an die Bridge. Die Stats-Ansicht zeichnet jedes Bild
   komplett neu; reicht es nicht für 60, die Flächen per PPA (2D-Beschleuniger des P4) füllen.

## Firmware (`firmware/`, ESP-IDF, C)

Bauen in einer PowerShell mit ESP-IDF-Umgebung:

```powershell
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
cd esp32-display\firmware
idf.py build                                # ESP32-P4 ab Revision 3.0
idf.py -B build-rev1 -DP4_REV=1 build       # ESP32-P4 Revision 1.x
idf.py -p COM7 flash                        # Port des USB-UART
```

- `board.h`, `board_elecrow_p4_50.c`: Display (RGB, zwei Bildpuffer im PSRAM, Wechsel im V-Sync, kein Kopieren),
  Hintergrundlicht, Touch (GT911) und Ton (I2S). Je Board eine Datei, der Rest ist gleich.
- `gfx.c`: Zeichnen in den Bildpuffer (RGB565) mit Kantenglättung: Punkte, (abgerundete) Rechtecke, Vielecke,
  Striche. Im Leerlauf wird nur der Bereich gelöscht, den der Puffer im vorletzten Bild bemalt hat.
- `gfx_text.c`, `font_data.c`: Text in Roboto (wie die App). `font_data.c` erzeugt `tools/make_fonts.py` aus der
  Roboto-Schrift (Windows: `C:\Windows\Fonts\Roboto-Regular.ttf`); Fett ist mangels Roboto-Bold verdickt, mit
  `--bold Roboto-Bold.ttf` lässt sich die echte einsetzen. Zwischengrößen werden aus dem nächstgrößeren Satz skaliert.
- `scene_show.c`: 3D-Punktfiguren, gleiche Formeln wie `ShowScene.java`, mit Übergängen aus der und in die Matrix.
- `scene_weather.c`, `weather_icons.c`: Wetter-Seite wie `WeatherScene.java`; Wolken und Nebel sind einmal weich
  gerechnete Graustufenbilder im PSRAM, Verläufe mit geordnetem Dithering gegen Stufen in RGB565.
- `scene_settings.c`, `settings_parse.c`: Einstellungsseite wie `SettingsScene.java`; `cfg.ui` wird in feste Tabellen
  übernommen (`settings_model.h`).
- `scene_device.c`: Seite „Dieses Display“ (gemessen wird in `main.c`).
- `scene_matrix.c`: Punktmatrix mit Slime-Hälsen wie `MatrixScene.java` und `NeckPaths.java`.
- `scene_active.c`: Stats-Ansicht, portiert aus `ActiveScene.java` (Werte gleiten wie dort). `frame.c` liest die
  Frame-Felder dafür, `fmt.c` formatiert Zahlen und Zeiten wie `Fmt.java`.
- `main.c`: Zeichenschleife, Wechsel Stats ↔ Leerlauf wie `DisplayView` (Alert holt die Stats nach vorn, `idle`
  der Bridge schaltet zurück) und Gesten.
- `chime.c`: Hinweistöne, synthetisiert wie `Chime.java`.
- `config.c`: Konfiguration aus `cfg` (Palette, Tempo, Helligkeit, Nacht, Töne).
- `link.c`: JSON-Zeilen über den USB-UART mit 2 MBaud: `hello`, `status`, Frames mit cJSON auswerten, bei
  fehlender Konfiguration `resync`. Die Logs der Firmware gehen über die zweite USB-C-Buchse, damit sie die
  Verbindung nicht stören.
- Später je Szene eine Datei, portiert aus `android-app/…/de/deskcompanion/*Scene.java`.

### Vorschau am PC

Ohne Board lassen sich die Ansichten am PC ansehen: `tools/preview/preview.py` übersetzt die Zeichen-Module mit
`clang` (z. B. aus dem Android-NDK) nach WebAssembly und lässt sie in Node laufen. Heraus kommen PNGs mit genau den
Pixeln, die das Display zeigen würde (aktiv mit Task, Alert, große Uhr ohne Claude):

```powershell
python esp32-display\firmware\tools\preview\preview.py --out vorschau
```
