// Portiert aus android-app/.../ActiveScene.java (Querformat). Maße in Display-Pixeln: Das Xperia hatte
// 854 × 480, dieses Display 800 × 480 – die Claude-Spalte wird dadurch 54 Pixel schmaler, sonst gleich.
#include "scene_active.h"
#include "weather_icons.h"
#include <math.h>
#include <string.h>
#include "fmt.h"
#include "gfx_text.h"

#define RING_DOTS 40
#define NET_HIST 60
#define NECK_LEVELS 24
#define NECK_SEG 10
#define NECK_PTS (2 * NECK_SEG + 2)
#define PI_F 3.14159265f
#define T_WRAP 6283.18531f   // 1000 · 2π: alle Animationsfrequenzen laufen hier glatt weiter

static const float M = 14.f, GAP = 10.f, TILE_W = 200.f, TOP = 64.f, BOTTOM_H = 58.f, P_TILE_H = 200.f;

// Farben wie Colors.java
#define C_TEXT 0xF4F2EC
#define C_DIM 0x9B9890
#define C_FAINT 0x5F5D58
#define C_CARD 0x101010
#define C_TRACK 0x242424
#define C_GOOD 0x7FA35B
#define C_WARN 0xE0A03A
#define C_BAD 0xD4483B
#define C_FABLE 0x9775C7
#define C_CLAUDE 0xD97757
#define C_PILL 0x262626

static const char *const VERBS[] = {
    "Grübelt", "Tüftelt", "Werkelt", "Knobelt", "Brütet", "Sinniert", "Jongliert", "Puzzelt",
    "Zaubert", "Schraubt", "Köchelt", "Feilt", "Webt", "Sortiert", "Rechnet", "Schmiedet",
    "Bastelt", "Hext", "Klöppelt", "Denkt nach"};
#define NVERBS ((int)(sizeof(VERBS) / sizeof(VERBS[0])))

// ------------------------------------------------------------ Smooth (ValueAnimator mit DecelerateInterpolator(1.6))
typedef struct {
    float from, to, value, t, dur;
    bool valid, running;
} smooth_t;

static void sm_init(smooth_t *s, float dur_ms)
{
    memset(s, 0, sizeof(*s));
    s->dur = dur_ms / 1000.f;
}

static void sm_snap(smooth_t *s, float v)
{
    s->from = s->to = s->value = v;
    s->running = false;
    s->valid = !isnan(v);
}

/** Neues Ziel; NAN = kein Wert (springt ohne Animation). */
static void sm_set(smooth_t *s, float target)
{
    if (isnan(target)) {
        s->valid = s->running = false;
        s->value = s->to = s->from = 0.f;
        return;
    }
    if (!s->valid) {
        sm_snap(s, target);
        return;
    }
    if (target == s->to) return;
    s->from = s->value;
    s->to = target;
    s->t = 0.f;
    s->running = true;
}

static void sm_step(smooth_t *s, float dt)
{
    if (!s->running) return;
    s->t += dt;
    float x = s->t / s->dur;
    if (x >= 1.f) {
        x = 1.f;
        s->running = false;
    }
    float e = 1.f - powf(1.f - x, 3.2f);
    s->value = s->from + (s->to - s->from) * e;
}

// ------------------------------------------------------------ Zustand
static struct {
    float W, H;
    float ring_cos[RING_DOTS], ring_sin[RING_DOTS];
    float box_x[5], box_y[5], box_w[5], box_h[5];   // 0..3 = CPU, GPU, RAM, Netz; 4 = Claude-Spalte
    double net_hist[NET_HIST];
    int net_hist_n;
    int64_t net_hist_at, net_shown_at;
    bool net_sampled, net_shown;
    smooth_t cpu, gpu, ram, down, s_pct, w_pct, spend, s_pace, w_pace, fable, task, bottom;

    dc_frame_t f;
    bool has_f;
    dc_config_t cfg;
    float alpha;
    float t, hop_t, verb_t;
    int verb_idx, last_es;
    int64_t now_ms;
    int last_minute;
    char clock_text[16], date_text[16];
    int cpu_shown, gpu_shown, ram_shown;
    char cpu_str[8], gpu_str[8], ram_str[8], net_str[24], up_str[24], max_str[32];
    char cpu_sub[48], gpu_sub[24], ram_sub[32];
    bool waiting;
    char waiting_text[64];
    char alert_hint[80];
    float neck[NECK_LEVELS][2 * NECK_PTS];
    bool has_wx, wx_day;
    float wx_t;
    int wx_code;
} S;

/** Metaball-Hals zwischen zwei Kreisen (Radius r, Abstand d) wie NeckPaths.build, als Vieleck. */
static void neck_build(float *pts, float r, float d, float v)
{
    double a = v * M_PI / 2.0, ca = cos(a), sa = sin(a);
    double handle = r * fmin(v * 2.4, fmax(0.0, (d - 2.0 * r * ca) / (2.0 * r)));
    if (ca > 1e-3) handle = fmin(handle, 1.17 * r * sa / ca);   // Kanten dürfen sich nie kreuzen
    float p1x = (float)(r * ca), py = (float)(r * sa), p3x = (float)(d - r * ca);
    float hx = (float)(handle * sa), hy = (float)(handle * ca);
    float c[2][8] = {
        {p1x, py, p1x + hx, py - hy, p3x - hx, py - hy, p3x, py},
        {p3x, -py, p3x - hx, -py + hy, p1x + hx, -py + hy, p1x, -py},
    };
    int k = 0;
    for (int e = 0; e < 2; e++) {
        const float *q = c[e];
        for (int i = 0; i <= NECK_SEG; i++) {
            float t = (float)i / NECK_SEG, u = 1.f - t;
            float b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
            pts[k++] = b0 * q[0] + b1 * q[2] + b2 * q[4] + b3 * q[6];
            pts[k++] = b0 * q[1] + b1 * q[3] + b2 * q[5] + b3 * q[7];
        }
    }
}

