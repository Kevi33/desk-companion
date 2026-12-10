// Titel-/Bildauswahl: gleiche Anordnung wie PickScene.java (Querformat).
#include "scene_pick.h"
#include <math.h>
#include <string.h>
#include "fmt.h"
#include "gfx_text.h"

#define C_TEXT 0xF4F2EC
#define C_DIM 0x9B9890
#define C_CARD 0x101010
#define C_TRACK 0x242424
#define C_CLAUDE 0xD97757

static const float M = 22.f;

typedef struct {
    float x0, y0, x1, y1;
} rect_t;

static struct {
    float W, H, t;
    pick_send_fn send;
    dc_config_t cfg;
    dc_suggest_t sg;
    char sg_id[24];
    bool was_busy;
    int sel_title, sel_icon;   // sel_title: 0..n-1 Vorschlag, n = Name behalten; sel_icon: -1 Welle
    rect_t title_r[SG_TITLES + 1], icon_r[SG_ICONS + 1], skip_r, ok_r;
    int pressed;               // 0..: Titel, 100..: Bild, 200 Überspringen, 201 Übernehmen
} P = {.W = 800.f, .H = 480.f, .pressed = -1};

static bool in(const rect_t *r, float x, float y) { return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1; }

void pick_init(int w, int h, pick_send_fn send)
{
    P.W = (float)w;
    P.H = (float)h;
    P.send = send;
}

void pick_set_config(const dc_config_t *c) { P.cfg = *c; }

bool pick_active(void) { return P.sg.valid; }

void pick_set(const dc_suggest_t *s)
{
    bool was_busy = P.sg.valid && !P.sg.ready;
    P.sg = *s;
    if (!s->valid) {
        P.sg_id[0] = 0;
        return;
    }
    if (strcmp(s->id, P.sg_id) != 0 || (was_busy && s->ready)) {
        memcpy(P.sg_id, s->id, sizeof(P.sg_id));
        P.sel_title = 0;   // erster Vorschlag = wörtlich das Gesagte (ohne Vorschläge: „behalten“)
        P.sel_icon = s->nicons > 0 ? 0 : -1;
    }
}

// ------------------------------------------------------------ Touch
static int hit(float x, float y)
{
    if (!P.sg.valid) return -1;
    if (in(&P.skip_r, x, y)) return 200;
    if (!P.sg.ready) return -1;
    if (in(&P.ok_r, x, y)) return 201;
    for (int i = 0; i <= P.sg.ntitles; i++)
        if (in(&P.title_r[i], x, y)) return i;
    for (int i = 0; i <= P.sg.nicons; i++)
        if (in(&P.icon_r[i], x, y)) return 100 + i;
    return -1;
}

void pick_down(float x, float y) { P.pressed = hit(x, y); }

void pick_move(float x, float y)
{
    if (P.pressed >= 0 && hit(x, y) != P.pressed) P.pressed = -1;
}

void pick_up(float x, float y)
{
    int p = P.pressed;
    P.pressed = -1;
    if (p < 0 || hit(x, y) != p || !P.sg.valid) return;
    if (p == 200) {
        if (P.send) P.send(-1, -1, true);
    } else if (p == 201) {
        if (P.send) P.send(P.sel_title < P.sg.ntitles ? P.sel_title : -1, P.sel_icon, false);
    } else if (p >= 100) {
        P.sel_icon = p - 100 - 1;   // Kachel 0 = Wellenform (-1), danach die Emojis
    } else {
        P.sel_title = p;
    }
}

void pick_cancel(void) { P.pressed = -1; }

// ------------------------------------------------------------ Zeichnen
static void outline(gfx_buf_t *b, const rect_t *r, float rad, uint32_t col)
{
    // Rahmen 2,5 px: Ring aus zwei abgerundeten Rechtecken
    gfx_round_rect(b, r->x0 - 1.25f, r->y0 - 1.25f, r->x1 + 1.25f, r->y1 + 1.25f, rad + 1.25f, col, 1.f);
}

static void button(gfx_buf_t *b, const rect_t *r, const char *label, uint32_t bg, uint32_t fg, bool down)
{
    gfx_round_rect(b, r->x0, r->y0, r->x1, r->y1, 16.f, down ? gfx_lerp(bg, C_TEXT, 0.25f) : bg, 1.f);
    gfx_text(b, (r->x0 + r->x1) / 2.f, (r->y0 + r->y1) / 2.f + 6.f, label, 18.f, true, fg, 1.f, GFX_CENTER);
}

