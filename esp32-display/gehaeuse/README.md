# Gehäuse fürs CrowPanel 5" (ESP32-P4)

![Vorderansicht](quelle/vorschau/vorne.png)

Pultgehäuse, 161 mm breit, 74 mm tief, 98 mm hoch, Display 65° geneigt. **Alles klemmt, es braucht keine Schrauben und
keinen Kleber.** Die zwei Lautsprecher liegen im Boden mit der Membran nach unten; der Schall tritt vorne und hinten
durch den 4-mm-Spalt über dem Tisch aus. Unter dem Display sitzt die LED-Leiste hinter einem milchigen Streifen. BOOT
und RESET sind mit einem dünnen Stift durch die Rückwand erreichbar.

> **Noch nicht gedruckt.** Geprüft ist das Modell nur am Rechner: gegen das STEP-Modell von Elecrow (alle Bauteile ohne
> Kamera), gegen Lautsprecher und Stecker, und für jeden Montageschritt (Diffusor, LED-Träger, Platine mit gestecktem
> 90°-Stecker, Boden mit Lautsprechern).

## Kabel

![Kabelweg, Rückwand weggelassen](quelle/vorschau/innen.png)

Der 90°-Stecker sitzt innen neben der Platine an **UART0** (die obere der beiden USB-C-Buchsen). Das Flachkabel läuft
innen nach hinten und kommt durch eine Kerbe in der Rückwand heraus, von vorne gesehen links.

- Platz für den Steckerkopf: höchstens **11,5 mm** vom Ansatz des Metallsteckers bis zur Außenkante. Zum Vergleich: Der
  Lindy 32005 hat laut Datenblatt 10,9 mm. Am eigenen Kabel nachmessen; ist er größer, `usb_room` erhöhen.
- Kerbe: 11 × 4 mm, für Flachkabel bis etwa 9 mm Breite.
- Ob das Kabel am Stecker nach unten oder nach hinten abgeht, ist egal; beides passt.
- Für gerade Stecker gibt es `2_frontschale_usb_seitlich.stl` mit Öffnungen in der Seitenwand.

## Drucken

| Datei | Ausrichtung | Hinweis |
|---|---|---|
| `1_kalibrierrahmen.stl` | wie geladen | zuerst drucken: Passen die zwei Zapfen, sitzt das Fenster mittig um das Bild? |
| `2_frontschale.stl` | Sichtseite auf dem Bett | |
| `3_boden_mit_rueckwand.stl` | Boden auf dem Bett | Rückwand steht 78 mm hoch, Brim empfohlen |
| `4_led_diffusor_weiss.stl` | Flansch auf dem Bett | weiß oder transparent |
| `5_led_traeger.stl` | flach | |

0,2 mm Schichthöhe, 3 Wände, ohne Stützen. PETG ist wegen der federnden Zungen besser als PLA. Sitzen die Klemmen zu
stramm oder zu locker: `fit` und `snap` (Rückwand), `spk_clip_h` (Lautsprecher).

## Zusammenbauen

![Explosionsansicht](quelle/vorschau/explosion.png)

1. Diffusor von innen in den Schlitz der Frontschale drücken, bis er einrastet.
2. LED-Leiste (10 oder 12 mm breit, 20 LEDs bei 144/m) mit ihrem Klebeband auf den Träger kleben, Kabel durch die Kerbe
   am Ende führen, Träger in den Kanal drücken, bis er einrastet.
3. Power-Schalter am Board auf EIN stellen, er ist später nicht mehr erreichbar. USB-C-Kabel an UART0 stecken.
4. Frontschale auf die Sichtseite legen. Platine schräg mit der Oberkante unter die drei Nasen schieben, dann unten auf
   die zwei Zapfen drücken.
5. Lautsprecher mit der Membran nach unten einlegen, Kabel zur Mitte: erst hinten unter die Nase, dann vorne
   herunterdrücken, bis die Arme einrasten.
6. Stecker aufstecken: Lautsprecher an SPK-R und SPK-L, LED-Leiste an den GPIO-Header (nur dort liegen 5 V an).
7. USB-Kabel nach hinten herausführen und in die Kerbe legen, Boden einschieben, bis alle vier Zungen klicken. Zwei
   Stützen am Boden halten dabei die Platine auf den Zapfen.

Öffnen: mit einem kleinen Schlitzschraubendreher in die Schlitze am Rand der Rückwand, Zunge zur Mitte drücken und die
Rückwand auf dieser Seite etwas herausziehen, dann die andere Seite.

## Maße und ihre Herkunft

- Platine 132 × 80,3 mm, Löcher Ø 3,2 im Raster 126 × 74,3 mm, Glas 120,7 × 76,3 mm, Buchsen: STEP-Modell und
  Eagle-Datei von
  [Elecrow](https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen).
  Im Shop stehen gerundet 131 × 80 mm.
- Lautsprecher 70 × 30 × 16,5 mm:
  [AZ-Delivery-Datenblatt](https://cdn.shopify.com/s/files/1/1509/1638/files/Speaker_mini_3W_datasheet.pdf).
- Lage der aktiven Fläche auf der Platine: aus dem Produktfoto gemessen, ±0,7 mm. Das Fenster ist deshalb je Seite
  0,8 mm größer. Stimmt es am Kalibrierrahmen nicht, `active_cx` und `active_cy` anpassen.

Ändern: `quelle/crowpanel5_case.scad` (OpenSCAD 2021.01), danach `quelle/export_stl.bat` bzw. `.sh`.
