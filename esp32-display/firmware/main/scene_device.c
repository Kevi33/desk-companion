// Wisch-Seite „Dieses Display“: gleiche Kacheln wie PhoneScene.java (3 × 2 im Querformat).
#include "scene_device.h"
#include <math.h>
#include <string.h>
#include "fmt.h"
#include "gfx_text.h"

#define RING_DOTS 40
#define C_TEXT 0xF4F2EC
#define C_DIM 0x9B9890
#define C_FAINT 0x5F5D58
#define C_CARD 0x101010
#define C_TRACK 0x242424
#define C_WARN 0xE0A03A
#define C_BAD 0xD4483B

static const float M = 14.f, GAP = 10.f, TOP = 64.f, BOTTOM = 30.f;

/** Weich gleitender Wert (wie Smooth.java mit 500 ms). */
typedef struct {
    float v, to;
    bool valid, init;
} sm_t;

static struct {
    float W, H, t;
    dc_config_t cfg;
    bool has_cfg;
    device_vals_t v;
    bool has_v;
    sm_t load, psram, ram, bright;
    float rc[RING_DOTS], rs[RING_DOTS];
} D = {.W = 800.f, .H = 480.f};

static void sm_set(sm_t *s, float to)
{
    s->valid = !isnan(to);
    if (!s->valid) return;
    s->to = to;
    if (!s->init) s->v = to;
    s->init = true;
}

static void sm_step(sm_t *s, float dt)
{
    if (s->valid) s->v += (s->to - s->v) * fminf(1.f, dt * 6.f);
}

void device_init(int w, int h)
{
    D.W = (float)w;
    D.H = (float)h;
    for (int i = 0; i < RING_DOTS; i++) {
        float a = -(float)M_PI / 2.f + i * 2.f * (float)M_PI / RING_DOTS;
        D.rc[i] = cosf(a);
        D.rs[i] = sinf(a);
    }
}

void device_set_config(const dc_config_t *c)
{
    D.cfg = *c;
    D.has_cfg = true;
}

void device_set(const device_vals_t *v)
{
    D.v = *v;
    D.has_v = true;
    sm_set(&D.load, v->load);
    sm_set(&D.psram, v->psram);
    sm_set(&D.ram, v->ram);
    sm_set(&D.bright, v->bright);
}

/** i-te gut sichtbare Palettenfarbe (wie PhoneScene.color). */
static uint32_t color(int i)
{
    static const uint32_t fallback[3] = {0xE8743B, 0x5A8FD8, 0x7FA35B};
    if (!D.has_cfg || D.cfg.ndots <= 0) return fallback[i % 3];
    int n = D.cfg.ndots, found = 0;
    for (int k = 0; k < n * 2; k++) {
        uint32_t col = D.cfg.dots[k % n];
        if (gfx_luma(col) > 0.22f || k >= n) {
            if (found == i) return col;
            found++;
        }
    }
    return D.cfg.dots[i % n];
}

static void card(gfx_buf_t *b, float x, float y, float w, float h)
{
    gfx_round_rect(b, x, y, x + w, y + h, 14.f, C_CARD, 1.f);
}

static void ring_tile(gfx_buf_t *b, float x, float y, float w, float h, const char *label, const char *sub,
                      const sm_t *val, uint32_t col)
{
    card(b, x, y, w, h);
    gfx_text(b, x + 14.f, y + 25.f, label, 14.f, false, C_DIM, 1.f, GFX_LEFT);
    gfx_text(b, x + w - 14.f, y + 25.f, sub, 12.f, false, C_FAINT, 1.f, GFX_RIGHT);
    float cx = x + w / 2.f, cy = y + 18.f + (h - 18.f) / 2.f;
    float rr = fmaxf(20.f, fminf(w, h - 40.f) / 2.f - 6.f);
    bool has = val->valid;
    float v = has ? fmaxf(0.f, fminf(100.f, val->v)) : 0.f;
    float lit = v / 100.f * RING_DOTS;
    int full = (int)lit;
    float frac = lit - full, dot_r = fmaxf(2.f, rr * 0.075f);
    for (int i = 0; i < RING_DOTS; i++) {
        uint32_t dc = i < full ? col : (i == full && has ? gfx_lerp(C_TRACK, col, frac) : C_TRACK);
        gfx_dot_a(b, cx + D.rc[i] * rr, cy + D.rs[i] * rr, dot_r, dc, 1.f);
    }
    float size = fmaxf(22.f, rr * 0.62f);
    char s[12];
    sb_t sb;
    sb_init(&sb, s, sizeof(s));
    if (has) sb_int(&sb, fmt_round(v));
    else sb_str(&sb, "\xE2\x80\x93");
    float vx = cx - (has ? size * 0.16f : 0.f), vy = cy + size * 0.36f;
    float tw = gfx_text(b, vx, vy, s, size, true, has ? C_TEXT : C_FAINT, 1.f, GFX_CENTER);
    if (has) gfx_text(b, vx + tw / 2.f + 2.f, vy, "%", size * 0.42f, false, C_DIM, 1.f, GFX_LEFT);
}