static void draw_wave(gfx_buf_t *b, const rect_t *r)
{
    static const float hs[9] = {0.18f, 0.42f, 0.7f, 0.36f, 0.9f, 0.55f, 0.28f, 0.62f, 0.2f};
    float w = r->x1 - r->x0, hgt = r->y1 - r->y0, bw = w * 0.62f / 9.f, x0 = r->x0 + w * 0.19f, mid = (r->y0 + r->y1) / 2.f;
    float sw = fmaxf(2.f, bw * 0.55f);
    for (int i = 0; i < 9; i++) {
        float hh = hs[i] * hgt * 0.3f, x = x0 + (i + 0.5f) * bw;
        gfx_line(b, x, mid - hh, x, mid + hh, sw, C_CLAUDE, 1.f);
    }
}

/** RGBA-Bild bilinear in das Rechteck (x0,y0)-(x1,y1) mischen. */
static void image(gfx_buf_t *b, const uint8_t *rgba, int w, int h, float x0, float y0, float x1, float y1)
{
    int ix0 = (int)fmaxf(0.f, floorf(x0)), ix1 = (int)fminf((float)b->w, ceilf(x1));
    int iy0 = (int)fmaxf(0.f, floorf(y0)), iy1 = (int)fminf((float)b->h, ceilf(y1));
    float sx = w / (x1 - x0), sy = h / (y1 - y0);
    for (int y = iy0; y < iy1; y++) {
        float fy = (y + 0.5f - y0) * sy - 0.5f;
        int ty = (int)floorf(fy);
        float vy = fy - ty;
        uint16_t *row = b->px + (size_t)y * b->w;
        for (int x = ix0; x < ix1; x++) {
            float fx = (x + 0.5f - x0) * sx - 0.5f;
            int tx = (int)floorf(fx);
            float vx = fx - tx;
            float acc[4] = {0, 0, 0, 0};
            for (int k = 0; k < 4; k++) {
                int px = tx + (k & 1), py = ty + (k >> 1);
                if (px < 0 || py < 0 || px >= w || py >= h) continue;
                float wgt = ((k & 1) ? vx : 1.f - vx) * ((k >> 1) ? vy : 1.f - vy);
                const uint8_t *p = rgba + ((size_t)py * w + px) * 4;
                float a = p[3] * wgt;
                acc[0] += p[0] * a;   // vormultipliziert mischen (keine dunklen Ränder)
                acc[1] += p[1] * a;
                acc[2] += p[2] * a;
                acc[3] += a;
            }
            if (acc[3] < 2.f) continue;
            uint32_t c = ((uint32_t)(acc[0] / acc[3]) << 16) | ((uint32_t)(acc[1] / acc[3]) << 8) | (uint32_t)(acc[2] / acc[3]);
            int al = (int)(acc[3] / 255.f * 256.f);
            row[x] = gfx_blend(row[x], gfx_565(c), al > 256 ? 256 : al);
        }
    }
}

