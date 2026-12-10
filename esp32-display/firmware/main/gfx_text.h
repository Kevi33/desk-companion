// Text in Roboto zeichnen (vorab gerasterte 4-Bit-Glyphen aus font_data.c, erzeugt von tools/make_fonts.py).
// Koordinaten wie Canvas.drawText: x links (bzw. Mitte/rechts je nach Ausrichtung), y = Grundlinie.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "gfx.h"

typedef struct {
    uint16_t cp;      // Unicode-Zeichen (nur BMP)
    uint8_t w, h;     // Bitmapgröße in Pixeln
    int8_t x, y;      // Versatz der Bitmap zum Stift; y = Oberkante relativ zur Grundlinie (negativ = darüber)
    uint16_t adv;     // Vorschub in 1/16 Pixel
    uint32_t off;     // Start in bits[]: Zeilen zu je (w+1)/2 Bytes, oberes Halbbyte zuerst
} gfx_glyph_t;

typedef struct {
    uint8_t px;       // Schriftgröße (wie Paint.setTextSize)
    bool bold;
    bool full;        // vollständiger Zeichensatz (sonst nur Ziffern und Uhrzeichen)
    int8_t ascent, descent;
    uint16_t count;
    const gfx_glyph_t *glyphs;   // nach cp sortiert
    const uint8_t *bits;
} gfx_font_t;

extern const gfx_font_t gfx_fonts[];
extern const int gfx_font_count;

typedef enum { GFX_LEFT = 0, GFX_CENTER = 1, GFX_RIGHT = 2 } gfx_align_t;

/** Breite eines UTF-8-Texts in Pixeln (Paint.measureText). */
float gfx_text_width(const char *s, float size, bool bold);

/** Zeichnet UTF-8-Text. Gibt die Breite zurück. */
float gfx_text(gfx_buf_t *b, float x, float y, const char *s, float size, bool bold, uint32_t rgb, float alpha,
               gfx_align_t align);

/**
 * Kürzt prefix + s auf maxw und hängt "…" an (wie Fit in ActiveScene). Passt nicht einmal der
 * Anfang hinter das Präfix, bleibt out leer.
 */
void gfx_text_fit(char *out, size_t cap, const char *prefix, const char *s, float size, bool bold, float maxw);
