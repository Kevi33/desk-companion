// Einstellungen: gleiche Bedienung und Maße wie SettingsScene.java (Querformat).
#include "scene_settings.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "fmt.h"
#include "gfx_text.h"

#define C_TEXT 0xF4F2EC
#define C_DIM 0x9B9890
#define C_FAINT 0x5F5D58
#define C_CARD 0x101010
#define C_TRACK 0x242424
#define C_WARN 0xE0A03A

static const float M = 14.f, TOP = 64.f, BOTTOM = 26.f, ROW = 52.f, HINT = 30.f;
#define SEND_DELAY 0.45f
#define PENDING_MS 5000
#define HOLD_S 0.45f
#define REPEAT_S 0.11f

typedef struct {
    sval_t v;
    bool active, sent, dirty;
    int rev;
    int64_t until;
} pend_t;

static sm_model_t model;
static struct {
    float W, H;
    settings_send_fn send;
    dc_config_t cfg;
    pend_t pend[SM_ROWS];
    float send_t;
    bool send_armed;
    // Kategorien
    int sel, nav_down;
    char sel_name[48];
    float nav_flash;
    float nav_w, nav_h, panel_x, panel_w, panel_top;
    // sichtbare Zeilen der gewählten Kategorie (Inhaltskoordinaten)
    float row_y[SM_ROWS];
    bool row_vis[SM_ROWS];
    float content_h;
    // Scrollen
    float scroll, vel, bar_a;
    bool dragging, scrolled;
    float down_x, down_y, last_y;
    int64_t last_move, now;
    // −/+ halten
    int hold_row, hold_dir;
    bool repeating;
    float hold_t, rep_t;
    // Auswahlliste
    int pick_row;
    float pick_a, pick_target, pick_scroll, pick_vel;
    bool pick_dragging, multi;
    uint32_t pick_sel;
    int pick_flash;
    float pick_flash_t;
    float card[4], list[4], done[4];   // x0, y0, x1, y1
    bool enabled;
} S = {.W = 800.f, .H = 480.f, .nav_down = -1, .nav_flash = 1.f, .hold_row = -1, .pick_row = -1};

// ------------------------------------------------------------ Werte
static const char *find_char(const char *s, char c)
{
    for (; *s; s++)
        if (*s == c) return s;
    return NULL;
}

static bool same(const sval_t *a, const sval_t *b)
{
    if (a->t == SV_NUM && b->t == SV_NUM) return fabs(a->n - b->n) < 1e-9;
    if (a->t == SV_STR && b->t == SV_STR) return strcmp(a->s, b->s) == 0;
    if (a->t == SV_BOOL && b->t == SV_BOOL) return a->n == b->n;
    if (a->t == SV_LIST && b->t == SV_LIST) return a->mask == b->mask;
    return a->t == SV_NULL && b->t == SV_NULL;
}

static bool pend_live(int i)
{
    pend_t *p = &S.pend[i];
    if (!p->active) return false;
    if (!p->sent || (S.cfg.rev == p->rev && S.now < p->until)) return true;
    p->active = false;
    return false;
}

static const sval_t *value(int i) { return pend_live(i) ? &S.pend[i].v : &model.r[i].val; }

static const sval_t *value_by_path(const char *path)
{
    for (int i = 0; i < model.nr; i++)
        if (strcmp(model.r[i].path, path) == 0) return value(i);
    return NULL;
}

static void set_val(int i, const sval_t *v)
{
    pend_t *p = &S.pend[i];
    p->v = *v;
    p->active = p->dirty = true;
    p->sent = false;
    S.send_t = SEND_DELAY;
    S.send_armed = true;
}

static void json_num(sb_t *s, double v)
{
    if (fabs(v - floor(v)) < 1e-9 && fabs(v) < 2e9) {
        sb_int(s, (long)floor(v));
        return;
    }
    long long t = llround(v * 10000.0);
    if (t < 0) {
        sb_str(s, "-");
        t = -t;
    }
    sb_int(s, (long)(t / 10000));
    int frac = (int)(t % 10000), digits = 4;
    while (digits > 0 && frac % 10 == 0) {
        frac /= 10;
        digits--;
    }
    if (digits == 0) return;
    char d[6];
    for (int k = digits - 1; k >= 0; k--) {
        d[k] = (char)('0' + frac % 10);
        frac /= 10;
    }
    d[digits] = 0;
    sb_str(s, ".");
    sb_str(s, d);
}

static void json_str(sb_t *s, const char *t)
{
    char one[2] = {0, 0};
    sb_str(s, "\"");
    for (; *t; t++) {
        if (*t == '"' || *t == '\\') {
            one[0] = '\\';
            sb_str(s, one);
        } else if ((unsigned char)*t < 0x20) {
            continue;
        }
        one[0] = *t;
        sb_str(s, one);
    }
    sb_str(s, "\"");
}

