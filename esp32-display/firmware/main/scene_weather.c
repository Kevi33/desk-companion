// Wetter-Seite, gleiche Regeln und Farben wie WeatherScene.java (nur Querformat).
// Wolken und Nebel sind einmal weich gerechnete Graustufen-Bilder im PSRAM, Verläufe laufen über Tabellen.
#include "scene_weather.h"
#include <math.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "fmt.h"
#include "gfx_text.h"
#include "weather_icons.h"

enum { CLOUD, DARK, RAIN, SNOW, FOG, SUN, STORM, HAIL, SLANT, NIGHT, DUSK, N_P };
#define MAX_RAIN 170
#define MAX_SNOW 150
#define N_STARS 90
#define N_CLOUDS 9
#define N_SPLASH 36
#define MAX_HAIL 40
#define C_TEXT 0xF4F2EC

// ------------------------------------------------------------ Zufall (fester Startwert wie new Random(7))
static uint32_t seed = 7u * 2654435761u;
static uint32_t rnd32(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
static float rndf(void) { return (rnd32() >> 8) * (1.f / 16777216.f); }

static float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
static float smooth(float e0, float e1, float x)
{
    float u = clamp01((x - e0) / (e1 - e0));
    return u * u * (3 - 2 * u);
}
static float bump(float d, float width)
{
    float u = 1.f - fabsf(d) / width;
    return u <= 0.f ? 0.f : u * u * (3 - 2 * u);
}
static int jround(float v) { return (int)floorf(v + 0.5f); }   // Math.round

// ------------------------------------------------------------ Zustand
static float W = 800.f, H = 480.f, t;
static dc_weather_t wx;
static dc_config_t cfg;
static bool has_cfg;
static int64_t clock_ms, server_ms, clock_at, now_ms_;
static bool connected;
static float cur[N_P], tgt[N_P];
static bool snapped;
static float wind_dir = 1.f, wind_kmh;

static float rX[MAX_RAIN], rY[MAX_RAIN], rZ[MAX_RAIN], rF[MAX_RAIN];
static float sX[MAX_SNOW], sY[MAX_SNOW], sR[MAX_SNOW], sP[MAX_SNOW];
static float spX[N_SPLASH], spY[N_SPLASH], spT[N_SPLASH];
static int sp_next;
static float hX[MAX_HAIL], hY[MAX_HAIL], hV[MAX_HAIL];
static float stX[N_STARS], stY[N_STARS], stR[N_STARS], stP[N_STARS];
static float shootT = 99.f, shoot_next = 8.f, shootX, shootY, shootA;
static float bolt[64 * 4];
static int boltN;
static float boltT = 99.f, bolt_next = 3.f;
static float cX[N_CLOUDS], cY[N_CLOUDS], cS[N_CLOUDS], cV[N_CLOUDS];
static int cB[N_CLOUDS];
static uint32_t sky_cols[3];

// Vordergrund-Cache
static uint32_t built_serial = 0xFFFFFFFF;
static float hour_px[24], hour_py[24];
static int hour_cols;
static float week_min, week_max;
static uint32_t range_cols[6];

// ------------------------------------------------------------ Dithering (gegen Stufen in RGB565)
static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

/** Mischen mit geordnetem Dithering der Deckung (0..256): weiche Verläufe ohne Ringe. */
static inline uint16_t blend_d(uint16_t dst, uint16_t src, int a, int x, int y)
{
    a += (BAYER[y & 3][x & 3] >> 1) - 4;
    if (a <= 0) return dst;
    return gfx_blend(dst, src, a > 256 ? 256 : a);
}

/** Farbe nach RGB565 mit Dithering (für den Himmelsverlauf). */
static inline uint16_t rgb565_d(float r, float g, float b, int x, int y)
{
    float d = BAYER[y & 3][x & 3] / 16.f;
    int ri = (int)(r / 8.f + d), gi = (int)(g / 4.f + d), bi = (int)(b / 8.f + d);
    ri = ri > 31 ? 31 : ri;
    gi = gi > 63 ? 63 : gi;
    bi = bi > 31 ? 31 : bi;
    return (uint16_t)((ri << 11) | (gi << 5) | bi);
}

// ------------------------------------------------------------ Verläufe (Tabellen über d²)
typedef struct {
    uint32_t c[256];
    uint8_t a[256];
} rlut_t;
static rlut_t sun_glow, moon_glow, scrim;

/** Stopps (Position, ARGB) wie RadialGradient; Tabelle über d²/R² (spart die Wurzel je Pixel). */
static void build_lut(rlut_t *l, const float *pos, const uint32_t *argb, int n)
{
    for (int i = 0; i < 256; i++) {
        float f = sqrtf(i / 255.f);
        int k = 0;
        while (k < n - 2 && f > pos[k + 1]) k++;
        float u = clamp01((f - pos[k]) / fmaxf(1e-4f, pos[k + 1] - pos[k]));
        uint32_t c0 = argb[k], c1 = argb[k + 1];
        float a0 = (c0 >> 24) / 255.f, a1 = (c1 >> 24) / 255.f;
        l->c[i] = gfx_lerp(c0 & 0xFFFFFF, c1 & 0xFFFFFF, u);
        l->a[i] = (uint8_t)lroundf((a0 + (a1 - a0) * u) * 255.f);
    }
}

/** Elliptischer Verlauf um (cx, cy) mit Halbachsen rx/ry, Deckkraft mal alpha. */
static void radial(gfx_buf_t *b, float cx, float cy, float rx, float ry, const rlut_t *l, float alpha)
{
    if (alpha <= 0.004f) return;
    int y0 = (int)fmaxf(0.f, floorf(cy - ry)), y1 = (int)fminf((float)b->h, ceilf(cy + ry));
    int amul = (int)(alpha * 256.f);
    for (int y = y0; y < y1; y++) {
        float dy = (y + 0.5f - cy) / ry, dy2 = dy * dy;
        if (dy2 >= 1.f) continue;
        float half = rx * sqrtf(1.f - dy2);
        int x0 = (int)fmaxf(0.f, floorf(cx - half)), x1 = (int)fminf((float)b->w, ceilf(cx + half));
        uint16_t *row = b->px + (size_t)y * b->w;
        float inv = 1.f / (rx * rx);
        for (int x = x0; x < x1; x++) {
            float dx = x + 0.5f - cx;
            float d2 = dx * dx * inv + dy2;
            if (d2 >= 1.f) continue;
            int i = (int)(d2 * 255.f);
            int a = (l->a[i] * amul) >> 8;
            if (a > 0) row[x] = blend_d(row[x], gfx_565(l->c[i]), a + (a >> 7), x, y);
        }
    }
}

// ------------------------------------------------------------ Weiche Bilder (Wolken, Nebel)
typedef struct {
    int w, h;
    uint8_t *a;   // Deckung
    uint8_t *l;   // Licht: 0 = Schattenseite (C9D2DC), 255 = weiß; NULL = immer weiß
} sprite_t;
static sprite_t clouds[3], fog_spr;

static void box_blur(float *p, int w, int h, int r, float *tmp)
{
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) {   // waagrecht
            float *row = p + (size_t)y * w, sum = 0.f;
            for (int x = -r; x <= r; x++) sum += row[x < 0 ? 0 : (x >= w ? w - 1 : x)];
            for (int x = 0; x < w; x++) {
                tmp[x] = sum / (2 * r + 1);
                int xo = x - r, xi = x + r + 1;
                sum += row[xi >= w ? w - 1 : xi] - row[xo < 0 ? 0 : xo];
            }
            memcpy(row, tmp, sizeof(float) * w);
        }
        for (int x = 0; x < w; x++) {   // senkrecht
            float sum = 0.f;
            for (int y = -r; y <= r; y++) sum += p[(size_t)(y < 0 ? 0 : (y >= h ? h - 1 : y)) * w + x];
            for (int y = 0; y < h; y++) {
                tmp[y] = sum / (2 * r + 1);
                int yo = y - r, yi = y + r + 1;
                sum += p[(size_t)(yi >= h ? h - 1 : yi) * w + x] - p[(size_t)(yo < 0 ? 0 : yo) * w + x];
            }
            for (int y = 0; y < h; y++) p[(size_t)y * w + x] = tmp[y];
        }
    }
}

