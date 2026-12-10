// Kleine Wetter-Symbole aus Grundformen (wie WeatherIcons.java): Sonne, Mond, Wolke, Regen, Schnee,
// Gewitter, Nebel – für die Wetter-Seite und die Kopfzeile der Stats-Ansicht.
#pragma once
#include <stdbool.h>
#include "gfx.h"

/** Symbol für den WMO-Wettercode mittig bei cx/cy; s ≈ halbe Breite. */
void wx_icon(gfx_buf_t *b, float cx, float cy, float s, int code, bool day, float alpha);
void wx_moon_icon(gfx_buf_t *b, float cx, float cy, float s, float alpha);

/**
 * Beleuchteter Teil des Mondes als Vieleck um (0, 0), um rot Grad gedreht.
 * phase: 0 = Neumond, 0,25 = erstes Viertel, 0,5 = Vollmond. Gibt die Punktzahl zurück (xy braucht 2 · 50 Werte).
 */
int wx_moon_shape(float *xy, float phase, float r, float rot_deg);