static void json_val(sb_t *s, int row, const sval_t *v)
{
    switch (v->t) {
        case SV_BOOL: sb_str(s, v->n != 0 ? "true" : "false"); break;
        case SV_NUM: json_num(s, v->n); break;
        case SV_STR: json_str(s, v->s); break;
        case SV_LIST: {
            const sm_row_t *r = &model.r[row];
            sb_str(s, "[");
            bool first = true;
            for (int k = 0; k < r->nopt; k++) {
                if (!(v->mask & (1u << k))) continue;
                if (!first) sb_str(s, ",");
                first = false;
                json_val(s, row, &model.o[r->opt0 + k].v);
            }
            sb_str(s, "]");
            break;
        }
        default: sb_str(s, "null"); break;
    }
}

/** Gesammelte Änderungen als ein Teilupdate senden: {"display":{"brightness":0.5},"palette":"x"}. */
static void flush(void)
{
    S.send_armed = false;
    static char buf[4096];
    sb_t s;
    sb_init(&s, buf, sizeof(buf));
    sb_str(&s, "{");
    bool any = false, done[SM_ROWS] = {false};
    for (int i = 0; i < model.nr; i++) {
        if (!S.pend[i].dirty || done[i]) continue;
        const char *path = model.r[i].path, *dot = find_char(path, '.');
        if (any) sb_str(&s, ",");
        any = true;
        if (!dot) {
            json_str(&s, path);
            sb_str(&s, ":");
            json_val(&s, i, &S.pend[i].v);
            done[i] = true;
            continue;
        }
        char sec[40];
        size_t n = (size_t)(dot - path) < sizeof(sec) - 1 ? (size_t)(dot - path) : sizeof(sec) - 1;
        memcpy(sec, path, n);
        sec[n] = 0;
        json_str(&s, sec);
        sb_str(&s, ":{");
        bool first = true;
        for (int k = i; k < model.nr; k++) {   // alle offenen Einträge desselben Abschnitts
            const char *pk = model.r[k].path;
            if (!S.pend[k].dirty || done[k] || strncmp(pk, sec, n) != 0 || pk[n] != '.') continue;
            if (!first) sb_str(&s, ",");
            first = false;
            json_str(&s, pk + n + 1);
            sb_str(&s, ":");
            json_val(&s, k, &S.pend[k].v);
            done[k] = true;
        }
        sb_str(&s, "}");
    }
    sb_str(&s, "}");
    if (!any) return;
    for (int i = 0; i < model.nr; i++) {
        if (!S.pend[i].dirty) continue;
        S.pend[i].dirty = false;
        S.pend[i].sent = true;
        S.pend[i].rev = S.cfg.rev;
        S.pend[i].until = S.now + PENDING_MS;
    }
    if (S.send) S.send(buf);
}

static double num_of(const sval_t *v) { return v->t == SV_NUM || v->t == SV_BOOL ? v->n : 0.0; }

static bool is_int(const sm_row_t *r) { return r->step >= 1 && r->min == floor(r->min) && r->max == floor(r->max); }

static int minutes(const char *hhmm)
{
    const char *c = find_char(hhmm, ':');
    if (!c) return 0;
    int h = 0, m = 0;
    for (const char *p = hhmm; p < c; p++)
        if (*p >= '0' && *p <= '9') h = h * 10 + (*p - '0');
    for (const char *p = c + 1; *p; p++)
        if (*p >= '0' && *p <= '9') m = m * 10 + (*p - '0');
    return h * 60 + m;
}

static void step_num(int i, int dir)
{
    const sm_row_t *r = &model.r[i];
    sval_t nv = {0};
    if (r->kind == SK_TIME) {
        const sval_t *v = value(i);
        int m = minutes(v->t == SV_STR ? v->s : "0:00");
        int st = r->step < 1 ? 1 : (int)r->step;
        m = (((int)lroundf((m + dir * st) / (float)st) * st) % 1440 + 1440) % 1440;
        nv.t = SV_STR;
        sb_t s;
        sb_init(&s, nv.s, sizeof(nv.s));
        sb_two(&s, m / 60);
        sb_str(&s, ":");
        sb_two(&s, m % 60);
        set_val(i, &nv);
        return;
    }
    double v = num_of(value(i));
    double x = round((v + dir * r->step) / r->step) * r->step;
    x = fmax(r->min, fmin(r->max, x));
    if (fabs(x - v) < 1e-9) return;
    nv.t = SV_NUM;
    nv.n = is_int(r) ? round(x) : round(x * 10000.0) / 10000.0;
    set_val(i, &nv);
}

static void d2(sb_t *s, double v)
{
    long t = lround(v * 100.0);
    sb_int(s, t / 100);
    sb_str(s, ",");
    long f = labs(t % 100);
    sb_two(s, (int)f);
}

static void fmt_num(sb_t *s, const sm_row_t *r, double v)
{
    const char *f = r->fmt;
    if (!strcmp(f, "pct")) {
        sb_int(s, lround(v * 100));
        sb_str(s, " %");
        return;
    }
    if (!strcmp(f, "pct100")) {
        sb_int(s, lround(v));
        sb_str(s, " %");
        return;
    }
    if (!strcmp(f, "s") && v >= 120 && r->step >= 60) {
        sb_int(s, lround(v / 60));
        sb_str(s, " min");
        return;
    }
    if (r->step >= 1) sb_int(s, lround(v));
    else if (r->step >= 0.1 - 1e-9) sb_d1(s, v);
    else d2(s, v);
    if (!strcmp(f, "x")) sb_str(s, " ×");
    else if (!strcmp(f, "min")) sb_str(s, " min");
    else if (!strcmp(f, "ms")) sb_str(s, " ms");
    else if (!strcmp(f, "s")) sb_str(s, " s");
    else if (!strcmp(f, "mbs")) sb_str(s, " MB/s");
}