/** Kreis (oder Ellipse) mit Kantenglättung in die Deckungs-/Lichtpuffer malen (deckend darüber). */
static void paint_ellipse(float *A, float *L, int w, int h, float cx, float cy, float rx, float ry, float lit)
{
    int x0 = (int)fmaxf(0.f, cx - rx - 1), x1 = (int)fminf((float)w, cx + rx + 2);
    int y0 = (int)fmaxf(0.f, cy - ry - 1), y1 = (int)fminf((float)h, cy + ry + 2);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
            float d = sqrtf(dx * dx + dy * dy);
            float cov = clamp01((1.f - d) * fminf(rx, ry) + 0.5f);
            if (cov <= 0.f) continue;
            size_t i = (size_t)y * w + x;
            A[i] = A[i] * (1.f - cov) + cov;
            if (L) L[i] = L[i] * (1.f - cov) + lit * cov;   // vormultipliziert
        }
}

static void paint_rect(float *A, float *L, int w, float x0, float y0, float x1, float y1, float lit)
{
    for (int y = (int)y0; y < (int)y1; y++)
        for (int x = (int)x0; x < (int)x1; x++) {
            size_t i = (size_t)y * w + x;
            A[i] = 1.f;
            L[i] = lit;
        }
}

static void finish_sprite(sprite_t *s, float *A, float *L)
{
    size_t n = (size_t)s->w * s->h;
    s->a = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s->l = L ? heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    if (!s->a || (L && !s->l)) {
        s->w = 0;
        return;
    }
    for (size_t i = 0; i < n; i++) {
        s->a[i] = (uint8_t)lroundf(clamp01(A[i]) * 255.f);
        if (L) s->l[i] = (uint8_t)lroundf(A[i] > 0.002f ? clamp01(L[i] / A[i]) * 255.f : 255.f);
    }
}

