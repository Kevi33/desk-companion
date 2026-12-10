// Clip schneiden: gleiche Bedienung und Maße wie ClipScene.java (Querformat).
#include "scene_clip.h"
#include <math.h>
#include <string.h>
#include "fmt.h"
#include "gfx_text.h"

#define C_TEXT 0xF4F2EC
#define C_DIM 0x9B9890
#define C_FAINT 0x5F5D58
#define C_CARD 0x101010
#define C_TRACK 0x242424
#define C_BAD 0xD4483B
#define MAX_CUTS 32
#define MIN_LEN_MS 150

static const float M = 22.f;
enum { NONE, H_START, H_END, NEW_CUT, WAVE_TAP, BUTTON };

typedef struct {
    float x0, y0, x1, y1;
} rect_t;

static struct {
    float W, H, t;
    clip_send_fn send;
    dc_config_t cfg;
    dc_clip_t clip;
    char clip_id[24];
    int start, end;
    int cuts[MAX_CUTS][2], ncuts;
    bool cut_mode, use_voice, playing;
    char last_voice[8];
    int play_pos;
    int drag, cut_from, cut_to, pressed;
    float down_x, down_y;
    float confirm_until;
    char hint[96];
    float hint_t;
    rect_t wave, btn[7];   // 0–4 untere Reihe, 5 = „Anfang“, 6 = „Ende“
} C = {.W = 800.f, .H = 480.f, .play_pos = -1, .pressed = -1, .cut_from = -1, .cut_to = -1, .hint_t = 99.f};

static bool in(const rect_t *r, float x, float y) { return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1; }

static void show(const char *s)
{
    sb_t b;
    sb_init(&b, C.hint, sizeof(C.hint));
    sb_str(&b, s);
    C.hint_t = 0.f;
}

/** "1,2 s" */
static void sec(sb_t *s, int ms)
{
    sb_d1(s, ms / 1000.0);
    sb_str(s, " s");
}

void clip_init(int w, int h, clip_send_fn send)
{
    C.W = (float)w;
    C.H = (float)h;
    C.send = send;
    strcpy(C.last_voice, "none");
}

void clip_set_config(const dc_config_t *c) { C.cfg = *c; }

bool clip_active(void) { return C.clip.valid; }

void clip_live(bool play, int pos)
{
    C.playing = play;
    C.play_pos = play ? pos : -1;
}

void clip_set(const dc_clip_t *c)
{
    C.clip = *c;
    if (!c->valid) {
        C.clip_id[0] = 0;
        return;
    }
    if (strcmp(c->id, C.clip_id) != 0) {
        memcpy(C.clip_id, c->id, sizeof(C.clip_id));
        C.start = 0;
        C.end = c->dur;
        C.ncuts = 0;
        C.cut_mode = C.use_voice = C.playing = false;
        C.play_pos = -1;
        C.confirm_until = 0.f;
        show("Griffe ziehen · Tippen spielt am PC ab");
    }
    bool ready = strcmp(c->voice, "ready") == 0;
    if (!ready) C.use_voice = false;
    if (ready && strcmp(C.last_voice, "busy") == 0) {
        C.use_voice = true;   // gerade fertig geworden: gleich die Stimm-Version zeigen
        show("Nur Stimme fertig – Abspielen zum Anhören");
    }
    if (strcmp(c->voice, "error") == 0 && strcmp(C.last_voice, "error") != 0) show("KI-Stimme hat nicht geklappt");
    memcpy(C.last_voice, c->voice, sizeof(C.last_voice));
}

// ------------------------------------------------------------ Geometrie
static void layout(void)
{
    C.wave = (rect_t){M, 74.f, C.W - M, C.H - 150.f};
    float pw = 128.f;
    C.btn[5] = (rect_t){C.W / 2.f - pw - 8.f, 16.f, C.W / 2.f - 8.f, 56.f};
    C.btn[6] = (rect_t){C.W / 2.f + 8.f, 16.f, C.W / 2.f + pw + 8.f, 56.f};
    float by = C.H - 92.f, bh = 64.f, gap = 10.f, bw = (C.W - 2 * M - gap * 4) / 5.f;
    for (int i = 0; i < 5; i++) {
        float x = M + i * (bw + gap);
        C.btn[i] = (rect_t){x, by, x + bw, by + bh};
    }
}