static int opt_index(int i, const sval_t *v)
{
    const sm_row_t *r = &model.r[i];
    for (int k = 0; k < r->nopt; k++)
        if (same(&model.o[r->opt0 + k].v, v)) return k;
    return -1;
}

static void shown(char *out, int cap, int i)
{
    const sm_row_t *r = &model.r[i];
    const sval_t *v = value(i);
    sb_t s;
    sb_init(&s, out, cap);
    if (v->t == SV_NULL) {
        sb_str(&s, "–");
        return;
    }
    if (r->kind == SK_NUM) {
        fmt_num(&s, r, num_of(v));
        return;
    }
    if (r->kind == SK_TIME) {
        sb_str(&s, v->t == SV_STR ? v->s : "–");
        return;
    }
    if (r->kind == SK_SUBSET) {
        int n = 0, one = -1;
        for (int k = 0; k < r->nopt; k++)
            if (v->mask & (1u << k)) {
                n++;
                one = k;
            }
        if (n == 0) sb_str(&s, "keine");
        else if (n == r->nopt) sb_str(&s, "alle");
        else if (n == 1) sb_str(&s, model.o[r->opt0 + one].name);
        else {
            sb_int(&s, n);
            sb_str(&s, " von ");
            sb_int(&s, r->nopt);
        }
        return;
    }
    int k = opt_index(i, v);
    if (k >= 0) sb_str(&s, model.o[r->opt0 + k].name);
    else if (v->t == SV_STR) sb_str(&s, v->s);
    else if (v->t == SV_BOOL) sb_str(&s, v->n != 0 ? "true" : "false");
    else json_num(&s, v->n);
}

// ------------------------------------------------------------ Aufbau
void settings_init(int w, int h, settings_send_fn send)
{
    S.W = (float)w;
    S.H = (float)h;
    S.send = send;
}

void settings_set_config(const dc_config_t *c) { S.cfg = *c; }

static void close_picker(bool commit);
static void stop_hold(void)
{
    S.hold_row = -1;
    S.repeating = false;
}

void settings_set_model(const sm_model_t *m)
{
    // offene Änderungen hängen an Zeilenpfaden: über den Neuaufbau retten
    static pend_t old[SM_ROWS];
    static char old_path[SM_ROWS][40];
    int n_old = model.nr;
    memcpy(old, S.pend, sizeof(old));
    for (int i = 0; i < n_old; i++) memcpy(old_path[i], model.r[i].path, 40);
    model = *m;
    memset(S.pend, 0, sizeof(S.pend));
    for (int i = 0; i < model.nr; i++)
        for (int k = 0; k < n_old; k++)
            if (old[k].active && strcmp(old_path[k], model.r[i].path) == 0) S.pend[i] = old[k];
    // gewählte Kategorie über Neuaufbau (neue Revision) hinweg behalten
    S.sel = 0;
    for (int i = 0; i < model.ng; i++)
        if (strcmp(model.g[i].name, S.sel_name) == 0) S.sel = i;
    if (model.ng > 0) memcpy(S.sel_name, model.g[S.sel].name, sizeof(S.sel_name));
    if (S.pick_row >= model.nr) S.pick_row = -1;
    if (S.hold_row >= model.nr) stop_hold();
}

static const sm_group_t *current(void) { return S.sel >= 0 && S.sel < model.ng ? &model.g[S.sel] : NULL; }

static float view_h(void) { return S.H - BOTTOM - S.panel_top; }
static float max_scroll(void) { return fmaxf(0.f, S.content_h - view_h()); }

static void clamp_scroll(void)
{
    float max = max_scroll();
    if (S.scroll < 0.f) {
        S.scroll = 0.f;
        S.vel = 0.f;
    } else if (S.scroll > max) {
        S.scroll = max;
        S.vel = 0.f;
    }
}

/** Geometrie und sichtbare Zeilen der gewählten Kategorie (billig, läuft jedes Bild). */
static void layout(void)
{
    int n = model.ng;
    S.nav_w = fminf(176.f, S.W * 0.21f);
    S.nav_h = n > 0 ? fminf(46.f, (S.H - TOP - BOTTOM) / n) : 46.f;
    S.panel_x = M + S.nav_w + 10.f;
    S.panel_w = S.W - M - S.panel_x;
    S.panel_top = TOP;
    float y = 0.f;
    const sm_group_t *g = current();
    if (g) {
        if (g->hint[0]) y += HINT;
        for (int i = g->first; i < g->first + g->n; i++) {
            const sm_row_t *r = &model.r[i];
            const sval_t *dv = r->has_dep ? value_by_path(r->dep_path) : NULL;
            S.row_vis[i] = !r->has_dep || !dv || same(dv, &r->dep_val);
            if (!S.row_vis[i]) continue;
            S.row_y[i] = y;
            y += ROW;
        }
    }
    S.content_h = y + 10.f;
    clamp_scroll();
}

