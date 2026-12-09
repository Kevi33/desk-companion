# Protokoll Bridge ↔ ESP32-Display

Das ESP32-Touchdisplay ersetzt das Xperia U. Es spricht mit der Bridge über **USB als seriellen Port**. Inhaltlich
ist es derselbe Austausch wie beim adb-Push-Kanal der Android-App: eine JSON-Nachricht pro Zeile, UTF-8, `\n` am
Ende, in beide Richtungen. Bridge-Seite: `bridge/companion/serial_link.py`.

## Verbindung

- USB-Seriell des Boards, **2 000 000 Baud**, 8N1 (`esp32.baud` in `bridge/config.json`).
- Die Bridge öffnet den Port **ohne DTR/RTS**, damit die Auto-Reset-Schaltung den ESP32 nicht neu startet.
- Gesucht wird alle 3 s an USB-Seriell-Chips mit diesen Hersteller-IDs: Espressif `303A`, WCH CH34x `1A86` und
  Silabs CP210x `10C4`. Alternativ fest über `esp32.port`, zum Beispiel `"COM7"`.
- Ein Port, der innerhalb von 2,5 s kein passendes `hello` schickt, wird 60 s in Ruhe gelassen.
- Ohne Lebenszeichen vom Display (15 s lang keine Zeile) baut die Bridge die Verbindung neu auf.

## Display → Bridge

| Nachricht | Wann | Inhalt |
|---|---|---|
| `hello` | nach dem Start jede Sekunde, bis der erste Frame kommt | `{"type":"hello","kind":"esp32-display","proto":1,"id":"<MAC>","board":"waveshare-p4-43","w":800,"h":480,"fw":"0.1.0"}` |
| `status` | alle 2 s (auch Lebenszeichen) | `{"type":"status","id":…,"fps":60,"w":800,"h":480,"screen":true,"mode":"active","rev":<cfg_rev>}` |
| `resync` | wenn dem Display Daten fehlen | `{"type":"resync"}`: die Bridge schickt Konfiguration, Wetter, Clip und Vorschläge neu |
| `action` | Wegtippen, Long-Press usw. | wie Android: `{"type":"action","action":"…","seq":n,"id":…}` |
| `set` | Einstellung am Display geändert | `{"type":"set","cfg":{…Teilupdate…},"id":…}` (nur Pfade aus `device_settings.SETTABLE`) |
| `clip` | Schnitt-Editor | `{"type":"clip","op":"play\|stop\|save\|discard\|voice","edit":{…},"id":…}` |
| `clip` (Auswahl) | Titel/Bild gewählt | `{"type":"clip","op":"pick\|skip","ti":n,"ii":n,"id":…}` |
| `ping` | optional | wird ignoriert |

Ein erneutes `hello` (Display neu gestartet) setzt die gemerkten Revisionen zurück. Danach kommt alles neu.

## Bridge → Display

Alle `esp32.push_interval_ms` (Standard 250 ms) kommt ein Frame wie `/stats` (`BridgeState.build_frame`):

- immer: Messwerte, Claude-Limits, Alerts, Aufgaben, `seq`, `cfg_rev`, `wxr`, `clr`, `sgr`, eventuell `cmd`,
  `chime` und `clp` (Wiedergabe-Position im Clip-Editor)
- nur bei neuer Revision:
  - `cfg`: Gerätekonfiguration samt Einstellungsliste `ui`
  - `wx`: Wetter
  - `cl`: Clip mit Wellenform
  - `sg`: Titel- und Bildvorschläge, Emoji-Bilder als PNG in Base64

Ein Frame ist meist 2–4 KB groß, mit `cfg` bis etwa 40 KB. Bei 2 MBaud (etwa 200 KB/s) ist das kein Problem.