static float x_of(int ms)
{
    int d = C.clip.dur > 1 ? C.clip.dur : 1;
    int v = ms < 0 ? 0 : (ms > C.clip.dur ? C.clip.dur : ms);
    return C.wave.x0 + (C.wave.x1 - C.wave.x0) * v / (float)d;
}

static int ms_of(float x)
{
    float f = (x - C.wave.x0) / (C.wave.x1 - C.wave.x0);
    return (int)lroundf(fmaxf(0.f, fminf(1.f, f)) * C.clip.dur);
}

static bool in_cut(int ms)
{
    for (int i = 0; i < C.ncuts; i++)
        if (ms >= C.cuts[i][0] && ms <= C.cuts[i][1]) return true;
    return false;
}

static int kept_ms(void)
{
    // Schnitte innerhalb der Auswahl abziehen (überlappende zusammengefasst)
    int idx[MAX_CUTS];
    for (int i = 0; i < C.ncuts; i++) idx[i] = i;
    for (int i = 1; i < C.ncuts; i++)
        for (int k = i; k > 0 && C.cuts[idx[k]][0] < C.cuts[idx[k - 1]][0]; k--) {
            int tmp = idx[k];
            idx[k] = idx[k - 1];
            idx[k - 1] = tmp;
        }
    int kept = C.end - C.start, last_end = C.start;
    for (int i = 0; i < C.ncuts; i++) {
        int a = C.cuts[idx[i]][0] > last_end ? C.cuts[idx[i]][0] : last_end;
        int b = C.cuts[idx[i]][1] < C.end ? C.cuts[idx[i]][1] : C.end;
        if (b > a) {
            kept -= b - a;
            last_end = b;
        }
    }
    return kept > 0 ? kept : 0;
}

static const char *edit_json(int from)
{
    static char buf[1024];
    sb_t s;
    sb_init(&s, buf, sizeof(buf));
    sb_str(&s, "{\"start\":");
    sb_int(&s, from > C.start ? from : C.start);
    sb_str(&s, ",\"end\":");
    sb_int(&s, C.end);
    sb_str(&s, ",\"voice\":");
    sb_str(&s, C.use_voice ? "true" : "false");
    sb_str(&s, ",\"cuts\":[");
    for (int i = 0; i < C.ncuts; i++) {
        if (i > 0) sb_str(&s, ",");
        sb_str(&s, "[");
        sb_int(&s, C.cuts[i][0]);
        sb_str(&s, ",");
        sb_int(&s, C.cuts[i][1]);
        sb_str(&s, "]");
    }
    sb_str(&s, "]}");
    return buf;
}

static void send(const char *op, const char *edit)
{
    if (C.send) C.send(op, edit);
}

// ------------------------------------------------------------ Touch
void clip_down(float x, float y)
{
    if (!clip_active()) return;
    layout();
    C.down_x = x;
    C.down_y = y;
    C.drag = NONE;
    C.pressed = -1;
    for (int i = 0; i < 7; i++)
        if (in(&C.btn[i], x, y)) {
            C.drag = BUTTON;
            C.pressed = i;
            return;
        }
    if (y >= C.wave.y0 - 10.f && y <= C.wave.y1 + 44.f) {
        float ds = fabsf(x - x_of(C.start)), de = fabsf(x - x_of(C.end));
        if (fminf(ds, de) < 34.f) {
            C.drag = ds <= de ? H_START : H_END;
            return;
        }
    }
    if (y >= C.wave.y0 && y <= C.wave.y1) {
        if (C.cut_mode) {
            C.drag = NEW_CUT;
            C.cut_from = C.cut_to = ms_of(x);
        } else {
            C.drag = WAVE_TAP;
        }
    }
}

void clip_move(float x, float y)
{
    if (!clip_active()) return;
    int ms = ms_of(x);
    if (C.drag == H_START) {
        int m = C.end - MIN_LEN_MS;
        C.start = ms < 0 ? 0 : (ms > m ? m : ms);
        if (C.start < 0) C.start = 0;
    } else if (C.drag == H_END) {
        int m = C.start + MIN_LEN_MS;
        C.end = ms > C.clip.dur ? C.clip.dur : (ms < m ? m : ms);
    } else if (C.drag == NEW_CUT) {
        C.cut_to = ms;
    } else if (C.drag == BUTTON && C.pressed >= 0 && !in(&C.btn[C.pressed], x, y)) {
        C.pressed = -1;
    }
}