static void temp_tile(gfx_buf_t *b, float x, float y, float w, float h)
{
    card(b, x, y, w, h);
    gfx_text(b, x + 14.f, y + 25.f, "TEMPERATUR", 14.f, false, C_DIM, 1.f, GFX_LEFT);
    float t = D.v.temp, size = fminf(54.f, fminf(w * 0.24f, h * 0.3f));
    uint32_t col = isnan(t) ? C_FAINT : t >= 80.f ? C_BAD : t >= 65.f ? C_WARN : C_TEXT;
    char s[24];
    sb_t sb;
    sb_init(&sb, s, sizeof(s));
    if (isnan(t)) sb_str(&sb, "\xE2\x80\x93");
    else sb_d1(&sb, t);
    float cy = y + h / 2.f + size * 0.3f;
    // Zahl fett (Ziffern-Atlas), Einheit in normaler Schrift daneben – zusammen mittig
    float nw = gfx_text_width(s, size, true), uw = isnan(t) ? 0.f : gfx_text_width(" °C", 23.f, false);
    float x0 = x + (w - nw - uw) / 2.f;
    gfx_text(b, x0, cy, s, size, true, col, 1.f, GFX_LEFT);
    if (!isnan(t)) gfx_text(b, x0 + nw, cy, " °C", 23.f, false, C_DIM, 1.f, GFX_LEFT);
    gfx_text(b, x + w / 2.f, fminf(y + h - 16.f, cy + 30.f), D.v.temp_sub, 13.f, false, C_FAINT, 1.f, GFX_CENTER);
}

static void info_tile(gfx_buf_t *b, float x, float y, float w, float h)
{
    static const char *keys[4] = {"Laufzeit", "Verbindung", "Firmware", "System"};
    card(b, x, y, w, h);
    gfx_text(b, x + 14.f, y + 25.f, "SYSTEM", 14.f, false, C_DIM, 1.f, GFX_LEFT);
    float row_h = fminf(34.f, (h - 44.f) / 4.f), yy = y + 44.f + row_h * 0.5f;
    float vs = fminf(15.f, w * 0.06f);
    char fit[64];
    for (int i = 0; i < 4; i++) {
        float kw = gfx_text(b, x + 14.f, yy, keys[i], 12.f, false, C_FAINT, 1.f, GFX_LEFT);
        gfx_text_fit(fit, sizeof(fit), "", D.v.info[i], vs, false, w - 28.f - kw - 10.f);
        gfx_text(b, x + w - 14.f, yy, fit, vs, false, C_TEXT, 1.f, GFX_RIGHT);
        yy += row_h;
    }
}

void device_draw(gfx_buf_t *b, float dt)
{
    D.t += dt;
    sm_step(&D.load, dt);
    sm_step(&D.psram, dt);
    sm_step(&D.ram, dt);
    sm_step(&D.bright, dt);
    gfx_text(b, M + 8.f, 44.f, "Dieses Display", 24.f, false, C_TEXT, 1.f, GFX_LEFT);
    gfx_text(b, D.W - M - 4.f, 42.f, "CrowPanel 5\" · ESP32-P4", 15.f, false, C_DIM, 1.f, GFX_RIGHT);
    float w = D.W - 2 * M, h = D.H - TOP - BOTTOM;
    float tw = (w - GAP * 2) / 3.f, th = (h - GAP) / 2.f;
    for (int i = 0; i < 6; i++) {
        float x = M + (i % 3) * (tw + GAP), y = TOP + (i / 3) * (th + GAP);
        switch (i) {
            case 0: ring_tile(b, x, y, tw, th, "RENDER", D.v.load_sub, &D.load, color(0)); break;
            case 1: ring_tile(b, x, y, tw, th, "PSRAM", D.v.psram_sub, &D.psram, color(1)); break;
            case 2: ring_tile(b, x, y, tw, th, "RAM", D.v.ram_sub, &D.ram, color(2)); break;
            case 3: ring_tile(b, x, y, tw, th, "HELLIGKEIT", D.v.bright_sub, &D.bright, 0xF2C14E); break;
            case 4: temp_tile(b, x, y, tw, th); break;
            default: info_tile(b, x, y, tw, th); break;
        }
    }
}