void active_init(int w, int h)
{
    memset(&S, 0, sizeof(S));
    S.W = (float)w;
    S.H = (float)h;
    for (int i = 0; i < RING_DOTS; i++) {
        double a = -M_PI / 2 + i * 2 * M_PI / RING_DOTS;
        S.ring_cos[i] = (float)cos(a);
        S.ring_sin[i] = (float)sin(a);
    }
    for (int k = 0; k < NECK_LEVELS; k++) neck_build(S.neck[k], 7.f, 17.f, (k + 1.f) / NECK_LEVELS);
    sm_init(&S.cpu, 500);
    sm_init(&S.gpu, 500);
    sm_init(&S.ram, 700);
    sm_init(&S.down, 500);
    sm_init(&S.s_pct, 800);
    sm_init(&S.w_pct, 800);
    sm_init(&S.spend, 800);
    sm_init(&S.s_pace, 800);
    sm_init(&S.w_pace, 800);
    sm_init(&S.fable, 800);
    sm_init(&S.task, 450);
    sm_init(&S.bottom, 380);
    config_defaults(&S.cfg);
    S.alpha = 1.f;
    S.hop_t = 9.f;
    S.last_es = -1;
    S.last_minute = -1;
    S.cpu_shown = S.gpu_shown = S.ram_shown = -2;
    strcpy(S.clock_text, "--:--");
    strcpy(S.cpu_str, "\xE2\x80\x93");
    strcpy(S.gpu_str, "\xE2\x80\x93");
    strcpy(S.ram_str, "\xE2\x80\x93");
    strcpy(S.net_str, "\xE2\x80\x93");
}

void active_set_config(const dc_config_t *c)
{
    if (strcmp(c->clock, S.cfg.clock) != 0) S.last_minute = -1;   // Uhrformat sofort umstellen
    S.cfg = *c;
}

void active_set_waiting(const char *text)
{
    S.waiting = text != NULL;
    if (text) {
        strncpy(S.waiting_text, text, sizeof(S.waiting_text) - 1);
        S.waiting_text[sizeof(S.waiting_text) - 1] = 0;
    }
}

// ------------------------------------------------------------ Frames
static void int_str(char *dst, int cap, int v)
{
    sb_t s;
    sb_init(&s, dst, cap);
    if (v < 0) sb_str(&s, "\xE2\x80\x93");
    else sb_int(&s, v);
}

static int round_or(float v)
{
    return isnan(v) ? -1 : (int)fmt_round(v);
}

static void update_texts(const dc_frame_t *fr)
{
    int c = round_or(fr->cpu), g = round_or(fr->gpu), r = round_or(fr->ram);
    if (c != S.cpu_shown) int_str(S.cpu_str, sizeof(S.cpu_str), S.cpu_shown = c);
    if (g != S.gpu_shown) int_str(S.gpu_str, sizeof(S.gpu_str), S.gpu_shown = g);
    if (r != S.ram_shown) int_str(S.ram_str, sizeof(S.ram_str), S.ram_shown = r);
    if (S.net_shown && fr->rx_ms - S.net_shown_at < 900) return;
    S.net_shown = true;
    S.net_shown_at = fr->rx_ms;
    sb_t s;
    sb_init(&s, S.net_str, sizeof(S.net_str));
    sb_rate(&s, fr->down);
    sb_init(&s, S.up_str, sizeof(S.up_str));
    sb_rate(&s, fr->up);
    double max = 0;
    for (int i = NET_HIST - S.net_hist_n; i < NET_HIST; i++) max = fmax(max, S.net_hist[i]);
    sb_init(&s, S.max_str, sizeof(S.max_str));
    if (S.net_hist_n > 1) {
        sb_str(&s, "max ");
        sb_rate(&s, max);
    }
    sb_init(&s, S.cpu_sub, sizeof(S.cpu_sub));
    if (fr->cores > 0) {
        sb_int(&s, fr->cores);
        sb_str(&s, " Threads");
        if (!isnan(fr->cpu_temp)) {
            sb_str(&s, " \xC2\xB7 ");
            sb_int(&s, fmt_round(fr->cpu_temp));
            sb_str(&s, " \xC2\xB0" "C");
        }
    }
    sb_init(&s, S.gpu_sub, sizeof(S.gpu_sub));
    if (isnan(fr->vram)) {
        if (isnan(fr->gpu)) sb_str(&s, "n. v.");
    } else {
        sb_d1(&s, fr->vram);
        sb_str(&s, " GB");
    }
    sb_init(&s, S.ram_sub, sizeof(S.ram_sub));
    if (!isnan(fr->ram_used)) {
        sb_d1(&s, fr->ram_used);
        sb_str(&s, " / ");
        sb_int(&s, fmt_round(fr->ram_total));
        sb_str(&s, " GB");
    }
}