static void button(int b)
{
    char msg[96];
    sb_t s;
    sb_init(&s, msg, sizeof(msg));
    switch (b) {
        case 5:   // Anfang: linker Griff ganz nach links
            C.start = 0;
            sb_str(&s, "Anfang ganz links · ");
            sec(&s, kept_ms());
            sb_str(&s, " ausgewählt");
            show(msg);
            break;
        case 6:   // Ende: rechter Griff ganz nach rechts
            C.end = C.clip.dur;
            sb_str(&s, "Ende ganz rechts · ");
            sec(&s, kept_ms());
            sb_str(&s, " ausgewählt");
            show(msg);
            break;
        case 0:   // Abspielen / Stop
            if (C.playing) send("stop", NULL);
            else send("play", edit_json(C.start));
            break;
        case 1:   // Schneiden
            C.cut_mode = !C.cut_mode;
            show(C.cut_mode ? "Auf der Wellenform ziehen = Stück herausschneiden" : "Schneiden aus");
            break;
        case 2: {   // Nur Stimme
            const char *v = C.clip.voice;
            if (!strcmp(v, "ready")) {
                C.use_voice = !C.use_voice;
                show(C.use_voice ? "Nur Stimme – Tippen auf Abspielen zum Anhören" : "Originalton");
            } else if (!strcmp(v, "busy")) {
                show("KI trennt die Stimme noch …");
            } else if (!strcmp(v, "off")) {
                show("KI-Stimme ist am PC nicht eingerichtet");
            } else {
                send("voice", edit_json(C.start));   // nur der gewählte Bereich (schneller)
                show(!strcmp(v, "error") ? "Nochmal versucht – KI trennt die Stimme …" : "KI trennt die Stimme im gewählten Bereich …");
            }
            break;
        }
        case 3:   // Verwerfen (zweimal tippen)
            if (C.t < C.confirm_until) {
                send("discard", NULL);
                C.confirm_until = 0.f;
            } else {
                C.confirm_until = C.t + 2.5f;
                show("Nochmal tippen zum Verwerfen");
            }
            break;
        default:   // Speichern
            if (kept_ms() < 100) {
                show("Zu kurz zum Speichern");
                break;
            }
            send("save", edit_json(C.start));
            show("Speichere …");
            break;
    }
}

void clip_up(float x, float y)
{
    if (!clip_active()) return;
    int d = C.drag;
    C.drag = NONE;
    if (d == H_START || d == H_END) {
        char msg[48];
        sb_t s;
        sb_init(&s, msg, sizeof(msg));
        sec(&s, kept_ms());
        sb_str(&s, " ausgewählt");
        show(msg);
        return;
    }
    if (d == NEW_CUT) {
        int a = C.cut_from < C.cut_to ? C.cut_from : C.cut_to, b = C.cut_from < C.cut_to ? C.cut_to : C.cut_from;
        if (b - a >= 60) {
            if (C.ncuts < MAX_CUTS) {
                C.cuts[C.ncuts][0] = a;
                C.cuts[C.ncuts++][1] = b;
            }
            show("Stück herausgeschnitten · Tippen auf Rot holt es zurück");
        } else {
            for (int i = C.ncuts - 1; i >= 0; i--) {   // Tippen auf einen roten Bereich: zurücknehmen
                if (a >= C.cuts[i][0] && a <= C.cuts[i][1]) {
                    memmove(C.cuts[i], C.cuts[i + 1], sizeof(C.cuts[0]) * (size_t)(C.ncuts - i - 1));
                    C.ncuts--;
                    show("Schnitt zurückgenommen");
                    break;
                }
            }
        }
        C.cut_from = C.cut_to = -1;
        return;
    }
    if (d == WAVE_TAP && hypotf(x - C.down_x, y - C.down_y) < 20.f) {
        int ms = ms_of(x);
        if (ms >= C.end) ms = C.start;
        send("play", edit_json(ms > C.start ? ms : C.start));
        return;
    }
    if (d == BUTTON && C.pressed >= 0 && in(&C.btn[C.pressed], x, y)) {
        int b = C.pressed;
        C.pressed = -1;
        button(b);
    }
    C.pressed = -1;
}

void clip_cancel(void)
{
    C.drag = NONE;
    C.pressed = -1;
    C.cut_from = C.cut_to = -1;
}