static void build_sprites(void)
{
    const int bw = 360, bh = 180;
    size_t n = (size_t)512 * 180;
    float *A = heap_caps_malloc(n * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    float *L = heap_caps_malloc(n * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    float *tmp = heap_caps_malloc(512 * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!A || !L || !tmp) return;
    uint32_t s = seed;
    seed = 11u * 2654435761u;   // wie new Random(11)
    for (int k = 0; k < 3; k++) {
        memset(A, 0, (size_t)bw * bh * sizeof(float));
        memset(L, 0, (size_t)bw * bh * sizeof(float));
        int cnt = 6 + k * 2;
        float px[10], py[10], pr[10];
        for (int i = 0; i < cnt; i++) {
            float u = (i + 0.5f) / cnt;
            px[i] = bw * (0.16f + 0.68f * u) + (rndf() - 0.5f) * 22.f;
            float hump = sinf((float)M_PI * u);
            pr[i] = bh * (0.16f + 0.2f * hump + rndf() * 0.07f);
            py[i] = bh * 0.66f - pr[i] * (0.35f + 0.5f * hump) + (rndf() - 0.5f) * 8.f;
        }
        for (int i = 0; i < cnt; i++) paint_ellipse(A, L, bw, bh, px[i], py[i] + 7.f, pr[i], pr[i], 0.f);   // Schatten
        paint_rect(A, L, bw, bw * 0.17f, bh * 0.52f, bw * 0.83f, bh * 0.74f, 0.f);
        for (int i = 0; i < cnt; i++) paint_ellipse(A, L, bw, bh, px[i], py[i] - 2.f, pr[i] * 0.9f, pr[i] * 0.9f, 1.f);
        box_blur(A, bw, bh, 5, tmp);
        box_blur(L, bw, bh, 5, tmp);
        clouds[k] = (sprite_t){bw, bh, NULL, NULL};
        finish_sprite(&clouds[k], A, L);
    }
    seed = s;
    const int fw = 512, fh = 110;
    memset(A, 0, (size_t)fw * fh * sizeof(float));
    paint_ellipse(A, NULL, fw, fh, 256.f, 55.f, 216.f, 23.f, 1.f);
    paint_ellipse(A, NULL, fw, fh, 225.f, 46.f, 105.f, 24.f, 1.f);
    box_blur(A, fw, fh, 14, tmp);
    fog_spr = (sprite_t){fw, fh, NULL, NULL};
    finish_sprite(&fog_spr, A, NULL);
    heap_caps_free(A);
    heap_caps_free(L);
    heap_caps_free(tmp);
}

/** Bild skaliert nach (x, y, dw, dh) zeichnen, eingefärbt mit mul (LightingColorFilter), Deckkraft alpha. */
static void blit(gfx_buf_t *b, const sprite_t *s, float x, float y, float dw, float dh, uint32_t mul, float alpha)
{
    if (s->w <= 0 || alpha <= 0.004f) return;
    uint16_t pal[16];
    for (int i = 0; i < 16; i++) {
        uint32_t c = s->l ? gfx_lerp(0xC9D2DC, 0xFFFFFF, i / 15.f) : 0xFFFFFF;
        int r = (((c >> 16) & 0xFF) * ((mul >> 16) & 0xFF)) / 255, g = (((c >> 8) & 0xFF) * ((mul >> 8) & 0xFF)) / 255,
            bl = ((c & 0xFF) * (mul & 0xFF)) / 255;
        pal[i] = gfx_565(((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl);
    }
    int x0 = (int)fmaxf(0.f, floorf(x)), x1 = (int)fminf((float)b->w, ceilf(x + dw));
    int y0 = (int)fmaxf(0.f, floorf(y)), y1 = (int)fminf((float)b->h, ceilf(y + dh));
    if (x0 >= x1 || y0 >= y1) return;
    int amul = (int)(alpha * 256.f);
    int32_t stepx = (int32_t)(s->w / dw * 65536.f);
    for (int yy = y0; yy < y1; yy++) {
        int sy = (int)((yy + 0.5f - y) * s->h / dh);
        if (sy < 0 || sy >= s->h) continue;
        const uint8_t *ar = s->a + (size_t)sy * s->w, *lr = s->l ? s->l + (size_t)sy * s->w : NULL;
        uint16_t *row = b->px + (size_t)yy * b->w;
        int32_t sxf = (int32_t)((x0 + 0.5f - x) * s->w / dw * 65536.f);
        for (int xx = x0; xx < x1; xx++, sxf += stepx) {
            int sx = sxf >> 16;
            if (sx < 0 || sx >= s->w) continue;
            int a = (ar[sx] * amul) >> 8;
            if (a < 2) continue;
            row[xx] = blend_d(row[xx], pal[lr ? lr[sx] >> 4 : 15], a + (a >> 7), xx, yy);
        }
    }
}

// ------------------------------------------------------------ Aufbau
void weather_init(int w, int h)
{
    W = (float)w;
    H = (float)h;
    for (int i = 0; i < N_STARS; i++) {
        stX[i] = rndf();
        stY[i] = rndf() * rndf();   // oben dichter
        stR[i] = 0.6f + rndf() * rndf() * 1.6f;
        stP[i] = rndf() * 6.28f;
    }
    for (int i = 0; i < MAX_RAIN; i++) {
        rZ[i] = rndf();
        rX[i] = rndf();
        rY[i] = -rndf();
        rF[i] = 0.86f + rndf() * 0.14f;
    }
    for (int i = 0; i < MAX_SNOW; i++) {
        sX[i] = rndf();
        sY[i] = rndf();
        sR[i] = 1.2f + rndf() * rndf() * 2.8f;
        sP[i] = rndf() * 6.28f;
    }
    for (int i = 0; i < MAX_HAIL; i++) {
        hX[i] = rndf();
        hY[i] = -rndf();
        hV[i] = 0.8f + rndf() * 0.4f;
    }
    for (int i = 0; i < N_SPLASH; i++) spT[i] = 9.f;
    for (int i = 0; i < N_CLOUDS; i++) {   // gleichmäßig verteilt, damit wenige Wolken nicht aufeinander kleben
        cX[i] = fmodf(i * 0.37f, 1.f);
        cY[i] = 0.02f + fmodf(i * 0.61f, 1.f) * 0.36f;
        cS[i] = 0.55f + fmodf(i * 0.53f, 1.f) * 0.75f;
        cV[i] = 0.55f + fmodf(i * 0.29f, 1.f) * 0.8f;
        cB[i] = i % 3;
    }
    tgt[SUN] = cur[SUN] = 1.f;
    build_sprites();
    const float p1[4] = {0.f, 0.18f, 0.5f, 1.f};
    const uint32_t c1[4] = {0xAAFFF4CC, 0x44FFE7A3, 0x14FFE0A0, 0x00FFE0A0};
    build_lut(&sun_glow, p1, c1, 4);
    const float p2[3] = {0.f, 0.25f, 1.f};
    const uint32_t c2[3] = {0x55DDE6FF, 0x18C8D4FF, 0x00C8D4FF};
    build_lut(&moon_glow, p2, c2, 3);
    const float p3[3] = {0.f, 0.55f, 1.f};
    const uint32_t c3[3] = {0x99000000, 0x55000000, 0x00000000};
    build_lut(&scrim, p3, c3, 3);
}

void weather_set_config(const dc_config_t *c)
{
    cfg = *c;
    has_cfg = true;
}

void weather_set(const dc_weather_t *w) { wx = *w; }

void weather_set_clock(int64_t local_ms, int64_t srv_ms, int64_t rx_ms)
{
    clock_ms = local_ms;
    server_ms = srv_ms;
    clock_at = rx_ms;
}

static int local_minute(void)
{
    if (clock_ms == 0) return -1;
    int64_t now = clock_ms + (now_ms_ - clock_at);
    return (int)((now / 60000) % 1440);
}

// ------------------------------------------------------------ Zielwerte aus Wettercode, Wind und Uhrzeit
static void targets(void)
{
    float cloud = 0.2f, dark = 0.f, rain = 0.f, snow = 0.f, fog = 0.f, sun = 1.f, storm = 0.f, hail = 0.f;
    const dc_weather_t *w = wx.valid ? &wx : NULL;
    int code = w ? w->code : -1;
    switch (code) {
        case 0: cloud = 0.f; break;
        case 1: cloud = 0.22f; break;
        case 2: cloud = 0.5f; sun = 0.9f; break;
        case 3: cloud = 1.f; dark = 0.3f; sun = 0.f; break;
        case 45: case 48: fog = 1.f; cloud = 0.45f; dark = 0.15f; sun = 0.25f; break;
        case 51: rain = 0.16f; break;
        case 53: rain = 0.24f; break;
        case 55: case 56: case 57: rain = 0.32f; break;
        case 61: rain = 0.45f; break;
        case 63: rain = 0.7f; break;
        case 65: rain = 1.f; break;
        case 66: rain = 0.5f; hail = 0.2f; break;
        case 67: rain = 0.85f; hail = 0.3f; break;
        case 80: rain = 0.45f; cloud = 0.75f; sun = 0.35f; break;
        case 81: rain = 0.7f; cloud = 0.9f; sun = 0.1f; break;
        case 82: rain = 1.f; dark = 0.7f; break;
        case 71: snow = 0.35f; break;
        case 73: snow = 0.65f; break;
        case 75: snow = 1.f; break;
        case 77: snow = 0.3f; break;
        case 85: snow = 0.55f; break;
        case 86: snow = 0.9f; break;
        case 95: rain = 0.75f; storm = 1.f; break;
        case 96: case 99: rain = 0.8f; storm = 1.f; hail = 0.7f; break;
        default: break;
    }
    if (rain > 0.f || snow > 0.f || storm > 0.f) {
        if (code < 80 || code > 81) {
            cloud = 1.f;
            sun = 0.f;
        }
        dark = fmaxf(dark, 0.25f + 0.45f * rain + 0.25f * storm - 0.25f * snow);
    }
    if (w && code >= 0 && code <= 3 && w->cloud >= 0) cloud = (cloud + w->cloud / 100.f) / 2.f;

    wind_kmh = w && !isnan(w->wind) ? w->wind : 8.f;
    if (w && w->wdeg >= 0) {
        float east = -sinf(w->wdeg * (float)M_PI / 180.f);   // Wind aus Westen weht nach rechts
        wind_dir = fabsf(east) < 0.2f ? (wind_dir >= 0 ? 1.f : -1.f) : (east > 0 ? 1.f : -1.f);
    }
    float slant = fminf(0.5f, wind_kmh / 70.f) * wind_dir;

    int m = local_minute();
    float night, dusk = 0.f;
    if (w && w->srm >= 0 && w->ssm > w->srm && m >= 0) {
        float day = smooth(w->srm - 25, w->srm + 20, m) * (1.f - smooth(w->ssm - 20, w->ssm + 25, m));
        night = 1.f - day;
        dusk = fmaxf(bump(m - w->srm, 55.f), bump(m - w->ssm, 55.f));
    } else if (w) {
        night = w->day ? 0.f : 1.f;
    } else {
        night = m < 0 ? 0.f : (m < 7 * 60 || m >= 19 * 60 ? 1.f : 0.f);
    }
    dusk *= 1.f - 0.75f * cloud;
    float v[N_P] = {cloud, dark, rain, snow, fog, sun, storm, hail, slant, night, dusk};
    memcpy(tgt, v, sizeof(v));
}

// ------------------------------------------------------------ Himmel
static void draw_sky(gfx_buf_t *b)
{
    float cloud = cur[CLOUD], night = cur[NIGHT], dusk = cur[DUSK];
    uint32_t dT = 0x2C7BD3, dB = 0x8DC9F3, nT = 0x060B22, nB = 0x1D2A5C;
    dT = gfx_lerp(dT, 0x5D7086, cloud * 0.85f);
    dB = gfx_lerp(dB, 0xA2B1C1, cloud * 0.85f);
    nT = gfx_lerp(nT, 0x12161E, cloud * 0.85f);
    nB = gfx_lerp(nB, 0x2A303B, cloud * 0.85f);
    float fog = cur[FOG] * 0.8f, snow = cur[SNOW] * 0.75f, rain = cur[RAIN] * 0.8f, storm = cur[STORM] * 0.9f;
    dT = gfx_lerp(dT, 0x95A1AD, fog);
    dB = gfx_lerp(dB, 0xCBD2D9, fog);
    nT = gfx_lerp(nT, 0x1B1F27, fog);
    nB = gfx_lerp(nB, 0x393F48, fog);
    dT = gfx_lerp(dT, 0x7E93AB, snow);
    dB = gfx_lerp(dB, 0xD2DBE5, snow);
    nT = gfx_lerp(nT, 0x161E2C, snow);
    nB = gfx_lerp(nB, 0x3B485E, snow);
    dT = gfx_lerp(dT, 0x374555, rain);
    dB = gfx_lerp(dB, 0x6A7A8B, rain);
    nT = gfx_lerp(nT, 0x0B0F16, rain);
    nB = gfx_lerp(nB, 0x212935, rain);
    dT = gfx_lerp(dT, 0x1D222D, storm);
    dB = gfx_lerp(dB, 0x414958, storm);
    nT = gfx_lerp(nT, 0x07090D, storm);
    nB = gfx_lerp(nB, 0x181C24, storm);
    uint32_t top = gfx_lerp(dT, nT, night), bot = gfx_lerp(dB, nB, night), mid = gfx_lerp(top, bot, 0.55f);
    if (dusk > 0.01f) {
        top = gfx_lerp(top, 0x3C4A8E, dusk * 0.55f);
        mid = gfx_lerp(mid, 0xD9768A, dusk * 0.45f);
        bot = gfx_lerp(bot, 0xF39A55, dusk * 0.75f);
    }
    sky_cols[0] = top;
    sky_cols[1] = mid;
    sky_cols[2] = bot;
    for (int y = 0; y < b->h; y++) {
        float u = (float)y / (b->h - 1);
        uint32_t c0 = u < 0.5f ? top : mid, c1 = u < 0.5f ? mid : bot;
        float k = u < 0.5f ? u * 2.f : (u - 0.5f) * 2.f;
        float r = ((c0 >> 16) & 0xFF) + ((float)((c1 >> 16) & 0xFF) - ((c0 >> 16) & 0xFF)) * k;
        float g = ((c0 >> 8) & 0xFF) + ((float)((c1 >> 8) & 0xFF) - ((c0 >> 8) & 0xFF)) * k;
        float bl = (c0 & 0xFF) + ((float)(c1 & 0xFF) - (c0 & 0xFF)) * k;
        uint16_t v[4];
        for (int i = 0; i < 4; i++) v[i] = rgb565_d(r, g, bl, i, y);
        uint16_t *row = b->px + (size_t)y * b->w;
        for (int x = 0; x < b->w; x++) row[x] = v[x & 3];
    }
}

static void draw_stars(gfx_buf_t *b, float dt)
{
    float vis = cur[NIGHT] * (1.f - cur[CLOUD] * 0.92f) * (1.f - cur[FOG]) * (1.f - cur[DUSK] * 0.6f);
    if (vis < 0.02f) return;
    float hh = H * 0.75f;
    for (int i = 0; i < N_STARS; i++) {
        float tw = 0.55f + 0.45f * sinf(t * (0.8f + (i % 5) * 0.35f) + stP[i]);
        gfx_dot_a(b, stX[i] * W, stY[i] * hh, stR[i], 0xF3F6FF, vis * tw * (0.45f + stR[i] * 0.3f));
    }
    shoot_next -= dt;   // Sternschnuppe ab und zu
    if (shoot_next <= 0.f && vis > 0.5f) {
        shoot_next = 10.f + rndf() * 18.f;
        shootT = 0.f;
        shootX = W * (0.25f + rndf() * 0.6f);
        shootY = hh * (0.05f + rndf() * 0.35f);
        shootA = (150.f + rndf() * 30.f) * (float)M_PI / 180.f;
    }
    if (shootT < 0.9f) {
        shootT += dt;
        float u = shootT / 0.9f, len = 90.f, ca = cosf(shootA), sa = sinf(shootA);
        float hx = shootX + ca * 260.f * u, hy = shootY + sa * 260.f * u;
        float a = vis * (u < 0.2f ? u / 0.2f : 1.f - (u - 0.2f) / 0.8f);
        for (int s = 0; s < 6; s++) {
            float f0 = s / 6.f, f1 = (s + 1) / 6.f;
            gfx_line(b, hx - ca * len * f0, hy - sa * len * f0, hx - ca * len * f1, hy - sa * len * f1, 1.6f, 0xFFFFFF,
                     a * (1.f - f0));
        }
    }
}

static void draw_sun(gfx_buf_t *b, float x, float y, float vis)
{
    float R = fmaxf(W, H) * 0.34f, rr = 26.f;
    radial(b, x, y, R, R, &sun_glow, vis);
    // Strahlen: 12 schmale Dreiecke, langsam drehend
    float xy[12 * 3 * 2];
    int ends[12];
    float rot = t * 3.f * (float)M_PI / 180.f;
    for (int i = 0; i < 12; i++) {
        float a = i * (float)M_PI / 6.f + rot, da = 0.07f, l = R * (i % 2 == 0 ? 0.62f : 0.42f);
        float *p = xy + i * 6;
        p[0] = x + cosf(a - da) * rr * 1.6f;
        p[1] = y + sinf(a - da) * rr * 1.6f;
        p[2] = x + cosf(a) * l;
        p[3] = y + sinf(a) * l;
        p[4] = x + cosf(a + da) * rr * 1.6f;
        p[5] = y + sinf(a + da) * rr * 1.6f;
        ends[i] = (i + 1) * 3;
    }
    gfx_poly(b, xy, ends, 12, 0xFFF6D6, 0.09f * vis * (1.f + 0.25f * sinf(t * 0.7f)));
    uint32_t core = gfx_lerp(0xFFF8E1, 0xFFC07A, cur[DUSK]);
    gfx_dot_a(b, x, y, rr * 1.45f, core, 0.35f * vis);
    gfx_dot_a(b, x, y, rr, core, vis);
}

static void draw_moon(gfx_buf_t *b, float x, float y, float vis)
{
    float R = fmaxf(W, H) * 0.2f, r = 21.f;
    int64_t now = clock_ms != 0 ? clock_ms : 1796913380000LL;
    double days = (now - 947182440000LL) / 86400000.0;   // synodischer Monat ab Neumond 6.1.2000
    float phase = (float)fmod(days / 29.530588853, 1.0);
    radial(b, x, y, R, R, &moon_glow, vis * fmaxf(0.25f, 1.f - fabsf(phase - 0.5f) * 1.5f));
    gfx_dot_a(b, x, y, r, 0xB8C2D8, 0.16f * vis);   // Erdschein
    float xy[100];
    int n = wx_moon_shape(xy, phase, r, -20.f);
    for (int i = 0; i < n; i++) {
        xy[2 * i] += x;
        xy[2 * i + 1] += y;
    }
    int ends[1] = {n};
    gfx_poly(b, xy, ends, 1, 0xF4F1E4, vis);
}

static void draw_sun_moon(gfx_buf_t *b)
{
    int m = local_minute();
    float night = cur[NIGHT];
    float sun_vis = cur[SUN] * (1.f - night) * (1.f - cur[CLOUD] * 0.75f) * (1.f - cur[FOG] * 0.5f);
    float moon_vis = night * (1.f - cur[CLOUD] * 0.8f) * (1.f - cur[FOG] * 0.6f);
    float sr = wx.valid && wx.srm >= 0 ? wx.srm : 7 * 60, ss = wx.valid && wx.ssm > sr ? wx.ssm : 19 * 60;
    if (sun_vis > 0.01f) {
        float f = m < 0 ? 0.55f : clamp01((m - sr) / (ss - sr));
        draw_sun(b, W * (0.40f + 0.52f * f), H * (0.50f - 0.40f * sinf((float)M_PI * f)), sun_vis);
    }
    if (moon_vis > 0.01f) {
        float len = fmodf(sr + 1440.f - ss, 1440.f);
        float f = m < 0 ? 0.4f : clamp01(fmodf(m - ss + 1440.f, 1440.f) / fmaxf(60.f, len));
        draw_moon(b, W * (0.42f + 0.50f * f), H * (0.42f - 0.30f * sinf((float)M_PI * f)), moon_vis);
    }
}

// ------------------------------------------------------------ Wolken / Nebel
static void draw_clouds(gfx_buf_t *b, float dt)
{
    float cloud = cur[CLOUD];
    if (cloud < 0.01f) return;
    // Tönung: weiß -> grau (Regen/Gewitter) -> dunkel (Nacht), warm in der Dämmerung
    uint32_t mul = gfx_lerp(0xFFFFFF, 0x7F8896, fminf(1.f, cur[DARK]));
    mul = gfx_lerp(mul, 0x353C4B, cur[NIGHT] * 0.9f);
    mul = gfx_lerp(mul, 0xFFC8A8, cur[DUSK] * 0.6f);
    float speed = (7.f + wind_kmh * 0.45f) * wind_dir;
    float k_all = cloud * (N_CLOUDS + 0.5f), max_y = H * 0.42f;
    for (int i = 0; i < N_CLOUDS; i++) {
        float a = clamp01(k_all - i);
        float sc = cS[i] * (1.f + 0.35f * cloud);
        float bw = 360.f * sc, bh = 180.f * sc;
        cX[i] += speed * cV[i] * dt / (W + bw);
        if (cX[i] > 1.f) cX[i] -= 1.f;
        if (cX[i] < 0.f) cX[i] += 1.f;
        if (a <= 0.01f) continue;
        float x = cX[i] * (W + bw) - bw, y = cY[i] * max_y - bh * 0.25f;
        float near = i % 3 == 0 ? 1.f : 0.78f;
        blit(b, &clouds[cB[i]], x, y, bw, bh, mul, a * near * (0.75f + 0.25f * cloud));
    }
    // Bei dichter Bewölkung oben ein geschlossener Schleier, der nach unten ausläuft
    float veil = cloud * cloud * 0.3f;
    if (veil > 0.02f) {
        uint32_t vc = gfx_lerp(0xD9DFE6, 0x5A6270, fminf(1.f, cur[DARK] + cur[NIGHT] * 0.8f));
        uint16_t v = gfx_565(vc);
        for (int y = 0; y < (int)max_y && y < b->h; y++) {
            int a = (int)(veil * (1.f - y / max_y) * 256.f);
            if (a <= 0) continue;
            uint16_t *row = b->px + (size_t)y * b->w;
            for (int x = 0; x < b->w; x++) row[x] = blend_d(row[x], v, a, x, y);
        }
    }
}

static void fill_all(gfx_buf_t *b, uint32_t rgb, float alpha)
{
    int a = (int)(alpha * 256.f);
    if (a <= 0) return;
    uint16_t v = gfx_565(rgb);
    size_t n = (size_t)b->w * b->h;
    for (size_t i = 0; i < n; i++) b->px[i] = gfx_blend(b->px[i], v, a);
}

static void draw_fog(gfx_buf_t *b)
{
    float fog = cur[FOG];
    if (fog < 0.01f) return;
    fill_all(b, gfx_lerp(0xFFFFFF, 0x6A7280, cur[NIGHT]), fog * 0.22f);
    for (int i = 0; i < 5; i++) {
        float y = H * (0.22f + i * 0.17f);
        float bw = W * (1.1f + 0.25f * (i % 2)), bh = 110.f * (1.2f + 0.3f * (i % 3));
        float u = fmodf(t * (9.f + i * 4.f) * (i % 2 == 0 ? 1 : -1) / (W + bw), 1.f);
        float x = fmodf(u + 1.f, 1.f) * (W + bw) - bw;
        float a = fog * (0.28f + 0.08f * i) * (1.f - cur[NIGHT] * 0.4f);
        blit(b, &fog_spr, x, y - bh / 2.f, bw, bh, 0xFFFFFF, a);
        if (x + bw < W) blit(b, &fog_spr, x + bw, y - bh / 2.f, bw, bh, 0xFFFFFF, a);
    }
}

// ------------------------------------------------------------ Niederschlag
static void splash(float x, float y)
{
    spX[sp_next] = x;
    spY[sp_next] = y;
    spT[sp_next] = 0.f;
    sp_next = (sp_next + 1) % N_SPLASH;
}

static void draw_rain(gfx_buf_t *b, float dt)
{
    float rain = cur[RAIN], slant = cur[SLANT], floor_ = H;
    int n = jround(rain * MAX_RAIN);
    float na = 1.f - cur[NIGHT] * 0.35f;
    float a_far = (0.22f + 0.12f * rain) * na, a_near = (0.38f + 0.2f * rain) * na;
    float span = W + H * fabsf(slant), off = slant > 0 ? H * slant : 0.f;
    for (int i = 0; i < MAX_RAIN; i++) {
        float z = rZ[i];
        float v = (720.f + 720.f * z) * (0.8f + 0.25f * rain);
        float len = (9.f + 24.f * z) * (0.55f + 0.45f * fminf(1.f, rain * 1.4f));
        float x = rX[i] * span - off, y = rY[i] * H;
        y += v * dt;
        x += v * dt * slant;
        float hit_y = floor_ * rF[i];
        if (y - len > hit_y || i >= n) {
            if (y > hit_y && i < n && z > 0.55f && dt > 0.f) splash(x - (y - hit_y) * slant, hit_y);
            y = -len - rndf() * H * 0.4f;   // neu oben einsetzen
            x = rndf() * span - off;
        }
        rX[i] = (x + off) / span;
        rY[i] = y / H;
        if (i >= n) continue;
        bool nr = z >= 0.55f;
        gfx_line(b, x, y, x - len * slant, y - len, nr ? 1.7f : 1.f, nr ? 0xDCE7F3 : 0xC4D4E6, nr ? a_near : a_far);
    }
    for (int i = 0; i < N_SPLASH; i++) {   // Spritzer: flache Ringe
        if (spT[i] > 0.32f) continue;
        spT[i] += dt;
        float u = fminf(1.f, spT[i] / 0.32f), rw = 2.f + 9.f * u;
        float a = (1.f - u) * 0.5f * (1.f - cur[NIGHT] * 0.3f);
        float px = spX[i] + rw, py = spY[i];
        for (int s = 1; s <= 12; s++) {
            float ang = s * (float)M_PI / 6.f;
            float qx = spX[i] + cosf(ang) * rw, qy = spY[i] + sinf(ang) * rw * 0.28f;
            gfx_line(b, px, py, qx, qy, 1.2f, 0xDCE7F3, a);
            px = qx;
            py = qy;
        }
    }
}

static void draw_hail(gfx_buf_t *b, float dt)
{
    int n = jround(cur[HAIL] * MAX_HAIL);
    float slant = cur[SLANT];
    for (int i = 0; i < n; i++) {
        float y = hY[i] * H + 1100.f * hV[i] * dt;
        if (y > H) {
            y = -rndf() * H * 0.3f;
            hX[i] = rndf();
        }
        hY[i] = y / H;
        gfx_dot_a(b, hX[i] * W + y * slant * 0.6f, y, 2.2f + hV[i], 0xF4F8FF, 0.85f);
    }
}

static void draw_snow(gfx_buf_t *b, float dt)
{
    int n = jround(cur[SNOW] * MAX_SNOW);
    float drift = cur[SLANT] * 60.f, na = 1.f - cur[NIGHT] * 0.25f;
    for (int i = 0; i < n; i++) {
        float r = sR[i], v = 26.f + 22.f * r;
        float y = sY[i] * H + v * dt;
        float x = sX[i] * W + (sinf(t * 0.9f + sP[i]) * 16.f * (r / 3.f) + drift) * dt;
        if (y > H + 6.f) {
            y = -6.f - rndf() * 30.f;
            x = rndf() * W;
        }
        if (x < -8.f) x += W + 16.f;
        if (x > W + 8.f) x -= W + 16.f;
        sY[i] = y / H;
        sX[i] = x / W;
        float sway = sinf(t * 1.3f + sP[i] * 2.f) * 3.f;
        float rad = r < 2.f ? 1.5f : (r < 3.f ? 2.5f : 3.75f), a = r < 2.f ? 0.6f : (r < 3.f ? 0.8f : 0.92f);
        gfx_dot_a(b, x + sway, y, rad, 0xFFFFFF, a * na);
    }
}

// ------------------------------------------------------------ Gewitter
static void add_bolt(float x0, float y0, float x1, float y1)
{
    float *o = bolt + boltN * 4;
    o[0] = x0;
    o[1] = y0;
    o[2] = x1;
    o[3] = y1;
    boltN++;
}

static void make_bolt(void)
{
    boltN = 0;
    float x = W * (0.3f + rndf() * 0.6f), y = -5.f, end = H * (0.5f + rndf() * 0.25f);
    int branch_at = 4 + (int)(rnd32() % 4), seg = 0;
    float bx = 0.f, by = 0.f;
    while (y < end && boltN < 48) {
        float nx = x + (rndf() - 0.5f) * 38.f, ny = y + 18.f + rndf() * 22.f;
        add_bolt(x, y, nx, ny);
        if (seg++ == branch_at) {
            bx = nx;
            by = ny;
        }
        x = nx;
        y = ny;
    }
    if (by > 0.f) {
        float dir = (rnd32() & 1) ? 1.f : -1.f;
        for (int i = 0; i < 5 && boltN < 63; i++) {
            float nx = bx + dir * (12.f + rndf() * 20.f), ny = by + 14.f + rndf() * 16.f;
            add_bolt(bx, by, nx, ny);
            bx = nx;
            by = ny;
        }
    }
}

static void draw_storm(gfx_buf_t *b, float dt)
{
    float storm = cur[STORM];
    if (storm < 0.3f && boltT > 1.f) return;
    bolt_next -= dt;
    if (bolt_next <= 0.f && storm > 0.5f) {
        bolt_next = 3.5f + rndf() * 7.f;
        make_bolt();
        boltT = 0.f;
    }
    if (boltT > 1.f) return;
    boltT += dt;
    float u = boltT;
    // Doppelblitz: hell – kurz dunkel – hell – ausklingen
    float flash = u < 0.07f ? 1.f : u < 0.13f ? 0.2f : u < 0.22f ? 0.8f : fmaxf(0.f, 0.8f * (1.f - (u - 0.22f) / 0.6f));
    fill_all(b, 0xE6ECFF, flash * 0.42f * storm);
    if (u < 0.45f && boltN > 0) {
        float a = u < 0.13f ? 1.f : u < 0.22f ? 0.7f : (1.f - (u - 0.22f) / 0.23f);
        for (int i = 0; i < boltN; i++) gfx_line(b, bolt[i * 4], bolt[i * 4 + 1], bolt[i * 4 + 2], bolt[i * 4 + 3], 9.f, 0xB9C8FF, 0.3f * a);
        for (int i = 0; i < boltN; i++) gfx_line(b, bolt[i * 4], bolt[i * 4 + 1], bolt[i * 4 + 2], bolt[i * 4 + 3], 2.4f, 0xFFFFFF, a);
    }
}

// ------------------------------------------------------------ Vordergrund
/** Text mit leichtem Schatten (lesbar vor hellem Himmel). */
static float stext(gfx_buf_t *b, float x, float y, const char *s, float size, uint32_t col, float alpha, gfx_align_t al)
{
    gfx_text(b, x, y + 1.5f, s, size, false, 0x000000, 0.35f * alpha, al);
    return gfx_text(b, x, y, s, size, false, col, alpha, al);
}

static void fit(char *out, size_t cap, const char *s, float size, float maxw)
{
    gfx_text_fit(out, cap, "", s, size, false, maxw);
}

static uint32_t temp_color(float c)
{
    // -10 tiefblau, 0 cyan, 10 grün, 20 gelb, 28 orange, 35 rot
    static const float at[6] = {-10.f, 0.f, 10.f, 20.f, 28.f, 35.f};
    static const uint32_t col[6] = {0x5B8CFF, 0x4FD6F0, 0x7BE07A, 0xF5D84A, 0xFF9A3C, 0xFF5A4E};
    if (c <= at[0]) return col[0];
    for (int i = 1; i < 6; i++)
        if (c <= at[i]) return gfx_lerp(col[i - 1], col[i], (c - at[i - 1]) / (at[i] - at[i - 1]));
    return col[5];
}

// Karten (quer): Stunden oben rechts, 7 Tage unten rechts, Sonne unten links
static const float CARD1[4] = {348.f, 22.f, -14.f, 214.f}, CARD2[4] = {348.f, 226.f, -14.f, -26.f},
                   CARD3[4] = {14.f, 252.f, 334.f, -26.f};

static void card_rect(const float *c, float *r)
{
    r[0] = c[0];
    r[1] = c[1];
    r[2] = c[2] < 0 ? W + c[2] : c[2];
    r[3] = c[3] < 0 ? H + c[3] : c[3];
}

static float bar_x0(const float *r) { return r[0] + (r[2] - r[0]) * 0.46f; }
static float bar_x1(const float *r) { return r[2] - 58.f; }

static void build_caches(void)
{
    float r[4];
    card_rect(CARD1, r);
    hour_cols = wx.nh < 8 ? wx.nh : 8;
    if (hour_cols > 0) {
        float tmin = 999.f, tmax = -999.f;
        for (int i = 0; i < hour_cols; i++) {
            if (isnan(wx.h_temp[i])) continue;
            tmin = fminf(tmin, wx.h_temp[i]);
            tmax = fmaxf(tmax, wx.h_temp[i]);
        }
        if (tmax < tmin) {
            tmin = 0.f;
            tmax = 1.f;
        }
        float span = fmaxf(3.f, tmax - tmin), col_w = (r[2] - r[0] - 20.f) / hour_cols, top = r[1] + 108.f, h = 36.f;
        for (int i = 0; i < hour_cols; i++) {
            float tv = isnan(wx.h_temp[i]) ? tmin : wx.h_temp[i];
            hour_px[i] = r[0] + 10.f + col_w * (i + 0.5f);
            hour_py[i] = top + h - (tv - tmin) / span * h - (span - (tmax - tmin)) / span * h * 0.5f;
        }
    }
    week_min = 999.f;
    week_max = -999.f;
    for (int i = 0; i < wx.nd; i++) {
        if (!isnan(wx.d_min[i])) week_min = fminf(week_min, wx.d_min[i]);
        if (!isnan(wx.d_max[i])) week_max = fmaxf(week_max, wx.d_max[i]);
    }
    if (week_max < week_min) {
        week_min = 0.f;
        week_max = 10.f;
    }
    if (week_max - week_min < 4.f) {
        float m = (week_max + week_min) / 2.f;
        week_min = m - 2.f;
        week_max = m + 2.f;
    }
    for (int i = 0; i < 6; i++) range_cols[i] = temp_color(week_min + (week_max - week_min) * i / 5.f);
}

/** Farbe des Wochenverlaufs an Stelle u (0..1), wie der LinearGradient der App. */
static uint32_t range_at(float u)
{
    u = clamp01(u) * 5.f;
    int k = (int)u;
    if (k >= 5) return range_cols[5];
    return gfx_lerp(range_cols[k], range_cols[k + 1], u - k);
}

static void draw_card(gfx_buf_t *b, const float *r)
{
    gfx_round_rect(b, r[0], r[1], r[2], r[3], 18.f, 0x050A14, 0.26f + 0.08f * (1.f - cur[NIGHT]));
    // feiner Rand: gerade Kanten und Viertelbögen
    const float a = 0.13f, rr = 18.f;
    gfx_rect(b, r[0] + rr, r[1], r[2] - rr, r[1] + 1.f, 0xFFFFFF, a);
    gfx_rect(b, r[0] + rr, r[3] - 1.f, r[2] - rr, r[3], 0xFFFFFF, a);
    gfx_rect(b, r[0], r[1] + rr, r[0] + 1.f, r[3] - rr, 0xFFFFFF, a);
    gfx_rect(b, r[2] - 1.f, r[1] + rr, r[2], r[3] - rr, 0xFFFFFF, a);
    const float cx[4] = {r[0] + rr, r[2] - rr, r[2] - rr, r[0] + rr}, cy[4] = {r[1] + rr, r[1] + rr, r[3] - rr, r[3] - rr};
    for (int q = 0; q < 4; q++) {
        float a0 = (float)M_PI * (1.f + q * 0.5f);
        float px = cx[q] + cosf(a0) * (rr - 0.5f), py = cy[q] + sinf(a0) * (rr - 0.5f);
        for (int s = 1; s <= 6; s++) {
            float an = a0 + (float)M_PI / 2.f * s / 6.f;
            float qx = cx[q] + cosf(an) * (rr - 0.5f), qy = cy[q] + sinf(an) * (rr - 0.5f);
            gfx_line(b, px, py, qx, qy, 1.f, 0xFFFFFF, a);
            px = qx;
            py = qy;
        }
    }
}

static void draw_scrim(gfx_buf_t *b)
{
    float bright = gfx_luma(sky_cols[1]);
    float cloud_light = cur[CLOUD] * (1.f - fminf(1.f, cur[DARK])) * (1.f - cur[NIGHT]);
    float a = clamp01((bright - 0.35f) * 1.4f + cloud_light * 0.5f + cur[FOG] * 0.4f) * 0.55f;
    if (a < 0.02f) return;
    radial(b, 110.f, 130.f, 380.f * 0.75f, 250.f * 0.75f, &scrim, a);
}

static void draw_header(gfx_buf_t *b)
{
    float x = 26.f, y0 = 50.f, maxw = 300.f;
    char buf[96];
    gfx_dot_a(b, x + 6.f, y0 - 9.f, 6.f, C_TEXT, 1.f);   // Ortsmarke
    gfx_line(b, x + 6.f, y0 - 4.f, x + 6.f, y0 + 2.f, 3.f, C_TEXT, 1.f);
    gfx_dot_a(b, x + 6.f, y0 - 9.f, 2.3f, 0x4A6A8A, 1.f);
    fit(buf, sizeof(buf), wx.place, 21.f, maxw);
    stext(b, x + 20.f, y0, buf, 21.f, C_TEXT, 1.f, GFX_LEFT);

    sb_t s;
    sb_init(&s, buf, sizeof(buf));
    if (isnan(wx.t)) sb_str(&s, "–");
    else {
        sb_int(&s, jround(wx.t));
        sb_str(&s, "°");
    }
    float ty = 156.f;
    gfx_text(b, x - 4.f, ty + 2.f, buf, 104.f, false, 0x000000, 0.3f, GFX_LEFT);
    gfx_text(b, x - 4.f, ty, buf, 104.f, false, C_TEXT, 1.f, GFX_LEFT);

    fit(buf, sizeof(buf), wx.text, 22.f, maxw);
    stext(b, x, ty + 36.f, buf, 22.f, C_TEXT, 1.f, GFX_LEFT);
    char line[96];
    sb_init(&s, line, sizeof(line));
    if (!isnan(wx.hi)) {
        sb_str(&s, "Max ");
        sb_int(&s, jround(wx.hi));
        sb_str(&s, "°   ");
    }
    if (!isnan(wx.lo)) {
        sb_str(&s, "Min ");
        sb_int(&s, jround(wx.lo));
        sb_str(&s, "°   ");
    }
    if (!isnan(wx.feel)) {
        sb_str(&s, "gefühlt ");
        sb_int(&s, jround(wx.feel));
        sb_str(&s, "°");
    }
    while (s.n > 0 && line[s.n - 1] == ' ') line[--s.n] = 0;
    fit(buf, sizeof(buf), line, 15.f, maxw);
    stext(b, x, ty + 64.f, buf, 15.f, 0xFFFFFF, 0.9f, GFX_LEFT);

    // Stand der Daten
    int64_t now = server_ms > 0 ? server_ms + (now_ms_ - clock_at) : 0;
    long age = wx.at > 0 && now > 0 ? (long)((now - wx.at > 0 ? now - wx.at : 0) / 60000) : -1;
    sb_init(&s, line, sizeof(line));
    if (!connected) sb_str(&s, "offline · letzter Stand");
    else if (age < 0) sb_str(&s, "");
    else if (age < 2) sb_str(&s, "gerade aktualisiert");
    else if (age < 120) {
        sb_str(&s, "vor ");
        sb_int(&s, age);
        sb_str(&s, " min aktualisiert");
    } else {
        sb_str(&s, "Daten ");
        sb_int(&s, age / 60);
        sb_str(&s, " h alt");
    }
    bool warn = age > 120 || !connected;
    stext(b, x, ty + 86.f, line, 12.5f, warn ? 0xFFD08A : 0xFFFFFF, warn ? 1.f : 0.7f, GFX_LEFT);
}

static void temp_str(char *buf, int cap, float v, bool unit_space)
{
    sb_t s;
    sb_init(&s, buf, cap);
    if (isnan(v)) {
        sb_str(&s, "–");
        return;
    }
    sb_int(&s, jround(v));
    sb_str(&s, unit_space ? " °" : "°");
}

static void draw_hourly(gfx_buf_t *b, const float *r)
{
    gfx_text(b, r[0] + 16.f, r[1] + 22.f, "STÜNDLICH", 12.f, false, 0xFFFFFF, 0.7f, GFX_LEFT);
    if (hour_cols == 0) return;
    for (int i = 1; i < hour_cols; i++) {   // Kurve (kubisch wie Path.cubicTo, als Strichzug)
        float mx = (hour_px[i - 1] + hour_px[i]) / 2.f;
        float px = hour_px[i - 1], py = hour_py[i - 1];
        for (int s = 1; s <= 10; s++) {
            float tt = s / 10.f, u = 1.f - tt;
            float qx = u * u * u * hour_px[i - 1] + 3 * u * u * tt * mx + 3 * u * tt * tt * mx + tt * tt * tt * hour_px[i];
            float qy = u * u * u * hour_py[i - 1] + 3 * u * u * tt * hour_py[i - 1] + 3 * u * tt * tt * hour_py[i]
                       + tt * tt * tt * hour_py[i];
            gfx_line(b, px, py, qx, qy, 2.f, 0xFFFFFF, 0.8f);
            px = qx;
            py = qy;
        }
    }
    char buf[24];
    for (int i = 0; i < hour_cols; i++) {
        float cx = hour_px[i];
        sb_t s;
        sb_init(&s, buf, sizeof(buf));
        sb_str(&s, wx.h_label[i]);
        if (i > 0) sb_str(&s, " Uhr");
        gfx_text(b, cx, r[1] + 46.f, buf, 13.f, false, i == 0 ? C_TEXT : 0xFFFFFF, i == 0 ? 1.f : 0.85f, GFX_CENTER);
        wx_icon(b, cx, r[1] + 76.f, 13.f, wx.h_code[i], wx.h_day[i], 1.f);
        gfx_dot_a(b, cx, hour_py[i], 3.2f, C_TEXT, 1.f);
        temp_str(buf, sizeof(buf), wx.h_temp[i], false);
        gfx_text(b, cx + 3.f, hour_py[i] - 9.f, buf, 15.f, false, C_TEXT, 1.f, GFX_CENTER);
        if (wx.h_pop[i] >= 20) {
            sb_init(&s, buf, sizeof(buf));
            sb_int(&s, wx.h_pop[i]);
            sb_str(&s, " %");
            gfx_text(b, cx, r[3] - 14.f, buf, 12.f, false, 0x8FD0FF, 1.f, GFX_CENTER);
        }
    }
}

static void draw_daily(gfx_buf_t *b, const float *r)
{
    int n = wx.nd < 7 ? wx.nd : 7;
    if (n == 0) return;
    gfx_text(b, r[0] + 16.f, r[1] + 22.f, "7 TAGE", 12.f, false, 0xFFFFFF, 0.7f, GFX_LEFT);
    float top = r[1] + 30.f, row_h = (r[3] - 8.f - top) / n, bx0 = bar_x0(r), bx1 = bar_x1(r);
    char buf[24];
    for (int i = 0; i < n; i++) {
        float cy = top + row_h * (i + 0.5f);
        if (i > 0) gfx_rect(b, r[0] + 16.f, top + row_h * i - 0.5f, r[2] - 16.f, top + row_h * i + 0.5f, 0xFFFFFF, 0.1f);
        gfx_text(b, r[0] + 16.f, cy + 5.5f, wx.d_label[i], 15.f, i == 0, C_TEXT, 1.f, GFX_LEFT);
        float ix = r[0] + 98.f;
        wx_icon(b, ix, cy, 11.f, wx.d_code[i], true, 1.f);
        if (wx.d_pop[i] >= 20) {
            sb_t s;
            sb_init(&s, buf, sizeof(buf));
            sb_int(&s, wx.d_pop[i]);
            sb_str(&s, " %");
            gfx_text(b, ix + 20.f, cy + 4.5f, buf, 12.f, false, 0x8FD0FF, 1.f, GFX_LEFT);
        }
        float lo = wx.d_min[i], hi = wx.d_max[i];
        temp_str(buf, sizeof(buf), lo, false);
        gfx_text(b, bx0 - 10.f, cy + 5.5f, buf, 15.f, false, 0xFFFFFF, 0.7f, GFX_RIGHT);
        temp_str(buf, sizeof(buf), hi, false);
        gfx_text(b, r[2] - 16.f, cy + 5.5f, buf, 15.f, false, C_TEXT, 1.f, GFX_RIGHT);
        gfx_line(b, bx0, cy, bx1, cy, 5.f, 0xFFFFFF, 0.15f);   // Spur
        if (!isnan(lo) && !isnan(hi)) {   // Spanne des Tages im Farbverlauf der Woche
            float span = week_max - week_min;
            float x0 = bx0 + (lo - week_min) / span * (bx1 - bx0);
            float x1 = fmaxf(x0 + 0.5f, bx0 + (hi - week_min) / span * (bx1 - bx0));
            gfx_dot_a(b, x0, cy, 2.5f, range_at((x0 - bx0) / (bx1 - bx0)), 1.f);
            gfx_dot_a(b, x1, cy, 2.5f, range_at((x1 - bx0) / (bx1 - bx0)), 1.f);
            for (float x = x0; x < x1; x += 1.f)
                gfx_rect(b, x, cy - 2.5f, fminf(x + 1.f, x1), cy + 2.5f, range_at((x + 0.5f - bx0) / (bx1 - bx0)), 1.f);
            if (i == 0 && !isnan(wx.t)) {   // heute: aktuelle Temperatur als Punkt
                float xc = bx0 + clamp01((wx.t - week_min) / span) * (bx1 - bx0);
                gfx_dot_a(b, xc, cy, 5.f, 0x1B2433, 1.f);
                gfx_dot_a(b, xc, cy, 3.3f, C_TEXT, 1.f);
            }
        }
    }
}

static void cell(gfx_buf_t *b, float x, float y, float w, const char *key, const char *val)
{
    char buf[48];
    gfx_text(b, x, y, key, 11.f, false, 0xFFFFFF, 0.6f, GFX_LEFT);
    fit(buf, sizeof(buf), val, 16.f, w - 6.f);
    gfx_text(b, x, y + 22.f, buf, 16.f, false, C_TEXT, 1.f, GFX_LEFT);
}

static void draw_sun_card(gfx_buf_t *b, const float *r)
{
    gfx_text(b, r[0] + 16.f, r[1] + 22.f, "SONNE", 12.f, false, 0xFFFFFF, 0.7f, GFX_LEFT);
    float cx = (r[0] + r[2]) / 2.f, base = r[1] + 98.f, rx = (r[2] - r[0]) * 0.36f, ry = 56.f;
    int m = local_minute();
    float f = -1.f;
    if (wx.srm >= 0 && wx.ssm > wx.srm && m >= 0) f = (m - wx.srm) / (float)(wx.ssm - wx.srm);
    gfx_rect(b, r[0] + 16.f, base - 0.5f, r[2] - 16.f, base + 0.5f, 0xFFFFFF, 0.2f);   // Horizont
    for (int i = 0; i < 25; i++) {
        float u = i / 24.f, a = (float)M_PI * (1 - u);
        bool passed = f >= 0.f && f <= 1.f && u <= f;
        gfx_dot_a(b, cx + cosf(a) * rx, base - sinf(a) * ry, passed ? 2.4f : 2.f, passed ? 0xFFD36B : 0xFFFFFF,
                  passed ? 1.f : 0.25f);
    }
    if (f >= 0.f && f <= 1.f) {
        float a = (float)M_PI * (1 - f), x = cx + cosf(a) * rx, y = base - sinf(a) * ry;
        gfx_dot_a(b, x, y, 11.f, 0xFFD36B, 0.33f);
        gfx_dot_a(b, x, y, 6.5f, 0xFFE08A, 1.f);
    } else {
        wx_moon_icon(b, cx, base - ry * 0.45f, 13.f, 0.9f);
    }
    gfx_text(b, r[0] + 16.f, base + 20.f, "Aufgang", 12.f, false, 0xFFFFFF, 0.7f, GFX_LEFT);
    gfx_text(b, r[2] - 16.f, base + 20.f, "Untergang", 12.f, false, 0xFFFFFF, 0.7f, GFX_RIGHT);
    gfx_text(b, r[0] + 16.f, base + 40.f, wx.sr[0] ? wx.sr : "–", 16.f, false, C_TEXT, 1.f, GFX_LEFT);
    gfx_text(b, r[2] - 16.f, base + 40.f, wx.ss[0] ? wx.ss : "–", 16.f, false, C_TEXT, 1.f, GFX_RIGHT);

    float y = r[3] - 40.f, cw = (r[2] - r[0] - 32.f) / 3.f;
    gfx_rect(b, r[0] + 16.f, y - 22.5f, r[2] - 16.f, y - 21.5f, 0xFFFFFF, 0.1f);
    char buf[32];
    sb_t s;
    sb_init(&s, buf, sizeof(buf));
    if (isnan(wx.wind)) sb_str(&s, "–");
    else {
        sb_int(&s, jround(wx.wind));
        sb_str(&s, " km/h");
        if (wx.wdir[0]) {
            sb_str(&s, " ");
            sb_str(&s, wx.wdir);
        }
    }
    cell(b, r[0] + 16.f, y, cw, "WIND", buf);
    sb_init(&s, buf, sizeof(buf));
    if (wx.hum >= 0) {
        sb_int(&s, wx.hum);
        sb_str(&s, " %");
    } else sb_str(&s, "–");
    cell(b, r[0] + 16.f + cw, y, cw, "FEUCHTE", buf);
    sb_init(&s, buf, sizeof(buf));
    if (isnan(wx.uv)) sb_str(&s, "–");
    else sb_int(&s, jround(wx.uv));
    cell(b, r[0] + 16.f + 2 * cw, y, cw, "UV-INDEX", buf);
}

static void draw_foreground(gfx_buf_t *b)
{
    if (!wx.valid) {
        stext(b, W / 2.f, H / 2.f - 4.f, connected ? "Wetter wird geladen …" : "Wetter kommt vom PC", 24.f, C_TEXT, 1.f,
              GFX_CENTER);
        stext(b, W / 2.f, H / 2.f + 24.f,
              connected ? "Ort im Browser einstellbar: localhost:8080" : "Bridge starten, dann geht's los", 15.f, 0xFFFFFF,
              0.87f, GFX_CENTER);
        return;
    }
    if (built_serial != wx.serial) {
        built_serial = wx.serial;
        build_caches();
    }
    float c1[4], c2[4], c3[4];
    card_rect(CARD1, c1);
    card_rect(CARD2, c2);
    card_rect(CARD3, c3);
    draw_scrim(b);
    draw_header(b);
    draw_card(b, c1);
    draw_hourly(b, c1);
    draw_card(b, c2);
    draw_daily(b, c2);
    draw_card(b, c3);
    draw_sun_card(b, c3);
}

// ------------------------------------------------------------ Ablauf
void weather_draw(gfx_buf_t *b, float dt_real, bool conn, int64_t now_ms)
{
    connected = conn;
    now_ms_ = now_ms;
    float dt = !has_cfg || cfg.weather_anim ? dt_real : 0.f;
    t += dt;
    if (t > 100000.f) t -= 100000.f;
    targets();
    float k = snapped ? fminf(1.f, dt_real * 0.6f) : 1.f;   // ~3 s Überblendung
    snapped = true;
    for (int i = 0; i < N_P; i++) cur[i] += (tgt[i] - cur[i]) * k;

    draw_sky(b);
    draw_stars(b, dt);
    draw_sun_moon(b);
    draw_clouds(b, dt);
    draw_fog(b);
    draw_rain(b, dt);
    draw_hail(b, dt);
    draw_snow(b, dt);
    draw_storm(b, dt);
    draw_foreground(b);
}