void active_on_frame(const dc_frame_t *fr)
{
    S.f = *fr;
    S.has_f = true;
    sm_set(&S.cpu, fr->cpu);
    sm_set(&S.gpu, fr->gpu);
    sm_set(&S.ram, fr->ram);
    sm_set(&S.down, fr->down < 0 ? NAN : (float)fr->down);
    bool cl = fr->has_claude;
    sm_set(&S.s_pct, cl && fr->claude.s.has ? (float)fr->claude.s.pct : NAN);
    sm_set(&S.w_pct, cl && fr->claude.w.has ? (float)fr->claude.w.pct : NAN);
    sm_set(&S.s_pace, cl && fr->claude.s.has ? fr->claude.s.pace : NAN);
    sm_set(&S.w_pace, cl && fr->claude.w.has ? fr->claude.w.pace : NAN);
    sm_set(&S.fable, cl && fr->claude.fable >= 0 ? (float)fr->claude.fable : NAN);
    sm_set(&S.spend, cl && fr->claude.spend_pct >= 0 ? (float)fr->claude.spend_pct : NAN);
    bool tk = fr->ntasks > 0;
    sm_set(&S.task, !tk ? NAN : (isnan(fr->task.progress) ? 0.f : fr->task.progress));
    sm_set(&S.bottom, fr->has_alert || (S.cfg.m_tasks && tk) ? 1.f : 0.f);
    if (S.last_es >= 0 && fr->act.es != S.last_es && (!strcmp(fr->act.e, "p") || !strcmp(fr->act.e, "b"))) {
        S.hop_t = 0.f;   // neuer Prompt: Maskottchen hüpft
    }
    S.last_es = fr->act.es;
    // Netz-Historie (1 Wert/s) für die Mini-Balken
    if (fr->down >= 0 && (!S.net_sampled || fr->rx_ms - S.net_hist_at >= 1000)) {
        S.net_sampled = true;
        S.net_hist_at = fr->rx_ms;
        memmove(S.net_hist, S.net_hist + 1, (NET_HIST - 1) * sizeof(double));
        S.net_hist[NET_HIST - 1] = fr->down;
        if (S.net_hist_n < NET_HIST) S.net_hist_n++;
    }
    update_texts(fr);
    S.alert_hint[0] = 0;
    if (fr->has_alert) {
        const char *h = fr->alert.hint[0] ? fr->alert.hint : (fr->alert.opened ? "geöffnet" : "Tippen = öffnen");
        if (fr->alert.opened && !strncmp(h, "Tippen", 6)) h = "geöffnet";
        sb_t s;
        sb_init(&s, S.alert_hint, sizeof(S.alert_hint));
        if (fr->alert.more > 0) {
            sb_str(&s, "+");
            sb_int(&s, fr->alert.more);
            sb_str(&s, " \xC2\xB7 ");
        }
        sb_str(&s, h);
    }
}

// ------------------------------------------------------------ Zeit
static void update_clock(void)
{
    if (!S.has_f || S.f.local_ms == 0) return;
    fmt_time_t t;
    fmt_civil(S.f.local_ms + (S.now_ms - S.f.rx_ms), &t);
    int minute = t.hour * 60 + t.min;
    if (minute == S.last_minute) return;
    S.last_minute = minute;
    sb_t s;
    sb_init(&s, S.clock_text, sizeof(S.clock_text));
    if (!strcmp(S.cfg.clock, "12h")) {
        sb_int(&s, t.hour % 12 == 0 ? 12 : t.hour % 12);
        sb_str(&s, ":");
        sb_two(&s, t.min);
        sb_str(&s, t.hour < 12 ? " AM" : " PM");
    } else {
        sb_two(&s, t.hour);
        sb_str(&s, ":");
        sb_two(&s, t.min);
    }
    sb_init(&s, S.date_text, sizeof(S.date_text));
    sb_str(&s, FMT_WEEKDAYS[t.wday]);
    sb_str(&s, " ");
    sb_int(&s, t.day);
    sb_str(&s, ".");
    sb_int(&s, t.mon);
    sb_str(&s, ".");
}

void active_step(float dt, int64_t now_ms)
{
    S.now_ms = now_ms;
    S.t += dt;
    if (S.t >= T_WRAP) S.t -= T_WRAP;
    S.hop_t = fminf(S.hop_t + dt, 9.f);
    S.verb_t += dt;
    if (S.verb_t > 3.6f) {
        S.verb_t = 0.f;
        S.verb_idx = (S.verb_idx + 1 + (int)(S.t * 7) % 3) % NVERBS;
    }
    smooth_t *all[] = {&S.cpu, &S.gpu, &S.ram, &S.down, &S.s_pct, &S.w_pct, &S.spend,
                       &S.s_pace, &S.w_pace, &S.fable, &S.task, &S.bottom};
    for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); i++) sm_step(all[i], dt);
    update_clock();
}

// ------------------------------------------------------------ Zeichenhilfen
/** Globale Ausblendung (Morph): auf Schwarz abdunkeln, deckend – keine Überlagerungs-Säume. */
static uint32_t a(uint32_t col)
{
    return S.alpha >= 1.f ? col : gfx_shade(col, S.alpha);
}

static float txt(gfx_buf_t *b, float x, float y, const char *s, float size, bool bold, uint32_t col, float al,
                 gfx_align_t align)
{
    return gfx_text(b, x, y, s, size, bold, a(col), al, align);
}

static void card(gfx_buf_t *b, float x, float y, float w, float h)
{
    gfx_round_rect(b, x, y, x + w, y + h, 14.f, a(C_CARD), 1.f);
}

/** Abgerundeter Balken (bei sehr kurzen Balken eine schmale Kapsel). */
static void bar(gfx_buf_t *b, float x, float y, float w, float h, uint32_t col)
{
    gfx_round_rect(b, x, y, x + w, y + h, h / 2.f, a(col), 1.f);
}

static void pill(gfx_buf_t *b, float right, float top, const char *s)
{
    float tw = gfx_text_width(s, 14.f, false);
    gfx_round_rect(b, right - tw - 24.f, top, right, top + 26.f, 13.f, a(C_PILL), 1.f);
    txt(b, right - tw - 12.f, top + 18.f, s, 14.f, false, C_TEXT, 1.f, GFX_LEFT);
}

static uint32_t color(int i)
{
    const uint32_t *d = S.cfg.dots;
    int n = S.cfg.ndots > 0 ? S.cfg.ndots : 1;
    // dunkle Palettenfarben (Hintergrundpunkte) für Ringe überspringen
    int found = 0;
    for (int k = 0; k < n * 2; k++) {
        uint32_t col = d[k % n];
        if (gfx_luma(col) > 0.22f || k >= n) {
            if (found == i) return col;
            found++;
        }
    }
    return d[i % n];
}

