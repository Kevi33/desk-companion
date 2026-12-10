#include "gfx.h"
#include <math.h>
#include <string.h>

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

void gfx_box_add(gfx_box_t *b, const gfx_box_t *o)
{
    if (gfx_box_empty(o)) return;
    b->x0 = imin(b->x0, o->x0);
    b->y0 = imin(b->y0, o->y0);
    b->x1 = imax(b->x1, o->x1);
    b->y1 = imax(b->y1, o->y1);
}

void gfx_fill(gfx_buf_t *b, const gfx_box_t *box, uint32_t rgb)
{
    int x0 = imax(0, box->x0), y0 = imax(0, box->y0);
    int x1 = imin(b->w, box->x1), y1 = imin(b->h, box->y1);
    if (x0 >= x1 || y0 >= y1) return;
    uint16_t c = gfx_565(rgb);
    for (int y = y0; y < y1; y++) {
        uint16_t *row = b->px + (size_t)y * b->w;
        if (c == 0) {
            memset(row + x0, 0, (size_t)(x1 - x0) * 2);
        } else {
            for (int x = x0; x < x1; x++) row[x] = c;
        }
    }
}

/** Mischt {@code src} mit Deckung a (0..256) über das Pixel. */
static inline uint16_t blend565(uint16_t dst, uint16_t src, int a)
{
    if (a >= 256) return src;
    // Rot und Blau zusammen, Grün getrennt (klassischer 565-Trick mit 32 Stufen)
    uint32_t a5 = (uint32_t)(a + 4) >> 3;   // 0..32
    uint32_t d = ((uint32_t)dst | ((uint32_t)dst << 16)) & 0x07E0F81F;
    uint32_t s = ((uint32_t)src | ((uint32_t)src << 16)) & 0x07E0F81F;
    uint32_t r = (d + (((s - d) * a5) >> 5)) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
}

void gfx_dot(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, gfx_box_t *dirty)
{
    if (r < 0.35f) return;
    // Sehr kleine Punkte: Fläche statt Radius schrumpfen lassen, damit sie nicht flackern
    float cover = 1.0f;
    if (r < 0.75f) {
        cover = (r * r) / (0.75f * 0.75f);
        r = 0.75f;
    }
    int x0 = imax(0, (int)floorf(cx - r - 0.5f)), x1 = imin(b->w, (int)ceilf(cx + r + 0.5f) + 1);
    int y0 = imax(0, (int)floorf(cy - r - 0.5f)), y1 = imin(b->h, (int)ceilf(cy + r + 0.5f) + 1);
    if (x0 >= x1 || y0 >= y1) return;
    uint16_t c = gfx_565(rgb);
    float rin = r - 0.5f, rout = r + 0.5f;
    float rin2 = rin > 0 ? rin * rin : 0, rout2 = rout * rout;
    int full = (int)(cover * 256.0f + 0.5f);
    for (int y = y0; y < y1; y++) {
        float dy = (float)y + 0.5f - cy, dy2 = dy * dy;
        if (dy2 >= rout2) continue;
        uint16_t *row = b->px + (size_t)y * b->w;
        for (int x = x0; x < x1; x++) {
            float dx = (float)x + 0.5f - cx;
            float d2 = dx * dx + dy2;
            if (d2 >= rout2) continue;
            int a;
            if (d2 <= rin2) {
                a = full;
            } else {
                float cov = rout - sqrtf(d2);   // 0..1 am Rand
                a = (int)(cov * (float)full);
            }
            if (a > 0) row[x] = blend565(row[x], c, a);
        }
    }
    if (dirty) {
        gfx_box_t o = {x0, y0, x1, y1};
        gfx_box_add(dirty, &o);
    }
}

uint32_t gfx_lerp(uint32_t a, uint32_t b, float t)
{
    if (t <= 0.f) return a;
    if (t >= 1.f) return b;
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    return ((uint32_t)(ar + (br - ar) * t + 0.5f) << 16) | ((uint32_t)(ag + (bg - ag) * t + 0.5f) << 8)
           | (uint32_t)(ab + (bb - ab) * t + 0.5f);
}

uint32_t gfx_shade(uint32_t c, float f)
{
    int r = imin(255, (int)(((c >> 16) & 0xFF) * f));
    int g = imin(255, (int)(((c >> 8) & 0xFF) * f));
    int bl = imin(255, (int)((c & 0xFF) * f));
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

float gfx_luma(uint32_t c)
{
    return (0.2126f * ((c >> 16) & 0xFF) + 0.7152f * ((c >> 8) & 0xFF) + 0.0722f * (c & 0xFF)) / 255.f;
}
