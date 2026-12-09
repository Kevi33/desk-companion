# ESP32-Display – Nachfolger des Xperia U

> **Branch `esp32-display`:** Hier entsteht die Version für das ESP32-P4-Touchdisplay. `main` behält die
> Android-App fürs Xperia U. Dieser Branch wird erst nach `main` gemergt, wenn der Nutzer es sagt.

## Warum

Der Flash-Speicher des Xperia U fällt aus: `/data` wird schreibgeschützt eingehängt, und Apps stürzen ab. Ein
ESP32-P4-Board mit Touchdisplay hat keinen Akku, kein Android und keinen verschleißenden Datenspeicher. Es hängt
nur am USB-Kabel des PCs und startet in 1–2 s.

## Stand

- [x] Protokoll festgelegt ([PROTOKOLL.md](PROTOKOLL.md))
- [x] Bridge: USB-Seriell-Verbindung (`bridge/companion/serial_link.py`, Einstellungen `esp32.*`), mit Tests
- [ ] Board festlegen (siehe unten) und ESP-IDF einrichten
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
