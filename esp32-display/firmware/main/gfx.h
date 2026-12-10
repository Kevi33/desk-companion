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

static inline void gfx_box_clear(gfx_box_t *b) { b->x0 = b->y0 = 1 << 20; b->x1 = b->y1 = -(1 << 20); }
static inline bool gfx_box_empty(const gfx_box_t *b) { return b->x0 >= b->x1 || b->y0 >= b->y1; }
void gfx_box_add(gfx_box_t *b, const gfx_box_t *o);

void gfx_fill(gfx_buf_t *b, const gfx_box_t *box, uint32_t rgb);

/** Gefüllter, kantengeglätteter Kreis. Erweitert {@code dirty} um die bemalte Fläche. */
void gfx_dot(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, gfx_box_t *dirty);

/** Farbhilfen wie Colors.java (ohne Alpha). */
uint32_t gfx_lerp(uint32_t a, uint32_t b, float t);
uint32_t gfx_shade(uint32_t c, float f);
float gfx_luma(uint32_t c);