static void select_group(int i)
{
    if (i < 0 || i >= model.ng || i == S.sel) return;
    close_picker(true);
    stop_hold();
    S.sel = i;
    memcpy(S.sel_name, model.g[i].name, sizeof(S.sel_name));
    S.scroll = S.vel = 0.f;
    S.nav_flash = 0.f;
    layout();
}

static int nav_at(float x, float y)
{
    if (x < M - 6.f || x > M + S.nav_w + 4.f || y < TOP) return -1;
    int i = (int)((y - TOP) / S.nav_h);
    return i < model.ng ? i : -1;
}

static int row_at(float x, float y)
{
    const sm_group_t *g = current();
    if (!g || y < S.panel_top || y > S.H - BOTTOM || x < S.panel_x - 4.f) return -1;
    float cy = y - S.panel_top + S.scroll;
    for (int i = g->first; i < g->first + g->n; i++)
        if (S.row_vis[i] && cy >= S.row_y[i] && cy < S.row_y[i] + ROW) return i;
    return -1;
}

/** −1 = Minus, +1 = Plus, 0 = daneben. */
static int button_at(float x)
{
    float plus_x = S.panel_x + S.panel_w - 26.f, minus_x = plus_x - 122.f;
    if (fabsf(x - plus_x) < 34.f) return 1;
    if (fabsf(x - minus_x) < 34.f) return -1;
    return 0;
}

// ------------------------------------------------------------ Auswahlliste
static bool in_rect(const float *r, float x, float y) { return x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]; }

static void layout_picker(int i)
{
    int n = model.r[i].nopt;
    float pw = fminf(S.W - 48.f, 470.f), footer = S.multi ? 58.f : 0.f, max_h = S.H - 36.f;
    float list_h = fminf(n * ROW, max_h - 58.f - footer - 8.f), ch = 58.f + list_h + 8.f + footer;
    float x = (S.W - pw) / 2.f, y = (S.H - ch) / 2.f;
    S.card[0] = x;
    S.card[1] = y;
    S.card[2] = x + pw;
    S.card[3] = y + ch;
    S.list[0] = x;
    S.list[1] = y + 58.f;
    S.list[2] = x + pw;
    S.list[3] = y + 58.f + list_h;
    S.done[0] = x + pw - 132.f;
    S.done[1] = S.card[3] - 50.f;
    S.done[2] = x + pw - 14.f;
    S.done[3] = S.card[3] - 12.f;
}

static void clamp_pick(void)
{
    float max = S.pick_row < 0 ? 0.f : fmaxf(0.f, model.r[S.pick_row].nopt * ROW - (S.list[3] - S.list[1]));
    if (S.pick_scroll < 0.f) {
        S.pick_scroll = 0.f;
        S.pick_vel = 0.f;
    } else if (S.pick_scroll > max) {
        S.pick_scroll = max;
        S.pick_vel = 0.f;
    }
}

static int selected_index(int i)
{
    if (S.multi) return -1;
    return opt_index(i, value(i));
}

static void open_picker(int i)
{
    S.pick_row = i;
    S.pick_target = 1.f;
    S.pick_flash = -1;
    S.multi = model.r[i].kind == SK_SUBSET;
    const sval_t *v = value(i);
    S.pick_sel = S.multi && v->t == SV_LIST ? v->mask : 0;
    layout_picker(i);
    int sel = selected_index(i);   // gewählten Eintrag in Sicht scrollen
    S.pick_scroll = sel >= 0 ? sel * ROW - ((S.list[3] - S.list[1]) - ROW) / 2.f : 0.f;
    clamp_pick();
    S.pick_vel = 0.f;
}

static void close_picker(bool commit)
{
    int i = S.pick_row;
    if (commit && i >= 0 && S.multi) {
        sval_t v = {.t = SV_LIST, .mask = S.pick_sel};
        if (!same(&v, value(i))) set_val(i, &v);
    }
    S.pick_target = 0.f;
}

bool settings_overlay_open(void) { return S.pick_row >= 0 && S.pick_target > 0.f; }

static void picker_tap(float x, float y)
{
    int i = S.pick_row;
    if (i < 0) return;
    if (!in_rect(S.card, x, y) || (S.multi && in_rect(S.done, x, y))) {   // daneben oder „Fertig“
        close_picker(true);
        return;
    }
    if (!in_rect(S.list, x, y)) return;
    int k = (int)((y - S.list[1] + S.pick_scroll) / ROW);
    const sm_row_t *r = &model.r[i];
    if (k < 0 || k >= r->nopt) return;
    S.pick_flash = k;
    S.pick_flash_t = 0.f;
    if (S.multi) {
        S.pick_sel ^= 1u << k;
    } else {
        if (!same(&model.o[r->opt0 + k].v, value(i))) set_val(i, &model.o[r->opt0 + k].v);
        close_picker(false);
    }
}

