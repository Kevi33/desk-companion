#include "gfx.h"
#include <math.h>
#include <string.h>
#include "esp_heap_caps.h"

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

#define blend565 gfx_blend

static void dot(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, float alpha, gfx_box_t *dirty)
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
    int full = (int)(cover * alpha * 256.0f + 0.5f);
    if (full <= 0) return;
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

void gfx_dot(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, gfx_box_t *dirty)
{
    dot(b, cx, cy, r, rgb, 1.f, dirty);
}

void gfx_dot_a(gfx_buf_t *b, float cx, float cy, float r, uint32_t rgb, float alpha)
{
    dot(b, cx, cy, r, rgb, alpha, NULL);
}

static inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

static inline void put(uint16_t *px, uint16_t c, float a)
{
    int ai = (int)(a * 256.f + 0.5f);
    if (ai > 0) *px = blend565(*px, c, ai);
}

void gfx_rect(gfx_buf_t *b, float x0, float y0, float x1, float y1, uint32_t rgb, float alpha)
{
    gfx_round_rect(b, x0, y0, x1, y1, 0.f, rgb, alpha);
}

void gfx_round_rect(gfx_buf_t *b, float x0, float y0, float x1, float y1, float r, uint32_t rgb, float alpha)
{
    if (x1 <= x0 || y1 <= y0 || alpha <= 0.f) return;
    float rmax = fminf(x1 - x0, y1 - y0) / 2.f;
    if (r > rmax) r = rmax;
    if (r < 0.f) r = 0.f;
    uint16_t c = gfx_565(rgb);
    int iy0 = imax(0, (int)floorf(y0)), iy1 = imin(b->h, (int)ceilf(y1));
    int ix0 = imax(0, (int)floorf(x0)), ix1 = imin(b->w, (int)ceilf(x1));
    // ganz bedeckte Spalten (ohne Rundung): [in0, in1)
    int in0 = imax(ix0, (int)ceilf(x0)), in1 = imin(ix1, (int)floorf(x1));
    bool opaque = alpha >= 0.999f;
    for (int iy = iy0; iy < iy1; iy++) {
        uint16_t *row = b->px + (size_t)iy * b->w;
        float py = iy + 0.5f;
        float vcov = clamp01(fminf((float)iy + 1.f, y1) - fmaxf((float)iy, y0));
        bool band = r > 0.f && (py < y0 + r || py > y1 - r);
        if (!band && vcov >= 0.999f && opaque) {
            for (int ix = ix0; ix < in0; ix++) put(&row[ix], c, clamp01((float)ix + 1.f - x0));
            for (int ix = in0; ix < in1; ix++) row[ix] = c;
            for (int ix = imax(in1, in0); ix < ix1; ix++) put(&row[ix], c, clamp01(x1 - (float)ix));
            continue;
        }
        float ccy = py < y0 + r ? y0 + r : y1 - r;
        for (int ix = ix0; ix < ix1; ix++) {
            float px = ix + 0.5f, cov;
            if (band && (px < x0 + r || px > x1 - r)) {
                float ccx = px < x0 + r ? x0 + r : x1 - r;
                float dx = px - ccx, dy = py - ccy;
                cov = clamp01(r + 0.5f - sqrtf(dx * dx + dy * dy));
            } else {
                cov = clamp01(fminf((float)ix + 1.f, x1) - fmaxf((float)ix, x0)) * vcov;
            }
            if (cov > 0.f) put(&row[ix], c, cov * alpha);
        }
    }
}

// ---------------------------------------------------------------- Polygon (Flächen-Akkumulation wie font-rs)
#define ACC_MAX (420 * 420)   // größte Form (z. B. Sonnenstrahlen der Wetter-Seite)
static float *acc;