static uint32_t progress_color(float pct)
{
    float p = fmaxf(0.f, fminf(100.f, pct)) / 100.f;
    const uint32_t orange = 0xFF7A1A, cyan = 0x00D8FF, green = 0x2BE36B;
    return p < 0.5f ? gfx_lerp(orange, cyan, p * 2.f) : gfx_lerp(cyan, green, (p - 0.5f) * 2.f);
}

static uint32_t bar_color(float pct, float pace)
{
    if (pct >= 100.f) return C_BAD;
    if (!isnan(pace)) return pct > pace + 1.f ? C_WARN : C_GOOD;
    return pct >= 80.f ? C_BAD : (pct >= 50.f ? C_WARN : C_GOOD);
}

static bool big_clock_shown(void)
{
    return !S.cfg.m_claude || !S.has_f || !S.f.has_claude || !S.f.claude.ok;
}

// ------------------------------------------------------------ Kopfzeile
static void status_text(char *out, int cap)
{
    sb_t s;
    sb_init(&s, out, cap);
    const dc_frame_t *f = &S.f;
    if (S.waiting) {
        sb_str(&s, S.waiting_text);
    } else if (!S.has_f) {
        sb_str(&s, "Verbinde …");
    } else if (f->has_alert) {
        sb_str(&s, f->alert.text);
        if (f->alert.project[0]) {
            sb_str(&s, " · ");
            sb_str(&s, f->alert.project);
        }
    } else if (f->act.working) {
        sb_str(&s, VERBS[S.verb_idx]);
        sb_str(&s, " …");
        if (f->act.project[0]) {
            sb_str(&s, "  ");
            sb_str(&s, f->act.project);
        }
    } else if (f->task_running) {
        sb_str(&s, "Task läuft");
    } else if (!strcmp(f->why, "cpu")) {
        sb_str(&s, "Hohe CPU-Last");
    } else if (!strcmp(f->why, "gpu")) {
        sb_str(&s, "GPU arbeitet");
    } else if (!strcmp(f->why, "net")) {
        sb_str(&s, "Download läuft");
    } else if (f->has_claude && f->claude.stale) {
        sb_str(&s, "Claude-Daten veraltet");
    } else {
        sb_str(&s, "Verbunden");
    }
}

static void draw_spinner(gfx_buf_t *b, float cx, float cy, uint32_t col, float speed)
{
    float rot = S.t * speed;
    for (int i = 0; i < 6; i++) {
        float ang = rot + i * PI_F / 3.f;
        float pulse = 0.45f + 0.55f * (0.5f + 0.5f * sinf(S.t * 3.f + i));
        float cs = cosf(ang), sn = sinf(ang);
        gfx_line(b, cx + cs * 2.5f, cy + sn * 2.5f, cx + cs * 7.5f, cy + sn * 7.5f, 2.2f, a(col), pulse);
    }
}

static void neck(gfx_buf_t *b, float x, float y, float v, uint32_t col)
{
    if (v <= 0.012f) return;
    int k = (int)floorf(v * NECK_LEVELS + 0.5f) - 1;
    if (k < 0) k = 0;
    if (k >= NECK_LEVELS) k = NECK_LEVELS - 1;
    float pts[2 * NECK_PTS];
    for (int i = 0; i < NECK_PTS; i++) {
        pts[2 * i] = S.neck[k][2 * i] + x;
        pts[2 * i + 1] = S.neck[k][2 * i + 1] + y;
    }
    const int ends[1] = {NECK_PTS};
    gfx_poly(b, pts, ends, 1, a(col), 1.f);
}

/** Drei Slime-Punkte: atmen je nach Claude-Aktivität, hüpfen bei neuem Prompt. */
static void draw_mascot(gfx_buf_t *b, float x, float y)
{
    int act = S.has_f ? S.f.act.a : 0;
    bool alert_on = S.has_f && S.f.has_alert;
    float w = alert_on ? 6.f : 1.2f + act * 1.1f;
    float hop = S.hop_t < 0.55f ? sinf(S.hop_t / 0.55f * PI_F) * 9.f : 0.f;
    float s01 = 0.55f + 0.4f * sinf(S.t * w);
    float s12 = 0.55f + 0.4f * sinf(S.t * w + 2.1f);
    uint32_t c0 = alert_on ? S.cfg.accent : S.cfg.dots[0];
    uint32_t c1 = alert_on ? S.cfg.accent : S.cfg.dots[S.cfg.ndots > 1 ? 1 : 0];
    float yy = y - hop;
    neck(b, x, yy, s01, c0);
    neck(b, x + 17.f, yy, s12, c1);
    gfx_dot_a(b, x, yy, 7.f, a(c0), 1.f);
    gfx_dot_a(b, x + 17.f, yy, 7.f, a(c0), 1.f);
    gfx_dot_a(b, x + 34.f, yy, 7.f, a(c1), 1.f);
}

static void draw_header(gfx_buf_t *b)
{
    draw_mascot(b, 22.f, 34.f);
    // Uhr + Datum (PC-Zeit) – entfällt, wenn ohnehin die große Uhr steht
    float right = S.W - M;
    if (strcmp(S.cfg.clock, "off") != 0 && !big_clock_shown()) {
        float cw = txt(b, S.W - M - 4.f, 45.f, S.clock_text, 30.f, false, C_TEXT, 1.f, GFX_RIGHT);
        float dw = txt(b, S.W - M - 16.f - cw, 43.f, S.date_text, 15.f, false, C_DIM, 1.f, GFX_RIGHT);
        right = S.W - M - 16.f - cw - dw - 14.f;
    }
    // Wetter: Symbol + Temperatur links neben Datum/Uhr
    if (S.has_wx && !isnan(S.wx_t)) {
        char tv[12];
        sb_t s;
        sb_init(&s, tv, sizeof(tv));
        sb_int(&s, fmt_round(S.wx_t));
        sb_str(&s, "°");
        float x = right - 4.f;
        float tw = txt(b, x, 42.f, tv, 19.f, false, C_TEXT, 1.f, GFX_RIGHT);
        wx_icon(b, x - tw - 16.f, 35.f, 11.f, S.wx_code, S.wx_day, S.alpha);
        right = x - tw - 34.f;
    }
    bool alert_on = S.has_f && S.f.has_alert;
    bool working = S.has_f && S.f.act.working;
    uint32_t col = alert_on || working ? S.cfg.accent : C_DIM;
    draw_spinner(b, 86.f, 34.f, col, working ? 2.2f + S.f.act.a : 0.6f);
    char st[256], fit[256];
    status_text(st, sizeof(st));
    gfx_text_fit(fit, sizeof(fit), "", st, 17.f, false, right - 100.f);
    txt(b, 100.f, 40.f, fit, 17.f, false, alert_on ? C_TEXT : (working ? S.cfg.accent : C_DIM), 1.f, GFX_LEFT);
}