// ------------------------------------------------------------ Touch
void settings_down(float x, float y, int64_t now_ms)
{
    S.now = now_ms;
    S.down_x = x;
    S.down_y = y;
    S.last_y = y;
    S.last_move = now_ms;
    S.scrolled = S.dragging = S.repeating = false;
    if (settings_overlay_open()) {
        S.pick_vel = 0.f;
        S.pick_dragging = false;
        return;
    }
    S.vel = 0.f;
    S.nav_down = nav_at(x, y);
    int r = S.nav_down >= 0 ? -1 : row_at(x, y);
    if (r >= 0 && S.enabled && (model.r[r].kind == SK_NUM || model.r[r].kind == SK_TIME)) {
        int dir = button_at(x);
        if (dir != 0) {
            S.hold_row = r;
            S.hold_dir = dir;
            S.hold_t = 0.f;
        }
    }
}

bool settings_move(float x, float y, int64_t now_ms)
{
    S.now = now_ms;
    float dy = y - S.last_y, dts = fmaxf(0.008f, (now_ms - S.last_move) / 1000.f);
    if (settings_overlay_open()) {
        if (!S.pick_dragging && fabsf(y - S.down_y) > 10.f && in_rect(S.list, S.down_x, S.down_y)) S.pick_dragging = true;
        if (S.pick_dragging) {
            S.pick_scroll -= dy;
            S.pick_vel = 0.6f * S.pick_vel + 0.4f * (-dy / dts);
            clamp_pick();
        }
        S.last_y = y;
        S.last_move = now_ms;
        return true;
    }
    if (S.repeating) return true;
    if (!S.dragging && fabsf(y - S.down_y) > 10.f && fabsf(y - S.down_y) > fabsf(x - S.down_x)) {
        S.dragging = S.scrolled = true;
        stop_hold();
    }
    if (hypotf(x - S.down_x, y - S.down_y) > 14.f) {
        S.scrolled = true;
        stop_hold();
    }
    S.last_y = y;
    S.last_move = now_ms;
    if (S.dragging) {
        S.scroll -= dy;
        S.vel = 0.6f * S.vel + 0.4f * (-dy / dts);
        clamp_scroll();
        S.bar_a = 1.f;
        return true;
    }
    return false;
}

void settings_up(float x, float y, int64_t now_ms)
{
    S.now = now_ms;
    bool was_repeating = S.repeating;
    stop_hold();
    if (settings_overlay_open()) {
        if (S.pick_dragging) {
            S.pick_dragging = false;
            if (now_ms - S.last_move > 80) S.pick_vel = 0.f;
            return;
        }
        picker_tap(x, y);
        return;
    }
    if (S.dragging) {
        S.dragging = false;
        if (now_ms - S.last_move > 80) S.vel = 0.f;   // Finger stand still: kein Schwung
        return;
    }
    if (S.scrolled || was_repeating) return;
    if (S.nav_down >= 0) {
        if (nav_at(x, y) == S.nav_down) select_group(S.nav_down);   // Kategorien gehen auch ohne Verbindung
        S.nav_down = -1;
        return;
    }
    if (!S.enabled) return;
    int i = row_at(x, y);
    if (i < 0) return;
    const sm_row_t *r = &model.r[i];
    if (r->kind == SK_BOOL) {
        const sval_t *v = value(i);
        sval_t nv = {.t = SV_BOOL, .n = (v->t == SV_BOOL && v->n != 0) ? 0 : 1};
        set_val(i, &nv);
    } else if (r->kind == SK_NUM || r->kind == SK_TIME) {
        int dir = button_at(x);
        if (dir != 0) step_num(i, dir);
    } else {
        open_picker(i);
    }
}

void settings_cancel(void)
{
    stop_hold();
    S.nav_down = -1;
    S.dragging = S.pick_dragging = false;
}

void settings_reset(void)
{
    close_picker(true);
    S.pick_a = 0.f;
    S.pick_row = -1;
    stop_hold();
    if (S.send_armed) flush();
    S.dragging = false;
}

// ------------------------------------------------------------ Zeichnen
static float fit_text(gfx_buf_t *b, float x, float y, const char *s, float size, bool bold, uint32_t col, float al,
                      gfx_align_t align, float maxw)
{
    char buf[128];
    gfx_text_fit(buf, sizeof(buf), "", s, size, bold, maxw);
    return gfx_text(b, x, y, buf, size, bold, col, al, align);
}