// ------------------------------------------------------------ Zeichnen
static void edge_button(gfx_buf_t *b, int i, bool left, bool useful)
{
    const rect_t *r = &C.btn[i];
    gfx_round_rect(b, r->x0, r->y0, r->x1, r->y1, 14.f, i == C.pressed ? gfx_lerp(C_TRACK, C_TEXT, 0.25f) : C_TRACK, 1.f);
    uint32_t lc = useful ? C.cfg.accent : C_FAINT;
    float cy = (r->y0 + r->y1) / 2.f, ix = left ? r->x0 + 18.f : r->x1 - 18.f, dir = left ? -1.f : 1.f;
    gfx_line(b, ix, cy - 9.f, ix, cy + 9.f, 2.6f, lc, 1.f);   // Rand
    gfx_line(b, ix - dir * 14.f, cy, ix - dir * 3.f, cy, 2.6f, lc, 1.f);   // Pfeil zum Rand
    gfx_line(b, ix - dir * 3.f, cy, ix - dir * 8.f, cy - 5.f, 2.6f, lc, 1.f);
    gfx_line(b, ix - dir * 3.f, cy, ix - dir * 8.f, cy + 5.f, 2.6f, lc, 1.f);
    gfx_text(b, (r->x0 + r->x1) / 2.f + (left ? 10.f : -10.f), cy + 5.f, left ? "Anfang" : "Ende", 15.f, true,
             useful ? C_TEXT : C_FAINT, 1.f, GFX_CENTER);
}

static void cut_box(gfx_buf_t *b, int a, int c)
{
    float x0 = x_of(a > C.start ? a : C.start), x1 = x_of(c < C.end ? c : C.end);
    if (x1 <= x0) return;
    gfx_rect(b, x0, C.wave.y0, x1, C.wave.y1, C_BAD, 0.18f);
    gfx_rect(b, x0 - 0.75f, C.wave.y0, x0 + 0.75f, C.wave.y1, C_BAD, 0.7f);
    gfx_rect(b, x1 - 0.75f, C.wave.y0, x1 + 0.75f, C.wave.y1, C_BAD, 0.7f);
}

static void handle(gfx_buf_t *b, int ms, bool active)
{
    float x = x_of(ms);
    gfx_line(b, x, C.wave.y0 - 6.f, x, C.wave.y1 + 10.f, active ? 3.5f : 2.5f, C_TEXT, 1.f);
    gfx_dot_a(b, x, C.wave.y1 + 24.f, active ? 15.f : 12.f, active ? C.cfg.accent : C_TEXT, 1.f);
    char s[24];
    sb_t sb;
    sb_init(&sb, s, sizeof(s));
    sec(&sb, ms);
    float lx = fmaxf(C.wave.x0 + 18.f, fminf(C.wave.x1 - 18.f, x));
    gfx_text(b, lx, C.wave.y1 + 56.f, s, 13.f, true, C_DIM, 1.f, GFX_CENTER);
}

static void spinner(gfx_buf_t *b, float cx, float cy)
{
    for (int i = 0; i < 6; i++) {
        float ang = C.t * 4.f + i * (float)M_PI / 3.f, cs = cosf(ang), sn = sinf(ang);
        gfx_line(b, cx + cs * 3.f, cy + sn * 3.f, cx + cs * 7.f, cy + sn * 7.f, 2.2f, C_TEXT, 0.3f + 0.7f * (i / 6.f));
    }
}