// ------------------------------------------------------------ Kacheln
static void layout(float bv)
{
    float grid_bottom = S.H - M - bv * (BOTTOM_H + GAP);
    float *X = S.box_x, *Y = S.box_y, *Wd = S.box_w, *Ht = S.box_h;
    if (S.W >= S.H) {
        float row_h = (grid_bottom - TOP - GAP) / 2.f;
        float x1 = M + TILE_W + GAP, xc = M + 2 * (TILE_W + GAP), y1 = TOP + row_h + GAP;
        const float v[5][4] = {{M, TOP, TILE_W, row_h},     {x1, TOP, TILE_W, row_h}, {M, y1, TILE_W, row_h},
                               {x1, y1, TILE_W, row_h},     {xc, TOP, S.W - M - xc, grid_bottom - TOP}};
        for (int i = 0; i < 5; i++) X[i] = v[i][0], Y[i] = v[i][1], Wd[i] = v[i][2], Ht[i] = v[i][3];
    } else {
        float w2 = (S.W - 2 * M - GAP) / 2.f, x1 = M + w2 + GAP;
        float y1 = TOP + P_TILE_H + GAP, yc = y1 + P_TILE_H + GAP;
        const float v[5][4] = {{M, TOP, w2, P_TILE_H}, {x1, TOP, w2, P_TILE_H}, {M, y1, w2, P_TILE_H},
                               {x1, y1, w2, P_TILE_H}, {M, yc, S.W - 2 * M, grid_bottom - yc}};
        for (int i = 0; i < 5; i++) X[i] = v[i][0], Y[i] = v[i][1], Wd[i] = v[i][2], Ht[i] = v[i][3];
    }
}

static void ring_tile(gfx_buf_t *b, int bi, const char *label, const char *sub, const smooth_t *val,
                      const char *val_text, uint32_t col)
{
    float x = S.box_x[bi], y = S.box_y[bi], w = S.box_w[bi], h = S.box_h[bi];
    card(b, x, y, w, h);
    txt(b, x + 14.f, y + 25.f, label, 14.f, false, C_DIM, 1.f, GFX_LEFT);
    txt(b, x + w - 14.f, y + 25.f, val ? sub : "aus", 12.f, false, C_FAINT, 1.f, GFX_RIGHT);
    float cx = x + w / 2.f, cy = y + 18.f + (h - 18.f) / 2.f;
    float rr = fminf(w, h - 40.f) / 2.f - 6.f;
    if (rr < 20.f) rr = 20.f;
    bool has = val && val->valid;
    float v = has ? fmaxf(0.f, fminf(100.f, val->value)) : 0.f;
    float lit = v / 100.f * RING_DOTS;
    int full = (int)lit;
    float frac = lit - full;
    float dot_r = fmaxf(2.f, rr * 0.075f);
    bool hot = has && v >= 90.f;
    float pulse = hot ? 0.75f + 0.25f * sinf(S.t * 6.f) : 1.f;
    for (int i = 0; i < RING_DOTS; i++) {
        uint32_t dc = C_TRACK;
        float r = dot_r, al = 1.f;
        if (i < full) {
            dc = col;
            al = pulse;
            if (i == full - 1 && frac < 0.05f) r = dot_r * 1.35f;
        } else if (i == full && has) {
            dc = gfx_lerp(C_TRACK, col, frac);
            r = dot_r * (1.f + 0.35f * frac);
        }
        gfx_dot_a(b, cx + S.ring_cos[i] * rr, cy + S.ring_sin[i] * rr, r, a(dc), al);
    }
    // Wert
    float size = fmaxf(22.f, rr * 0.62f);
    float vx = cx - (has ? size * 0.16f : 0.f), vy = cy + size * 0.36f;
    float tw = txt(b, vx, vy, has ? val_text : "\xE2\x80\x93", size, true, has ? C_TEXT : C_FAINT, 1.f, GFX_CENTER);
    if (has) txt(b, vx + tw / 2.f + 2.f, vy, "%", size * 0.42f, false, C_DIM, 1.f, GFX_LEFT);
}