static void draw_nav(gfx_buf_t *b)
{
    uint32_t acc = S.cfg.accent;
    for (int i = 0; i < model.ng; i++) {
        bool on = i == S.sel, press = i == S.nav_down && !S.scrolled;
        float y = TOP + i * S.nav_h;
        if (on || press) gfx_round_rect(b, M, y + 2.f, M + S.nav_w, y + S.nav_h - 2.f, 10.f, on ? 0x1A1A1A : 0x121212, 1.f);
        if (on) {
            float k = 1.f - S.nav_flash;
            if (k > 0.f) gfx_round_rect(b, M, y + 2.f, M + S.nav_w, y + S.nav_h - 2.f, 10.f, acc, 0.25f * k);
            float bh = fminf(18.f, S.nav_h - 16.f);
            gfx_round_rect(b, M + 4.f, y + S.nav_h / 2.f - bh / 2.f, M + 7.5f, y + S.nav_h / 2.f + bh / 2.f, 1.75f,
                           S.enabled ? acc : C_FAINT, 1.f);
        }
        float ts = fminf(17.f, S.nav_h * 0.42f);
        fit_text(b, M + 18.f, y + S.nav_h / 2.f + ts * 0.36f, model.g[i].name, ts, false, on ? C_TEXT : C_DIM, 1.f,
                 GFX_LEFT, S.nav_w - 26.f);
    }
    gfx_rect(b, M + S.nav_w + 4.5f, TOP + 4.f, M + S.nav_w + 5.5f, S.H - BOTTOM - 4.f, 0x1C1C1C, 1.f);
}

static void round_button(gfx_buf_t *b, float cx, float cy, bool plus, bool active)
{
    gfx_dot_a(b, cx, cy, 17.f, active ? gfx_shade(S.cfg.accent, 0.55f) : C_TRACK, 1.f);
    uint32_t c = S.enabled ? C_TEXT : C_FAINT;
    gfx_line(b, cx - 7.f, cy, cx + 7.f, cy, 2.6f, c, 1.f);
    if (plus) gfx_line(b, cx, cy - 7.f, cx, cy + 7.f, 2.6f, c, 1.f);
}

/** Eine Zeile in die Ansicht v (Inhaltskoordinaten minus Scroll). */
static void draw_row(gfx_buf_t *v, int i, float x, float w, bool first)
{
    const sm_row_t *r = &model.r[i];
    float top = S.row_y[i] - S.scroll, cy = top + ROW / 2.f, right = x + w;
    if (!first) gfx_rect(v, x + 16.f, top - 0.5f, x + w - 16.f, top + 0.5f, 0x1E1E1E, 1.f);
    bool pend = pend_live(i);
    uint32_t val_col = !S.enabled ? C_FAINT : pend ? C_DIM : C_TEXT;
    float label_max;
    char buf[96];
    if (r->kind == SK_BOOL) {
        const sval_t *vv = value(i);
        bool on = vv->t == SV_BOOL && vv->n != 0;
        float sw = 50.f, sh = 28.f, sx = right - 16.f - sw, sy = cy - sh / 2.f;
        if (on && S.enabled) gfx_round_rect(v, sx, sy, sx + sw, sy + sh, sh / 2.f, S.cfg.accent, pend ? 0.55f : 1.f);
        else gfx_round_rect(v, sx, sy, sx + sw, sy + sh, sh / 2.f, C_TRACK, 1.f);
        gfx_dot_a(v, on ? sx + sw - sh / 2.f : sx + sh / 2.f, cy, sh / 2.f - 4.f, S.enabled ? C_TEXT : C_FAINT, 1.f);
        label_max = sx - x - 32.f;
    } else if (r->kind == SK_NUM || r->kind == SK_TIME) {
        float plus_x = right - 26.f, minus_x = plus_x - 122.f;
        bool hold = S.hold_row == i && S.repeating;
        round_button(v, minus_x, cy, false, hold && S.hold_dir < 0);
        round_button(v, plus_x, cy, true, hold && S.hold_dir > 0);
        shown(buf, sizeof(buf), i);
        fit_text(v, (minus_x + plus_x) / 2.f, cy + 6.f, buf, 16.f, true, val_col, 1.f, GFX_CENTER, 80.f);
        label_max = minus_x - 20.f - x - 16.f - 8.f;
    } else {
        // Auswahl: Wert + Pfeil (Palette mit Farbpunkten)
        float chev = right - 18.f;
        uint32_t lc = S.enabled ? S.cfg.accent : C_FAINT;
        gfx_line(v, chev - 4.f, cy - 6.f, chev + 2.f, cy, 2.2f, lc, S.enabled ? 0.9f : 1.f);
        gfx_line(v, chev + 2.f, cy, chev - 4.f, cy + 6.f, 2.2f, lc, S.enabled ? 0.9f : 1.f);
        shown(buf, sizeof(buf), i);
        float tx = chev - 14.f;
        float tw = fit_text(v, tx, cy + 5.f, buf, 15.f, false, val_col, 1.f, GFX_RIGHT, w * 0.42f);
        float left = tx - tw;
        if (r->kind == SK_PALETTE) {
            int k = opt_index(i, value(i));
            if (k >= 0) {
                const sm_opt_t *o = &model.o[r->opt0 + k];
                left -= 6.f;
                for (int q = o->ncols - 1; q >= 0; q--) {
                    left -= 14.f;
                    gfx_dot_a(v, left + 6.f, cy, 5.5f, S.enabled ? o->cols[q] : gfx_shade(o->cols[q], 0.4f), 1.f);
                }
                left -= 4.f;
            }
        }
        label_max = left - x - 16.f - 12.f;
    }
    fit_text(v, x + 16.f, cy + 6.f, r->label, 16.f, false, S.enabled ? C_TEXT : C_FAINT, 1.f, GFX_LEFT,
             fmaxf(40.f, label_max));
}