void pick_draw(gfx_buf_t *b, float dt)
{
    if (!pick_active()) return;
    P.t += dt;
    uint32_t acc = P.cfg.accent;
    gfx_rect(b, 0.f, 0.f, P.W, P.H, 0x000000, 1.f);
    char buf[160];
    if (P.sg.ready) {
        gfx_text(b, M, 46.f, "Titel und Bild wählen", 24.f, false, C_TEXT, 1.f, GFX_LEFT);
    } else {
        char line[96];
        sb_t sb;
        sb_init(&sb, line, sizeof(line));
        sb_str(&sb, "Gespeichert als ");
        sb_str(&sb, P.sg.name);
        gfx_text_fit(buf, sizeof(buf), "", line, 24.f, false, P.W - 2 * M);
        gfx_text(b, M, 46.f, buf, 24.f, false, C_TEXT, 1.f, GFX_LEFT);
    }
    // Knöpfe unten
    float bh = 58.f, by = P.H - M - bh, bw = 220.f;
    P.skip_r = (rect_t){M, by, M + bw, by + bh};
    P.ok_r = (rect_t){P.W - M - bw, by, P.W - M, by + bh};
    button(b, &P.skip_r, P.sg.ready ? "Überspringen" : "Ohne Vorschlag", C_TRACK, C_TEXT, P.pressed == 200);
    if (!P.sg.ready) {   // KI hört zu
        float cx = P.W / 2.f, cy = (64.f + by) / 2.f - 10.f;
        for (int i = 0; i < 9; i++) {
            float h = 10.f + 26.f * (0.5f + 0.5f * sinf(P.t * 5.f + i * 0.8f));
            float a = 0.5f + 0.5f * sinf(P.t * 5.f + i * 0.8f + 1.f);
            float x = cx + (i - 4) * 16.f;
            gfx_line(b, x, cy - h, x, cy + h, 4.f, acc, a);
        }
        gfx_text(b, cx, cy + 74.f, "KI hört den Clip an und sucht Titel und Bild …", 18.f, true, C_DIM, 1.f, GFX_CENTER);
        return;
    }
    button(b, &P.ok_r, "Übernehmen", acc, gfx_luma(acc) > 0.55f ? 0x101010 : C_TEXT, P.pressed == 201);

    // Erkannter Text
    float y = 74.f;
    char heard[240];
    sb_t hb;
    sb_init(&hb, heard, sizeof(heard));
    if (P.sg.text[0]) {
        sb_str(&hb, "Erkannt: „");
        sb_str(&hb, P.sg.text);
        sb_str(&hb, "“");
    } else {
        sb_str(&hb, "Keine Sprache erkannt – nur ein Bild wählbar");
    }
    gfx_text_fit(buf, sizeof(buf), "", heard, 15.f, false, P.W - 2 * M);
    gfx_text(b, M, y, buf, 15.f, false, C_DIM, 1.f, GFX_LEFT);

    // Titel-Chips (umbrechend); letzter Chip = bisherigen Namen behalten
    y += 22.f;
    gfx_text(b, M, y, "TITEL", 13.f, false, acc, 1.f, GFX_LEFT);
    y += 12.f;
    float x = M, ch = 50.f, gap = 10.f;
    for (int i = 0; i <= P.sg.ntitles; i++) {
        const char *s = i < P.sg.ntitles ? P.sg.titles[i] : P.sg.name;
        float cw = fminf(P.W - 2 * M, gfx_text_width(s, 18.f, true) + 36.f);
        if (x + cw > P.W - M + 0.5f) {
            x = M;
            y += ch + gap;
        }
        rect_t *r = &P.title_r[i];
        *r = (rect_t){x, y, x + cw, y + ch};
        bool on = P.sel_title == i;
        if (on) outline(b, r, 14.f, acc);
        uint32_t bg = P.pressed == i ? gfx_lerp(C_TRACK, C_TEXT, 0.2f) : on ? gfx_shade(acc, 0.42f) : C_CARD;
        gfx_round_rect(b, r->x0 + (on ? 1.25f : 0.f), r->y0 + (on ? 1.25f : 0.f), r->x1 - (on ? 1.25f : 0.f),
                       r->y1 - (on ? 1.25f : 0.f), on ? 12.75f : 14.f, bg, 1.f);
        gfx_text_fit(buf, sizeof(buf), "", s, 18.f, true, cw - 20.f);
        gfx_text(b, (r->x0 + r->x1) / 2.f, (r->y0 + r->y1) / 2.f + 6.f, buf, 18.f, true,
                 on || i < P.sg.ntitles ? C_TEXT : C_DIM, 1.f, GFX_CENTER);
        x += cw + gap;
    }
    y += ch + 20.f;

    // Bild-Kacheln: Wellenform + Emojis
    gfx_text(b, M, y, "BILD", 13.f, false, acc, 1.f, GFX_LEFT);
    y += 12.f;
    int n = P.sg.nicons + 1;
    float avail = by - 16.f - y;
    float size = fminf((P.W - 2 * M - gap * (n - 1)) / n, avail);
    size = fmaxf(40.f, fminf(104.f, size));
    for (int i = 0; i < n; i++) {
        float ix = M + i * (size + gap), iy = y;
        rect_t *r = &P.icon_r[i];
        *r = (rect_t){ix, iy, ix + size, iy + size};
        bool on = P.sel_icon == i - 1;
        if (on) outline(b, r, 16.f, acc);
        uint32_t bg = P.pressed == 100 + i ? gfx_lerp(C_TRACK, C_TEXT, 0.2f) : on ? gfx_shade(acc, 0.42f) : C_CARD;
        float in_ = on ? 1.25f : 0.f;
        gfx_round_rect(b, r->x0 + in_, r->y0 + in_, r->x1 - in_, r->y1 - in_, 16.f - in_, bg, 1.f);
        if (i == 0) {
            draw_wave(b, r);
        } else if (P.sg.rgba && P.sg.icon_w[i - 1] > 0) {
            float pad = size * 0.14f;
            image(b, P.sg.rgba + (size_t)(i - 1) * SG_ICON_BYTES, P.sg.icon_w[i - 1], P.sg.icon_h[i - 1], ix + pad, iy + pad,
                  ix + size - pad, iy + size - pad);
        }
    }
}