static void net_tile(gfx_buf_t *b)
{
    float x = S.box_x[3], y = S.box_y[3], w = S.box_w[3], h = S.box_h[3];
    card(b, x, y, w, h);
    txt(b, x + 14.f, y + 25.f, "NETZ", 14.f, false, C_DIM, 1.f, GFX_LEFT);
    txt(b, x + w - 14.f, y + 25.f, S.cfg.m_net ? S.max_str : "aus", 12.f, false, C_FAINT, 1.f, GFX_RIGHT);
    if (!S.cfg.m_net) return;
    uint32_t col = color(2);
    const int ends[1] = {3};
    // Download groß
    float ax = x + 22.f, ay = y + 56.f;
    const float down_arrow[6] = {ax - 5.f, ay - 3.f, ax + 5.f, ay - 3.f, ax, ay + 4.f};
    gfx_poly(b, down_arrow, ends, 1, a(col), 1.f);
    txt(b, x + 34.f, y + 66.f, S.net_str, fminf(30.f, h * 0.17f), false, C_TEXT, 1.f, GFX_LEFT);
    // Upload klein (Pfeil um 180° gedreht, 0,8-fach)
    ax = x + 22.f;
    ay = y + 86.f;
    const float up_arrow[6] = {ax + 4.f, ay + 2.4f, ax - 4.f, ay + 2.4f, ax, ay - 3.2f};
    gfx_poly(b, up_arrow, ends, 1, a(C_DIM), 1.f);
    txt(b, x + 34.f, y + 91.f, S.up_str, 13.f, false, C_DIM, 1.f, GFX_LEFT);
    // Mini-Balken der letzten 60 s
    float bx = x + 14.f, bw = w - 28.f, by = y + h - 14.f, bh = fmaxf(14.f, h - 118.f);
    double max = 1;
    for (int i = 0; i < NET_HIST; i++) max = fmax(max, S.net_hist[i]);
    float step = bw / NET_HIST, lw = fmaxf(1.5f, step * 0.6f);
    for (int i = 0; i < NET_HIST; i++) {
        float hh = (float)(S.net_hist[i] / max) * bh;
        if (hh < 1.f) hh = 1.f;
        float px = bx + i * step + step / 2.f;
        gfx_rect(b, px - lw / 2.f, by - hh, px + lw / 2.f, by, a(col), 0.8f);
    }
}

// ------------------------------------------------------------ Claude
static const char *state_title(const char *s)
{
    if (!strcmp(s, "no_token") || !strcmp(s, "no_login")) return "Nicht angemeldet";
    if (!strcmp(s, "expired")) return "Anmeldung abgelaufen";
    if (!strcmp(s, "throttled")) return "Pausiert (Limit der Abfragen)";
    if (!strcmp(s, "offline")) return "Keine Verbindung";
    if (!strcmp(s, "waiting")) return "Warte auf erste Abfrage";
    if (!strcmp(s, "disabled")) return "Deaktiviert";
    return "Keine Daten";
}

static void big_clock(gfx_buf_t *b, float x, float y, float w, float h, const char *footer)
{
    card(b, x, y, w, h);
    float size = fminf(96.f, h * 0.36f);
    float cy = y + h / 2.f - (footer ? 10.f : 0.f);
    txt(b, x + w / 2.f, cy + size * 0.3f, S.clock_text, size, true, C_TEXT, 1.f, GFX_CENTER);
    txt(b, x + w / 2.f, cy + size * 0.3f + 40.f, S.date_text, 18.f, true, C_DIM, 1.f, GFX_CENTER);
    if (footer) txt(b, x + 18.f, y + h - 16.f, footer, 14.f, false, C_FAINT, 1.f, GFX_LEFT);
}

static void limit_card(gfx_buf_t *b, float x, float y, float w, float h, const char *title, const smooth_t *pct,
                       const smooth_t *pace, const smooth_t *fab, int reset_min, const char *reset_text,
                       bool use_pace)
{
    card(b, x, y, w, h);
    bool has = pct->valid;
    float v = has ? pct->value : 0.f;
    float big = fminf(46.f, h * 0.3f);
    char num[12];
    int_str(num, sizeof(num), has ? (int)fmt_round(v) : -1);
    float nw = txt(b, x + 18.f, y + 14.f + big, num, big, false, C_TEXT, 1.f, GFX_LEFT);
    txt(b, x + 21.f + nw, y + 14.f + big, "%", big * 0.5f, false, C_DIM, 1.f, GFX_LEFT);
    pill(b, x + w - 18.f, y + 20.f, title);
    // Balken
    float bx = x + 18.f, bw = w - 36.f, bh = 12.f, by = y + h - 50.f;
    gfx_round_rect(b, bx, by, bx + bw, by + bh, 6.f, a(C_TRACK), 1.f);
    bool pace_on = use_pace && S.cfg.pace && pace && pace->valid;
    float pv = pace_on ? pace->value : NAN;
    uint32_t col = bar_color(v, pv);
    float fw = bw * fminf(100.f, v) / 100.f;
    if (has && fw > 0.5f) {
        // Balken immer in Claude-Orange, erst am Limit rot; die Ampelfarbe bleibt beim Text "im Plan"/"voraus"
        bar(b, bx, by, fw, bh, v >= 100.f ? C_BAD : C_CLAUDE);
    }
    if (fab && fab->valid && fab->value > 0.5f && fw > bh) {
        float strip = fminf(fw, bw * fminf(100.f, fab->value) / 100.f * 0.5f);
        if (strip > 2.f) bar(b, bx, by, strip, bh, C_FABLE);
    }
    if (pace_on) {
        float px = bx + bw * fminf(100.f, pv) / 100.f;
        gfx_rect(b, px - 1.f, by - 4.f, px + 1.f, by + bh + 4.f, a(C_TEXT), 0.85f);
    }
    char rt[48];
    sb_t s;
    sb_init(&s, rt, sizeof(rt));
    if (reset_text) {
        sb_str(&s, reset_text);
    } else {
        sb_str(&s, "Reset in ");
        sb_reset(&s, reset_min);
    }
    txt(b, bx, y + h - 16.f, rt, 15.f, false, C_DIM, 1.f, GFX_LEFT);
    if (pace_on && has) {
        const char *verdict = v >= 100.f ? "am Limit" : (v > pv + 1.f ? "voraus" : "im Plan");
        txt(b, x + w - 18.f, y + h - 16.f, verdict, 14.f, false, col, 1.f, GFX_RIGHT);
    }
}