static void draw_panel(gfx_buf_t *b)
{
    int top = (int)S.panel_top, bot = (int)(S.H - BOTTOM);
    gfx_buf_t v = {b->px + (size_t)top * b->w, b->w, bot - top};   // Ansicht schneidet oben und unten ab
    float x = S.panel_x, w = S.panel_w, vis_top = S.scroll - 4.f, vis_bot = S.scroll + view_h() + 4.f;
    const sm_group_t *g = current();
    if (!g) {
        gfx_text(&v, x + 6.f, 30.f, "Noch keine Einstellungen von der Bridge.", 15.f, false, C_FAINT, 1.f, GFX_LEFT);
        return;
    }
    if (g->hint[0] && vis_top < HINT)
        fit_text(&v, x + 6.f, HINT - 11.f - S.scroll, g->hint, 13.f, false, S.enabled ? C_DIM : C_FAINT, 1.f, GFX_LEFT,
                 w - 12.f);
    // eine Karte über alle sichtbaren Zeilen der Kategorie
    float c0 = -1.f, c1 = -1.f;
    for (int i = g->first; i < g->first + g->n; i++) {
        if (!S.row_vis[i]) continue;
        if (c0 < 0.f) c0 = S.row_y[i];
        c1 = S.row_y[i] + ROW;
    }
    if (c0 >= 0.f) gfx_round_rect(&v, x, c0 - S.scroll, x + w, c1 - S.scroll, 14.f, C_CARD, 1.f);
    bool first = true;
    for (int i = g->first; i < g->first + g->n; i++) {
        if (!S.row_vis[i]) continue;
        if (S.row_y[i] + ROW >= vis_top && S.row_y[i] <= vis_bot) draw_row(&v, i, x, w, first);
        first = false;
    }
}

static void draw_picker(gfx_buf_t *b)
{
    int i = S.pick_row;
    if (i < 0) return;
    const sm_row_t *r = &model.r[i];
    layout_picker(i);
    float a = fminf(1.f, S.pick_a), dy = (1.f - a) * 24.f;
    uint32_t acc = S.cfg.accent;
    // Hintergrund abdunkeln
    gfx_rect(b, 0.f, 0.f, S.W, S.H, 0x000000, 0.68f * a);
    float cx0 = S.card[0], cy0 = S.card[1] + dy, cx1 = S.card[2], cy1 = S.card[3] + dy;
    gfx_round_rect(b, cx0, cy0, cx1, cy1, 18.f, 0x2A2A2A, a);
    gfx_round_rect(b, cx0 + 1.f, cy0 + 1.f, cx1 - 1.f, cy1 - 1.f, 17.f, 0x181818, a);
    fit_text(b, cx0 + 20.f, cy0 + 37.f, r->label, 19.f, false, C_TEXT, a, GFX_LEFT, (cx1 - cx0) - 40.f);
    if (S.multi) gfx_text(b, cx1 - 20.f, cy0 + 36.f, "mehrere möglich", 13.f, false, C_DIM, a, GFX_RIGHT);
    float lt = S.list[1] + dy, lb = S.list[3] + dy;
    gfx_rect(b, cx0, lt - 1.5f, cx1, lt - 0.5f, 0x242424, a);
    // Optionen in einer Ansicht, die oben und unten abschneidet
    int vt = (int)fmaxf(0.f, lt), vb = (int)fminf(S.H, lb);
    if (vb > vt) {
        gfx_buf_t v = {b->px + (size_t)vt * b->w, b->w, vb - vt};
        float off = lt - vt;   // Bruchteil oben
        int sel = selected_index(i);
        for (int k = 0; k < r->nopt; k++) {
            float ty = off + k * ROW - S.pick_scroll;
            if (ty + ROW < 0.f || ty > v.h) continue;
            float cy = ty + ROW / 2.f;
            bool on = S.multi ? (S.pick_sel >> k) & 1u : k == sel;
            if (k == S.pick_flash && S.pick_flash_t < 0.3f)
                gfx_rect(&v, S.list[0], ty, S.list[2], ty + ROW, acc, 0.22f * (1.f - S.pick_flash_t / 0.3f) * a);
            float mx = S.list[0] + 30.f;
            if (S.multi) {
                if (on) {
                    gfx_round_rect(&v, mx - 10.f, cy - 10.f, mx + 10.f, cy + 10.f, 5.f, acc, a);
                    gfx_line(&v, mx - 5.f, cy, mx - 1.5f, cy + 4.f, 2.6f, 0x101010, a);
                    gfx_line(&v, mx - 1.5f, cy + 4.f, mx + 5.5f, cy - 4.5f, 2.6f, 0x101010, a);
                } else {
                    gfx_round_rect(&v, mx - 11.f, cy - 11.f, mx + 11.f, cy + 11.f, 6.f, C_FAINT, a);
                    gfx_round_rect(&v, mx - 9.f, cy - 9.f, mx + 9.f, cy + 9.f, 4.f, 0x181818, a);
                }
            } else {
                gfx_dot_a(&v, mx, cy, 11.f, on ? acc : C_FAINT, a);
                gfx_dot_a(&v, mx, cy, 9.f, 0x181818, a);
                if (on) gfx_dot_a(&v, mx, cy, 5.5f, acc, a);
            }
            float tx = mx + 24.f;
            const sm_opt_t *o = &model.o[r->opt0 + k];
            if (r->kind == SK_PALETTE && o->ncols > 0) {
                for (int q = 0; q < o->ncols; q++) {
                    gfx_dot_a(&v, tx + 6.f, cy, 6.f, o->cols[q], a);
                    tx += 16.f;
                }
                tx += 8.f;
            }
            fit_text(&v, tx, cy + 6.f, o->name, 17.f, false, on ? C_TEXT : C_DIM, a, GFX_LEFT, S.list[2] - tx - 16.f);
            if (k > 0) gfx_rect(&v, tx, ty - 0.5f, S.list[2] - 16.f, ty + 0.5f, 0x202020, a);
        }
        // Scroll-Hinweis, wenn die Liste länger ist
        float lh = S.list[3] - S.list[1], max = fmaxf(0.f, r->nopt * ROW - lh);
        if (max > 0.f) {
            float bh = fmaxf(24.f, lh * lh / (r->nopt * ROW)), by = off + (lh - bh) * (S.pick_scroll / max);
            gfx_round_rect(&v, S.list[2] - 6.f, by, S.list[2] - 3.f, by + bh, 1.5f, C_DIM, 0.6f * a);
        }
    }
    if (S.multi) {
        gfx_round_rect(b, S.done[0], S.done[1] + dy, S.done[2], S.done[3] + dy, 19.f, acc, a);
        gfx_text(b, (S.done[0] + S.done[2]) / 2.f, (S.done[1] + S.done[3]) / 2.f + dy + 6.f, "Fertig", 16.f, true,
                 gfx_luma(acc) > 0.55f ? 0x101010 : C_TEXT, a, GFX_CENTER);
    }
}