void clip_draw(gfx_buf_t *b, float dt)
{
    if (!clip_active()) return;
    C.t += dt;
    C.hint_t += dt;
    layout();
    gfx_rect(b, 0.f, 0.f, C.W, C.H, 0x000000, 1.f);   // deckend: die Seiten darunter nicht durchscheinen lassen
    uint32_t acc = C.cfg.accent;

    // Kopf
    gfx_text(b, M, 46.f, "Clip schneiden", 24.f, false, C_TEXT, 1.f, GFX_LEFT);
    char s[64];
    sb_t sb;
    sb_init(&sb, s, sizeof(s));
    sec(&sb, kept_ms());
    sb_str(&sb, " von ");
    sec(&sb, C.clip.dur);
    gfx_text(b, C.W - M, 44.f, s, 16.f, false, C_DIM, 1.f, GFX_RIGHT);
    edge_button(b, 5, true, C.start > 0);
    edge_button(b, 6, false, C.end < C.clip.dur);

    // Wellenform: außerhalb (dunkel), behalten (Akzent), herausgeschnitten (rot)
    gfx_round_rect(b, C.wave.x0 - 6.f, C.wave.y0 - 6.f, C.wave.x1 + 6.f, C.wave.y1 + 6.f, 14.f, C_CARD, 1.f);
    const uint8_t *pk = C.use_voice && C.clip.has_vpeaks ? C.clip.vpeaks : C.clip.peaks;
    int n = C.clip.npeaks;
    float mid = (C.wave.y0 + C.wave.y1) / 2.f, half = (C.wave.y1 - C.wave.y0) / 2.f - 6.f;
    float bw = (C.wave.x1 - C.wave.x0) / (n > 0 ? n : 1), lw = fmaxf(1.f, bw * 0.7f);
    int lo = C.cut_from < C.cut_to ? C.cut_from : C.cut_to, hi = C.cut_from < C.cut_to ? C.cut_to : C.cut_from;
    for (int i = 0; i < n; i++) {
        int ms = (int)((i + 0.5f) / n * C.clip.dur);
        bool sel = ms >= C.start && ms <= C.end;
        bool cut = sel && (in_cut(ms) || (C.drag == NEW_CUT && ms >= lo && ms <= hi));
        float x = C.wave.x0 + (i + 0.5f) * bw, hh = fmaxf(1.5f, pk[i] / 100.f * half);
        uint32_t col = !sel ? C_FAINT : cut ? C_BAD : acc;
        gfx_rect(b, x - lw / 2.f, mid - hh, x + lw / 2.f, mid + hh, col, cut ? 0.85f : 1.f);
    }
    for (int i = 0; i < C.ncuts; i++) cut_box(b, C.cuts[i][0], C.cuts[i][1]);
    if (C.drag == NEW_CUT && C.cut_from >= 0) cut_box(b, lo, hi);
    if (C.playing && C.play_pos >= 0) {   // Abspielposition
        float px = x_of(C.play_pos);
        gfx_line(b, px, C.wave.y0 - 4.f, px, C.wave.y1 + 4.f, 2.5f, C_TEXT, 1.f);
    }
    handle(b, C.start, C.drag == H_START);
    handle(b, C.end, C.drag == H_END);

    // Knöpfe
    const char *voice = C.clip.voice;
    bool v_ready = !strcmp(voice, "ready"), v_busy = !strcmp(voice, "busy"), v_off = !strcmp(voice, "off");
    const char *v_label = v_ready ? (C.use_voice ? "Stimme an" : "Nur Stimme") : v_busy ? "KI rechnet"
                          : !strcmp(voice, "error") ? "KI-Fehler" : "Nur Stimme";
    bool armed = C.t < C.confirm_until;
    const char *labels[5] = {C.playing ? "Stop" : "Abspielen", C.cut_mode ? "Schneiden an" : "Schneiden", v_label,
                             armed ? "Sicher?" : "Verwerfen", "Speichern"};
    char fit[48];
    for (int i = 0; i < 5; i++) {
        bool on = (i == 1 && C.cut_mode) || (i == 2 && C.use_voice);
        uint32_t bg = i == 4 ? acc : on ? gfx_shade(acc, 0.45f) : (i == 3 && armed) ? gfx_shade(C_BAD, 0.6f) : C_TRACK;
        if (i == C.pressed) bg = gfx_lerp(bg, C_TEXT, 0.25f);
        if (i == 2 && v_off) bg = C_CARD;
        const rect_t *r = &C.btn[i];
        gfx_round_rect(b, r->x0, r->y0, r->x1, r->y1, 16.f, bg, 1.f);
        if (i == 2 && v_busy) spinner(b, r->x0 + 18.f, (r->y0 + r->y1) / 2.f);
        uint32_t fg = i == 4 ? (gfx_luma(acc) > 0.55f ? 0x101010 : C_TEXT) : (i == 2 && v_off) ? C_FAINT : C_TEXT;
        gfx_text_fit(fit, sizeof(fit), "", labels[i], 17.f, true, r->x1 - r->x0 - 12.f);
        gfx_text(b, (r->x0 + r->x1) / 2.f, (r->y0 + r->y1) / 2.f + 6.f, fit, 17.f, true, fg, 1.f, GFX_CENTER);
    }

    // Hinweis
    if (C.hint_t < 4.f) {
        float a = C.hint_t < 3.4f ? 1.f : fmaxf(0.f, 1.f - (C.hint_t - 3.4f) / 0.6f);
        gfx_text(b, C.W / 2.f, C.btn[0].y0 - 14.f, C.hint, 15.f, false, C_DIM, a, GFX_CENTER);
    }
}
