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
- Display: 5" IPS, 800×480 im Querformat, RGB-Schnittstelle, 16,7 Mio. Farben. Gleiche Pixelzahl wie das
  4,3"-Waveshare, laut Espressif sind mit dem P4 über RGB bei 800×480 etwa 60 fps möglich.
- Touch: GT911 (I2C 0x5D/0x14), bis zu 5 Finger.
- Ton: Verstärker NS4168 (I2S) mit Lautsprecheranschluss „SPK“ (PH2.0, 2-polig). Ein Lautsprecher liegt nicht
  bei, gedacht ist ein 4 Ω / 3 W Gehäuselautsprecher. Damit laufen die Hinweistöne wie beim Handy (`Chime.java`:
  Glaston bei Alert, hellerer Ton bei Limit-Reset bzw. Build fertig).
- Zwei USB-C-Buchsen: UART-Adapter (Flashen und Verbindung zur Bridge) und USB 2.0 Device.
- Strom: 5 V / 2 A laut Hersteller. Ein normaler USB-A-Port am PC liefert oft nur 0,5–0,9 A. Besser ist ein
  USB-C-Port am PC oder ein Hub mit eigenem Netzteil.
- Maße 131 × 80 × 15 mm, aktive Fläche 108 × 65 mm, M3-Befestigungslöcher ringsum.
- Beispiele des Herstellers:
  https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen

## Stand

- [x] Protokoll festgelegt ([PROTOKOLL.md](PROTOKOLL.md))
- [x] Bridge: USB-Seriell-Verbindung (`bridge/companion/serial_link.py`, Einstellungen `esp32.*`), mit Tests
- [x] Board festgelegt (Elecrow 5")
- [ ] ESP-IDF einrichten
- [ ] Firmware-Grundgerüst: Display, Touch, Doppelpuffer mit 60 fps, USB-Verbindung
- [ ] Szenen portieren:
  - [ ] 3D-Punktfiguren
  - [ ] Punktmatrix
  - [ ] Stats
  - [ ] Wetter
  - [ ] Handy-Seite
  - [ ] Einstellungen
  - [ ] Clip-Editor
  - [ ] Auswahl

## Geplanter Aufbau der Firmware (ESP-IDF, C)

- `board_*.c`: Display (MIPI-DSI, zwei Bildpuffer im PSRAM, Umschalten im V-Sync) und Touch (GT911). Je Board
  eine Datei, der Rest ist gleich.
- `gfx.c`: Zeichnen in den Bildpuffer (RGB565), mit Kantenglättung. Punkte kommen aus vorberechneten Sprites,
  Flächen und Kopien laufen über den 2D-Beschleuniger (PPA/DMA2D) des P4.
- `link.c`: JSON-Zeilen über USB, `hello`, `status`, Frames mit cJSON auswerten.
- Je Szene eine Datei, portiert aus `android-app/…/de/deskcompanion/*Scene.java`.