void settings_draw(gfx_buf_t *b, float dt, bool connected, int64_t now_ms)
{
    S.now = now_ms;
    S.enabled = connected && model.valid;
    if (S.send_armed) {   // gesammelte Änderungen nach kurzer Pause senden
        S.send_t -= dt;
        if (S.send_t <= 0.f) flush();
    }
    if (S.hold_row >= 0) {   // −/+ gedrückt halten wiederholt
        S.hold_t += dt;
        if (!S.repeating && S.hold_t >= HOLD_S) {
            S.repeating = true;
            S.rep_t = 0.f;
            step_num(S.hold_row, S.hold_dir);
        } else if (S.repeating) {
            S.rep_t += dt;
            while (S.rep_t >= REPEAT_S && S.hold_row >= 0) {
                S.rep_t -= REPEAT_S;
                step_num(S.hold_row, S.hold_dir);
            }
        }
    }
    if (!S.dragging && fabsf(S.vel) > 1.f) {   // Schwung
        S.scroll += S.vel * dt;
        S.vel *= expf(-4.f * dt);
        clamp_scroll();
        S.bar_a = 1.f;
    }
    S.bar_a = fmaxf(0.f, S.bar_a - dt * 0.8f);
    if (S.pick_row >= 0 && !S.pick_dragging && fabsf(S.pick_vel) > 1.f) {
        S.pick_scroll += S.pick_vel * dt;
        S.pick_vel *= expf(-4.f * dt);
        clamp_pick();
    }
    S.pick_a += (S.pick_target - S.pick_a) * fminf(1.f, dt * 16.f);
    if (S.pick_target == 0.f && S.pick_a < 0.02f) {
        S.pick_a = 0.f;
        S.pick_row = -1;
    }
    S.pick_flash_t += dt;
    S.nav_flash = fminf(1.f, S.nav_flash + dt * 3.f);
    layout();   // Sichtbarkeit hängt von Werten ab (auch von vorläufigen)

    draw_panel(b);
    gfx_text(b, M + 8.f, 44.f, "Einstellungen", 24.f, false, C_TEXT, 1.f, GFX_LEFT);
    const char *hint = !connected ? "nicht verbunden – nur mit PC änderbar"
                       : !model.valid ? "Bridge neu starten, dann geht's"
                                      : "wirkt sofort · auch im Browser";
    gfx_text(b, S.W - M - 4.f, 42.f, hint, 14.f, false, S.enabled ? C_DIM : C_WARN, 1.f, GFX_RIGHT);
    draw_nav(b);
    float max = max_scroll();
    if (max > 0.f) {   // Scrollbalken
        float vh = view_h(), bh = fmaxf(30.f, vh * vh / S.content_h), by = S.panel_top + (vh - bh) * (S.scroll / max);
        gfx_round_rect(b, S.W - 6.f, by, S.W - 3.f, by + bh, 1.5f, C_DIM, 0.25f + 0.5f * S.bar_a);
    }
    if (S.pick_row >= 0 && S.pick_a > 0.01f) draw_picker(b);
}