static void claude_column(gfx_buf_t *b)
{
    float x = S.box_x[4], y = S.box_y[4], w = S.box_w[4], h = S.box_h[4];
    if (!S.cfg.m_claude || !S.has_f || !S.f.has_claude) {
        big_clock(b, x, y, w, h, NULL);
        return;
    }
    const dc_claude_t *cl = &S.f.claude;
    if (!cl->ok) {
        // Ohne Claude-Daten: große Uhr statt leerer Karte, Hinweis klein darunter
        char foot[64];
        sb_t s;
        sb_init(&s, foot, sizeof(foot));
        sb_str(&s, "Claude: ");
        sb_str(&s, state_title(cl->state));
        big_clock(b, x, y, w, h, foot);
        return;
    }
    float a0 = S.alpha;
    if (cl->stale) S.alpha = a0 * 0.5f;
    float half = (h - GAP) / 2.f;
    if (!strcmp(cl->acct, "ent")) {
        char rt[40];
        sb_t s;
        sb_init(&s, rt, sizeof(rt));
        sb_str(&s, "Reset ");
        sb_str(&s, cl->spend_reset);
        limit_card(b, x, y, w, h, "Ausgaben", &S.spend, NULL, NULL, -1, rt, false);
    } else if (!strcmp(cl->acct, "week")) {
        limit_card(b, x, y, w, h, "Woche", &S.w_pct, &S.w_pace, &S.fable, cl->w.has ? cl->w.reset_min : -1, NULL,
                   true);
    } else {
        if (cl->s.has) {
            limit_card(b, x, y, w, half, "Sitzung", &S.s_pct, &S.s_pace, NULL, cl->s.reset_min, NULL, true);
        } else {
            card(b, x, y, w, half);
            pill(b, x + w - 18.f, y + 22.f, "Sitzung");
            txt(b, x + 18.f, y + 62.f, "\xE2\x80\x93", 40.f, false, C_FAINT, 1.f, GFX_LEFT);
            txt(b, x + 18.f, y + half - 22.f, "Kein aktives 5-h-Fenster", 15.f, false, C_DIM, 1.f, GFX_LEFT);
        }
        limit_card(b, x, y + half + GAP, w, half, "Woche", &S.w_pct, &S.w_pace, &S.fable,
                   cl->w.has ? cl->w.reset_min : -1, NULL, true);
    }
    if (cl->stale) {
        S.alpha = a0;
        txt(b, x + w - 18.f, y + h - 10.f, "veraltet", 12.f, false, C_WARN, 1.f, GFX_RIGHT);
    }
}

// ------------------------------------------------------------ untere Zeile
static void draw_task(gfx_buf_t *b, float x, float y, float w, float h, const dc_task_t *tk)
{
    card(b, x, y, w, h);
    bool err = !strcmp(tk->state, "error");
    bool indet = isnan(tk->progress) && !strcmp(tk->state, "running");
    float p = S.task.valid ? S.task.value : 0.f;
    uint32_t col = err ? C_BAD : (indet ? S.cfg.accent : progress_color(p));
    // rechts Prozent und Restzeit, links Name und Detail (gekürzt, falls zu lang)
    char pt[16];
    sb_t s;
    sb_init(&s, pt, sizeof(pt));
    if (indet) {
        sb_str(&s, "läuft");
    } else {
        sb_int(&s, fmt_round(p));
        sb_str(&s, " %");
    }
    float ptw = txt(b, x + w - 16.f, y + 25.f, pt, 20.f, false, C_TEXT, 1.f, GFX_RIGHT);
    float right = x + w - 28.f - ptw;
    if (tk->eta >= 0 && !indet) {
        char eta[24];
        sb_init(&s, eta, sizeof(eta));
        sb_str(&s, "noch ");
        sb_eta(&s, tk->eta);
        float ew = txt(b, right, y + 24.f, eta, 13.f, false, C_DIM, 1.f, GFX_RIGHT);
        right -= ew + 12.f;
    }
    char label[96];
    gfx_text_fit(label, sizeof(label), "", tk->label[0] ? tk->label : tk->id, 16.f, false, right - x - 16.f);
    float lw = txt(b, x + 16.f, y + 23.f, label, 16.f, false, C_TEXT, 1.f, GFX_LEFT);
    const char *detail = err ? "Fehler" : (!strcmp(tk->state, "done") ? "fertig" : tk->detail);
    float room = right - x - 28.f - lw;
    if (detail[0] && room > 30.f) {
        char d[96];
        gfx_text_fit(d, sizeof(d), "", detail, 13.f, false, room);
        txt(b, x + 28.f + lw, y + 23.f, d, 13.f, false, C_DIM, 1.f, GFX_LEFT);
    }
    int total = S.f.tasks_total;
    if (total > 1) {
        char more[12];
        sb_init(&s, more, sizeof(more));
        sb_str(&s, "+");
        sb_int(&s, total - 1);
        txt(b, x + w - 16.f, y + h - 6.f, more, 13.f, false, C_FAINT, 1.f, GFX_RIGHT);
    }
    float bx = x + 16.f, bw = w - 32.f - (total > 1 ? 22.f : 0.f), by = y + 36.f, bh = 9.f;
    gfx_round_rect(b, bx, by, bx + bw, by + bh, 4.5f, a(C_TRACK), 1.f);
    if (indet) {
        float seg = bw * 0.24f;
        float u = 0.5f + 0.5f * sinf(S.t * 2.2f);
        bar(b, bx + (bw - seg) * u, by, seg, bh, col);
    } else if (p > 0.2f) {
        bar(b, bx, by, bw * fminf(100.f, p) / 100.f, bh, col);
    }
}

