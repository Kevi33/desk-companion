// Leerlauf: Punktmatrix mit "Slime"-Brücken (Metaball-Hälse), portiert aus MatrixScene.java.
// Reines Zeichnen ohne ESP-Abhängigkeiten (läuft auch in der PC-Vorschau).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "gfx.h"

#define MATRIX_MAX 400   // höchstens 20 × 20 Punkte

void matrix_init(float w, float h);
/** Raster, Palette, Tempo usw. aus cfg (Raster neu nur bei geänderter Spalten-/Zeilenzahl). */
void matrix_configure(int cols, int rows, float dot_size, float speed, float density, bool diagonal,
                      const uint32_t *dots, const int *weights, int n);
/** simulate = false während des Morphs: keine neuen Brücken und Farbwechsel. */
void matrix_step(float dt, bool simulate);
/** Vollständige Matrix; dim < 1 dunkelt ab. Erweitert dirty um die bemalte Fläche. */
void matrix_draw(gfx_buf_t *b, float dim, gfx_box_t *dirty);
/** Morph: m = 0 alle Punkte an den Ankern (Stats), m = 1 im Raster. */
void matrix_draw_morph(gfx_buf_t *b, float m, const float *ax, const float *ay, const float *ar,
                       const uint32_t *acol);

int matrix_count(void);
float matrix_radius(void);
/** Punktdaten für Übergänge in Kugel/Formen und für die Morph-Anker. */
const float *matrix_x(void);
const float *matrix_y(void);
const float *matrix_scales(void);
const uint32_t *matrix_colors(void);
/** Punktindizes spaltenweise (nach x, dann y). */
const int *matrix_order(void);