static void acc_line(float *a, int w, int h, float x0, float y0, float x1, float y1)
{
    if (fabsf(y0 - y1) < 1e-6f) return;
    float dir = 1.f;
    if (y0 > y1) {
        float t;
        t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
        dir = -1.f;
    }
    float dxdy = (x1 - x0) / (y1 - y0);
    float x = x0;
    int ys = (int)y0;
    if (y0 < 0.f) { x -= y0 * dxdy; ys = 0; }
    int ye = imin(h, (int)ceilf(y1));
    for (int y = ys; y < ye; y++) {
        float *line = a + (size_t)y * w;
        float dy = fminf((float)(y + 1), y1) - fmaxf((float)y, y0);
        float xnext = x + dxdy * dy;
        float d = dy * dir;
        float xa = x < xnext ? x : xnext, xb = x < xnext ? xnext : x;
        float xaf = floorf(xa);
        int xai = (int)xaf;
        float xbc = ceilf(xb);
        int xbi = (int)xbc;
        if (xai < 0 || xbi >= w) { x = xnext; continue; }
        if (xbi <= xai + 1) {
            float xmf = 0.5f * (x + xnext) - xaf;
            line[xai] += d - d * xmf;
            line[xai + 1] += d * xmf;
        } else {
            float s = 1.f / (xb - xa);
            float x0f = xa - xaf;
            float a0 = 0.5f * s * (1.f - x0f) * (1.f - x0f);
            float x1f = xb - xbc + 1.f;
            float am = 0.5f * s * x1f * x1f;
            line[xai] += d * a0;
            if (xbi == xai + 2) {
                line[xai + 1] += d * (1.f - a0 - am);
            } else {
                float a1 = s * (1.5f - x0f);
                line[xai + 1] += d * (a1 - a0);
                for (int xi = xai + 2; xi < xbi - 1; xi++) line[xi] += d * s;
                float a2 = a1 + (float)(xbi - xai - 3) * s;
                line[xbi - 1] += d * (1.f - a2 - am);
            }
            line[xbi] += d * am;
        }
        x = xnext;
    }
}

void gfx_poly(gfx_buf_t *b, const float *xy, const int *ends, int ncont, uint32_t rgb, float alpha)
{
    if (alpha <= 0.f || ncont <= 0) return;
    int n = ends[ncont - 1];
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (int i = 0; i < n; i++) {
        minx = fminf(minx, xy[2 * i]);
        maxx = fmaxf(maxx, xy[2 * i]);
        miny = fminf(miny, xy[2 * i + 1]);
        maxy = fmaxf(maxy, xy[2 * i + 1]);
    }
    int bx = (int)floorf(minx), by = (int)floorf(miny);
    int w = (int)ceilf(maxx) - bx + 2, h = (int)ceilf(maxy) - by + 1;
    if (w * h > ACC_MAX || w <= 0 || h <= 0) return;   // nur für kleine Formen gedacht
    if (bx + w <= 0 || by + h <= 0 || bx >= b->w || by >= b->h) return;
    if (!acc) acc = heap_caps_malloc(ACC_MAX * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!acc) return;
    memset(acc, 0, (size_t)w * h * sizeof(float));
    int start = 0;
    for (int k = 0; k < ncont; k++) {
        int end = ends[k];
        for (int i = start; i < end; i++) {
            int j = i + 1 < end ? i + 1 : start;
            acc_line(acc, w, h, xy[2 * i] - bx, xy[2 * i + 1] - by, xy[2 * j] - bx, xy[2 * j + 1] - by);
        }
        start = end;
    }
    uint16_t c = gfx_565(rgb);
    for (int y = 0; y < h; y++) {
        int sy = by + y;
        float sum = 0.f;
        const float *line = acc + (size_t)y * w;
        uint16_t *row = (sy >= 0 && sy < b->h) ? b->px + (size_t)sy * b->w : NULL;
        for (int x = 0; x < w; x++) {
            sum += line[x];
            int sx = bx + x;
            if (!row || sx < 0 || sx >= b->w) continue;
            float cov = fminf(1.f, fabsf(sum));
            if (cov > 0.004f) put(&row[sx], c, cov * alpha);
        }
    }
}

void gfx_line(gfx_buf_t *b, float x0, float y0, float x1, float y1, float width, uint32_t rgb, float alpha)
{
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    float r = width / 2.f;
    if (len < 1e-3f) {
        gfx_dot_a(b, x0, y0, r, rgb, alpha);
        return;
    }
    float nx = -dy / len * r, ny = dx / len * r, ex = dx / len * r, ey = dy / len * r;
    // Kapsel: Rechteck plus Halbkreise (als Vieleck), eine Kontur → keine doppelte Deckung
    float pts[2 * 20];
    int k = 0;
    for (int i = 0; i <= 8; i++) {   // Halbkreis am Ende
        float a = (float)M_PI * (i / 8.f) - (float)M_PI / 2.f;
        float ca = cosf(a), sa = sinf(a);
        pts[k++] = x1 + ex * ca - nx * sa;
        pts[k++] = y1 + ey * ca - ny * sa;
    }
    for (int i = 0; i <= 8; i++) {   // Halbkreis am Anfang
        float a = (float)M_PI * (i / 8.f) + (float)M_PI / 2.f;
        float ca = cosf(a), sa = sinf(a);
        pts[k++] = x0 + ex * ca - nx * sa;
        pts[k++] = y0 + ey * ca - ny * sa;
    }
    int ends[1] = {k / 2};
    gfx_poly(b, pts, ends, 1, rgb, alpha);
}
