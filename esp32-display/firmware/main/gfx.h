// Zeichnen in einen RGB565-Bildpuffer (800×480 im PSRAM).
// Farben werden als 0xRRGGBB übergeben, Kanten werden geglättet.
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t *px;
    int w, h;
} gfx_buf_t;

/** Rechteck, das in einem Frame bemalt wurde (zum gezielten Löschen im nächsten Frame). */
typedef struct {
    int x0, y0, x1, y1;   // x1/y1 exklusiv; leer, wenn x0 >= x1
} gfx_box_t;

static inline uint16_t gfx_565(uint32_t rgb)
{
    return (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}

/** Mischt {@code src} mit Deckung a (0..256) über das Pixel {@code dst}. */
static inline uint16_t gfx_blend(uint16_t dst, uint16_t src, int a)
{
    if (a >= 256) return src;
    if (a <= 0) return dst;
    // Rot und Blau zusammen, Grün getrennt (klassischer 565-Trick mit 32 Stufen)
    uint32_t a5 = (uint32_t)(a + 4) >> 3;   // 0..32
    uint32_t d = ((uint32_t)dst | ((uint32_t)dst << 16)) & 0x07E0F81F;
    uint32_t s = ((uint32_t)src | ((uint32_t)src << 16)) & 0x07E0F81F;
    uint32_t r = (d + (((s - d) * a5) >> 5)) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
}

static inline void gfx_box_clear(gfx_box_t *b) { b->x0 = b->y0 = 1 << 20; b->x1 = b->y1 = -(1 << 20); }
static inline bool gfx_box_empty(const gfx_box_t *b) { return b->x0 >= b->x1 || b->y0 >= b->y1; }
void gfx_box_add(gfx_box_t *b, const gfx_box_t *o);

void gfx_fill(gfx_buf_t *b, const gfx_box_t *box, uint32_t rgb);

/** Gefüllter, kantengeglätteter Kreis. Erweitert {@code dirty} um die bemalte Fläche. */
void gfx_dot(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, gfx_box_t *dirty);

/** Kreis mit Deckkraft 0..1 (Colors.alpha in der App). */
void gfx_dot_a(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, float alpha);

/** Rechteck mit Kommakoordinaten, Kanten geglättet. */
void gfx_rect(gfx_buf_t *b, float x0, float y0, float x1, float y1, uint32_t rgb, float alpha);

/** Abgerundetes Rechteck (Kachel, Balken, Pille), Kanten geglättet. */
void gfx_round_rect(gfx_buf_t *b, float x0, float y0, float x1, float y1, float r, uint32_t rgb, float alpha);

/**
 * Gefülltes Polygon mit Kantenglättung (kleine Formen: Pfeile, Maskottchen-Hals, Striche).
 * xy: Punkte (x, y, x, y, …), ends[i]: Index hinter dem letzten Punkt von Kontur i.
 */
void gfx_poly(gfx_buf_t *b, const float *xy, const int *ends, int ncont, uint32_t rgb, float alpha);

/** Strich mit runden Enden (Spinner). */
void gfx_line(gfx_buf_t *b, float x0, float y0, float x1, float y1, float width, uint32_t rgb, float alpha);

/** Farbhilfen wie Colors.java (ohne Alpha). */
uint32_t gfx_lerp(uint32_t a, uint32_t b, float t);
uint32_t gfx_shade(uint32_t c, float f);
float gfx_luma(uint32_t c);
