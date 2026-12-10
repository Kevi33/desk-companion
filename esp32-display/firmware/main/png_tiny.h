// Kleiner PNG-Decoder (8 Bit je Kanal, ohne Interlace) samt Base64 und Inflate – für die Emoji-Bilder der Auswahl.
// Ohne Bibliotheken, damit er auch in der PC-Vorschau läuft.
#pragma once
#include <stddef.h>
#include <stdint.h>

/** Base64-PNG nach RGBA (nicht vormultipliziert). Liefert 0 bei Erfolg; Bilder größer als maxw × maxh werden abgelehnt. */
int png_decode_b64(const char *b64, uint8_t *rgba, int maxw, int maxh, int *w, int *h);