static void draw_bottom(gfx_buf_t *b, float x, float y, float w, float h, float vis)
{
    float a0 = S.alpha;
    S.alpha = a0 * fminf(1.f, vis * 1.4f);
    if (S.has_f && S.f.has_alert) {
        // angetippt: ruhig und gedämpft, bis die Bridge den Alert als erledigt meldet
        bool opened = S.f.alert.opened;
        float pulse = opened ? 0.45f : 0.82f + 0.18f * sinf(S.t * 5.f);
        gfx_round_rect(b, x, y, x + w, y + h, 14.f, a(S.cfg.accent), pulse);
        uint32_t fg = !opened && gfx_luma(S.cfg.accent) > 0.6f ? 0x111111 : 0xFFFFFF;
        float hw = txt(b, x + w - 18.f, y + 35.f, S.alert_hint, 13.f, false, fg, 0.7f, GFX_RIGHT);
        float room = w - 18.f - hw - 14.f;
        char at[160];
        gfx_text_fit(at, sizeof(at), "", S.f.alert.text, 22.f, true, room - 20.f);
        float tw = txt(b, x + 20.f, y + 37.f, at, 22.f, true, fg, 1.f, GFX_LEFT);
        if (S.f.alert.project[0]) {
            char pj[96];
            gfx_text_fit(pj, sizeof(pj), "· ", S.f.alert.project, 16.f, false, room - 30.f - tw);
            if (pj[0]) txt(b, x + 30.f + tw, y + 36.f, pj, 16.f, false, fg, 0.8f, GFX_LEFT);
        }
    } else if (S.has_f && S.f.ntasks > 0) {
        draw_task(b, x, y, w, h, &S.f.task);
    }
    S.alpha = a0;
}

// ------------------------------------------------------------ Zeichnen
void active_draw(gfx_buf_t *b, float alpha)
{
    S.alpha = alpha;
    draw_header(b);
    float bv = S.bottom.valid ? S.bottom.value : 0.f;
    layout(bv);
    ring_tile(b, 0, "CPU", S.cpu_sub, S.cfg.m_cpu ? &S.cpu : NULL, S.cpu_str, color(0));
    ring_tile(b, 1, "GPU", S.gpu_sub, S.cfg.m_gpu ? &S.gpu : NULL, S.gpu_str, color(1));
    ring_tile(b, 2, "RAM", S.ram_sub, S.cfg.m_ram ? &S.ram : NULL, S.ram_str, color(2));
    net_tile(b);
    claude_column(b);
    if (bv > 0.02f) draw_bottom(b, M, S.H - M - BOTTOM_H * bv, S.W - 2 * M, BOTTOM_H, bv);
}

// ------------------------------------------------------------ Morph-Anker (wie ActiveScene.anchors)
void active_anchors(float *ax, float *ay, float *ar, uint32_t *acol, const int *order, int n)
{
    enum { CAP = RING_DOTS * 3 + 24 + 24 + 12 };
    static float px[CAP], py[CAP], pr[CAP];
    static uint32_t pc[CAP];
    static int ord[CAP];
    layout(S.bottom.valid ? S.bottom.value : 0.f);
    int k = 0;
    const smooth_t *vals[3] = {&S.cpu, &S.gpu, &S.ram};
    for (int r = 0; r < 3; r++) {
        float cx = S.box_x[r] + S.box_w[r] / 2.f, cy = S.box_y[r] + 18.f + (S.box_h[r] - 18.f) / 2.f;
        float rr = fmaxf(20.f, fminf(S.box_w[r], S.box_h[r] - 40.f) / 2.f - 6.f);
        float v = vals[r]->valid ? vals[r]->value : 0.f;
        int lit = (int)(v / 100.f * RING_DOTS);
        for (int i = 0; i < RING_DOTS; i++, k++) {
            px[k] = cx + S.ring_cos[i] * rr;
            py[k] = cy + S.ring_sin[i] * rr;
            pr[k] = fmaxf(2.f, rr * 0.075f);
            pc[k] = i < lit ? color(r) : C_TRACK;
        }
    }
    float xc = S.box_x[4], wc = S.box_w[4], half = (S.box_h[4] - GAP) / 2.f;
    float bar_y[2] = {S.box_y[4] + half - 44.f, S.box_y[4] + half + GAP + half - 44.f};
    const smooth_t *bars[2] = {&S.s_pct, &S.w_pct};
    for (int bi = 0; bi < 2; bi++) {
        float v = bars[bi]->valid ? bars[bi]->value : 0.f;
        for (int i = 0; i < 12; i++, k++) {
            float fx = (i + 0.5f) / 12.f;
            px[k] = xc + 18.f + (wc - 36.f) * fx;
            py[k] = bar_y[bi];
            pr[k] = 6.f;
            pc[k] = fx * 100.f <= v ? bar_color(v, NAN) : C_TRACK;
        }
    }
    float nx = S.box_x[3], ny = S.box_y[3], nw = S.box_w[3], nh = S.box_h[3];
    for (int i = 0; i < 24; i++, k++) {
        px[k] = nx + 14.f + (nw - 28.f) * (i + 0.5f) / 24.f;
        py[k] = ny + nh - 20.f;
        pr[k] = 2.5f;
        pc[k] = color(2);
    }
    for (int i = 0; i < 12; i++, k++) {
        px[k] = nx + 34.f + i * 9.f;
        py[k] = ny + 58.f;
        pr[k] = 3.f;
        pc[k] = C_TEXT;
    }
    for (int i = 0; i < k; i++) ord[i] = i;   // nach x sortiert (einmal je Morph)
    for (int i = 1; i < k; i++) {
        int v = ord[i], j = i - 1;
        while (j >= 0 && px[ord[j]] > px[v]) {
            ord[j + 1] = ord[j];
            j--;
        }
        ord[j + 1] = v;
    }
    for (int r = 0; r < n; r++) {   // r-ter Figurpunkt (nach x) bekommt den r-ten Anker (nach x)
        int dst = order[r];
        int ki = (int)((float)r / n * k);
        int src = ord[ki < k - 1 ? ki : k - 1];
        ax[dst] = px[src];
        ay[dst] = py[src];
        ar[dst] = pr[src];
        acol[dst] = pc[src];
    }
}

void active_set_weather(const dc_weather_t *w)
{
    S.has_wx = w && w->valid;
    if (!S.has_wx) return;
    S.wx_t = w->t;
    S.wx_code = w->code;
    S.wx_day = w->day;
}
