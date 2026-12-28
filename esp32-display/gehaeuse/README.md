# Gehäuse fürs CrowPanel 5" (ESP32-P4)

![Vorderansicht](quelle/vorschau/vorne.png)

Pultgehäuse, 152 mm breit, 72 mm tief, 98 mm hoch, Display 65° geneigt. Die zwei Lautsprecher liegen im Boden mit
der Membran nach unten; der Schall tritt vorne und hinten durch den 4-mm-Spalt über dem Tisch aus. Unter dem Display
sitzt die LED-Leiste hinter einem milchigen Streifen. Beide USB-C-Buchsen und der Power-Schalter sind von vorne gesehen
links erreichbar, BOOT und RESET mit einem dünnen Stift durch die Rückwand.

> **Noch nicht gedruckt.** Geprüft ist das Modell nur am Rechner: gegen das STEP-Modell von Elecrow (alle Bauteile ohne
> Kamera), gegen die Lautsprecher mit +0,5 mm Toleranz und beim Einschieben des Bodens.

## Drucken

| Datei | Ausrichtung | Hinweis |
|---|---|---|
| `1_kalibrierrahmen.stl` | wie geladen | zuerst drucken: Passen die vier Löcher, sitzt das Fenster mittig um das Bild? |
| `2_frontschale.stl` | Sichtseite auf dem Bett | |
| `3_boden_mit_rueckwand.stl` | Boden auf dem Bett | Rückwand steht 79 mm hoch, bei Bedarf Brim |
| `4_led_diffusor_weiss.stl` | Flansch auf dem Bett | weiß oder transparent |
| `5_led_traeger.stl` | flach | |

0,2 mm Schichthöhe, 3 Wände, ohne Stützen. PETG oder PLA.

## Schrauben

- 4 × M3×6 für die Platine (selbstschneidend in den Kunststoff)
- 8 × M3×10 Senkkopf und 8 × M3-Mutter für die Lautsprecher
- 4 × M3×10 Senkkopf für Boden und Rückwand
- 4 Klebefüße Ø 8 mm (Mulden sind unten in den Schienen)

## Zusammenbauen

![Explosionsansicht](quelle/vorschau/explosion.png)

1. Diffusor von innen in den Schlitz der Frontschale legen, am Flansch mit etwas Kleber sichern.
2. LED-Leiste (10 oder 12 mm breit, 20 LEDs bei 144/m) mittig auf den Träger kleben, Kabel durch eine der Kerben am
   Ende führen, Träger in den Kanal drücken, bis er einrastet.
3. Platine von hinten einlegen (USB-C-Buchsen von vorne gesehen links) und mit M3×6 festschrauben.
4. Lautsprecher mit der Membran nach unten in den Boden legen, Kabel zur Mitte. Schrauben von unten, Muttern auf die
   Laschen.
5. Stecker aufstecken: Lautsprecher an SPK-R und SPK-L, LED-Leiste an den GPIO-Header (nur dort liegen 5 V an).
6. Boden von hinten einschieben, zwei Schrauben von unten in die Schienen, zwei hinten oben.

## Maße und ihre Herkunft

- Platine 132 × 80,3 mm, Löcher im Raster 126 × 74,3 mm, Glas 120,7 × 76,3 mm, Buchsen: STEP-Modell und Eagle-Datei
  von [Elecrow](https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen).
  Im Shop stehen gerundet 131 × 80 mm.
- Lautsprecher 70 × 30 × 16,5 mm, Löcher Ø 3,2 im Raster 62,5 × 23,5 mm:
  [AZ-Delivery-Datenblatt](https://cdn.shopify.com/s/files/1/1509/1638/files/Speaker_mini_3W_datasheet.pdf).
- Lage der aktiven Fläche auf der Platine: aus dem Produktfoto gemessen, ±0,7 mm. Das Fenster ist deshalb je Seite
  0,8 mm größer. Stimmt es am Kalibrierrahmen nicht, `active_cx` und `active_cy` anpassen.

Ändern: `quelle/crowpanel5_case.scad` (OpenSCAD 2021.01), danach `quelle/export_stl.bat` bzw. `.sh`.
