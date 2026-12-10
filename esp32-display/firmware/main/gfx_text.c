#include "gfx_text.h"
#include <math.h>
#include <string.h>

static uint32_t utf8_next(const char **ps)
{
    const unsigned char *s = (const unsigned char *)*ps;
    uint32_t c = s[0];
    if (c < 0x80) {
        *ps += 1;
        return c;
    }
    int n = c >= 0xF0 ? 3 : (c >= 0xE0 ? 2 : (c >= 0xC0 ? 1 : 0));
    if (n == 0) {
        *ps += 1;
        return 0xFFFD;
    }
    c &= 0x3Fu >> n;
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *ps += i;
            return 0xFFFD;
        }
        c = (c << 6) | (s[i] & 0x3F);
    }
    *ps += n + 1;
    return c;
}

static const gfx_glyph_t *find(const gfx_font_t *f, uint32_t cp)
{
    int lo = 0, hi = f->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint32_t c = f->glyphs[mid].cp;
        if (c == cp) return &f->glyphs[mid];
        if (c < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

/** Bester Satz: genau passend, sonst der nächstgrößere (wird verkleinert), sonst der größte. */
static const gfx_font_t *pick(float size, bool bold, bool need_full)
{
    const gfx_font_t *exact = NULL, *above = NULL, *below = NULL;
    for (int i = 0; i < gfx_font_count; i++) {
        const gfx_font_t *f = &gfx_fonts[i];
        if (f->bold != bold || (need_full && !f->full)) continue;
        float px = f->px;
        if (fabsf(px - size) < 0.26f) exact = f;
        else if (px > size) {
            if (!above || px < above->px) above = f;
        } else if (!below || px > below->px) {
            below = f;
        }
    }
    return exact ? exact : (above ? above : below);
}

typedef struct {
    const gfx_font_t *f;
    const gfx_glyph_t *g;
    float s;   // Maßstab; 1 = pixelgenau aus dem Satz
} res_t;

static float scale_for(const gfx_font_t *f, float size)
{
    return fabsf(f->px - size) < 0.26f ? 1.f : size / f->px;
}

static bool resolve(uint32_t cp, float size, bool bold, const gfx_font_t *main, res_t *r)
{
    if (cp == 0xA0) cp = ' ';
    const gfx_glyph_t *g = main ? find(main, cp) : NULL;
    if (g) {
        r->f = main;
        r->g = g;
        r->s = scale_for(main, size);
        return true;
    }
    // fehlt im Ziffernsatz: aus einem vollen Satz derselben Stärke, sonst aus der anderen
    for (int k = 0; k < 2; k++) {
        const gfx_font_t *f = pick(size, k ? !bold : bold, true);
        if (f && (g = find(f, cp))) {
            r->f = f;
            r->g = g;
            r->s = scale_for(f, size);
            return true;
        }
    }
    return false;
}

static float advance(uint32_t cp, float size, bool bold, const gfx_font_t *main)
{
    res_t r;
    return resolve(cp, size, bold, main, &r) ? r.g->adv / 16.f * r.s : size * 0.3f;
}

float gfx_text_width(const char *s, float size, bool bold)
{
    if (!s) return 0.f;
    const gfx_font_t *m = pick(size, bold, false);
    float w = 0.f;
    while (*s) w += advance(utf8_next(&s), size, bold, m);
    return w;
}

static inline int nib_at(const gfx_glyph_t *g, const uint8_t *bits, int i, int j)
{
    if (i < 0 || j < 0 || i >= g->w || j >= g->h) return 0;
    uint8_t v = bits[g->off + (size_t)j * ((g->w + 1) >> 1) + (i >> 1)];
    return (i & 1) ? (v & 15) : (v >> 4);
}

static void blit(gfx_buf_t *b, const gfx_glyph_t *g, const uint8_t *bits, int ox, int oy, uint16_t c,
                 const int lut[16])
{
    int stride = (g->w + 1) >> 1;
    int x0 = ox + g->x, y0 = oy + g->y;
    if (x0 >= b->w || y0 >= b->h || x0 + g->w <= 0 || y0 + g->h <= 0) return;
    for (int j = 0; j < g->h; j++) {
        int y = y0 + j;
        if (y < 0 || y >= b->h) continue;
        const uint8_t *src = bits + g->off + (size_t)j * stride;
        uint16_t *row = b->px + (size_t)y * b->w;
        for (int i = 0; i < g->w; i++) {
            int x = x0 + i;
            if ((unsigned)x >= (unsigned)b->w) continue;
            int nib = (i & 1) ? (src[i >> 1] & 15) : (src[i >> 1] >> 4);
            if (nib) row[x] = gfx_blend(row[x], c, lut[nib]);
        }
    }
}

/** Verkleinert/vergrößert (bilinear) – für Zwischengrößen, die nicht als eigener Satz vorliegen. */
static void blit_scaled(gfx_buf_t *b, const gfx_glyph_t *g, const uint8_t *bits, float px, float py, float s,
                        uint16_t c, float alpha)
{
    float fx0 = px + g->x * s, fy0 = py + g->y * s;
    int x0 = (int)floorf(fx0), y0 = (int)floorf(fy0);
    int x1 = (int)ceilf(fx0 + g->w * s), y1 = (int)ceilf(fy0 + g->h * s);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > b->w) x1 = b->w;
    if (y1 > b->h) y1 = b->h;
    float inv = 1.f / s, k = alpha * 256.f / 15.f;
    for (int y = y0; y < y1; y++) {
        float v = (y + 0.5f - fy0) * inv - 0.5f;
        int j = (int)floorf(v);
        float fv = v - j;
        uint16_t *row = b->px + (size_t)y * b->w;
        for (int x = x0; x < x1; x++) {
            float u = (x + 0.5f - fx0) * inv - 0.5f;
            int i = (int)floorf(u);
            float fu = u - i;
            float top = nib_at(g, bits, i, j) * (1.f - fu) + nib_at(g, bits, i + 1, j) * fu;
            float bot = nib_at(g, bits, i, j + 1) * (1.f - fu) + nib_at(g, bits, i + 1, j + 1) * fu;
            float a = top + (bot - top) * fv;
            if (a > 0.1f) row[x] = gfx_blend(row[x], c, (int)(a * k + 0.5f));
        }
    }
}

float gfx_text(gfx_buf_t *b, float x, float y, const char *s, float size, bool bold, uint32_t rgb, float alpha,
               gfx_align_t align)
{
    if (!s || !*s) return 0.f;
    float w = gfx_text_width(s, size, bold);
    if (alpha <= 0.f) return w;
    if (align == GFX_CENTER) x -= w / 2.f;
    else if (align == GFX_RIGHT) x -= w;
    const gfx_font_t *m = pick(size, bold, false);
    uint16_t c = gfx_565(rgb);
    int lut[16];
    for (int i = 0; i < 16; i++) lut[i] = (int)(i / 15.f * alpha * 256.f + 0.5f);
    float pen = x;
    int oy = (int)floorf(y + 0.5f);
    while (*s) {
        uint32_t cp = utf8_next(&s);
        res_t r;
        if (!resolve(cp, size, bold, m, &r)) {
            pen += size * 0.3f;
            continue;
        }
        if (r.g->w) {
            if (r.s == 1.f) blit(b, r.g, r.f->bits, (int)floorf(pen + 0.5f), oy, c, lut);
            else blit_scaled(b, r.g, r.f->bits, pen, y, r.s, c, alpha);
        }
        pen += r.g->adv / 16.f * r.s;
    }
    return w;
}

void gfx_text_fit(char *out, size_t cap, const char *prefix, const char *s, float size, bool bold, float maxw)
{
    if (!cap) return;
    out[0] = 0;
    if (!prefix) prefix = "";
    if (!s) s = "";
    size_t lp = strlen(prefix), ls = strlen(s);
    if (lp + ls + 4 > cap) ls = cap > lp + 4 ? cap - lp - 4 : 0;
    memcpy(out, prefix, lp);
    memcpy(out + lp, s, ls);
    out[lp + ls] = 0;
    if (gfx_text_width(out, size, bold) <= maxw) return;
    const gfx_font_t *m = pick(size, bold, false);
    float ell = advance(0x2026, size, bold, m);
    // wie Paint.breakText: so viele Zeichen, wie vor das "…" passen
    size_t cut = 0;
    if (maxw > ell) {
        float acc = 0.f;
        const char *p = out;
        while (*p) {
            const char *q = p;
            float a = advance(utf8_next(&q), size, bold, m);
            if (acc + a > maxw - ell) break;
            acc += a;
            p = q;
        }
        cut = (size_t)(p - out);
    }
    if (cut <= lp) {
        out[0] = 0;
        return;
    }
    while (cut > 0 && (unsigned char)out[cut - 1] <= ' ') cut--;   // trim()
    memcpy(out + cut, "\xE2\x80\xA6", 4);
}
