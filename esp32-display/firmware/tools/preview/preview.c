// PC-Vorschau der Display-Ansichten: derselbe C-Code wie in der Firmware, als WebAssembly übersetzt.
// run.mjs ruft render(szenario) auf und speichert den RGB565-Puffer als PNG.
#include <math.h>
#include <string.h>
#include "config.h"
#include "frame.h"
#include "gfx.h"
#include "scene_active.h"
#include "scene_matrix.h"
#include "scene_show.h"
#include "scene_weather.h"
#include "scene_device.h"
#include "scene_settings.h"
#include "scene_clip.h"
#include "scene_pick.h"
#include "png_tiny.h"
#include "sample_icons.h"

#define W 800
#define H 480
#define EXPORT(name) __attribute__((export_name(name)))

static uint16_t fb[W * H];

// 10.12.2026, 14:36:20 Ortszeit (als ms seit 1970, wie "lt" von der Bridge)
#define LT_BASE 1796913380000LL

static void set_str(char *dst, size_t cap, const char *s)
{
    strncpy(dst, s, cap - 1);
    dst[cap - 1] = 0;
}

/** Füllt einen Frame für Szenario k zum Zeitpunkt ms (Messwerte schwanken etwas). */
static void make_frame(dc_frame_t *f, int k, int64_t ms)
{
    frame_empty(f);
    float s = ms / 1000.f;
    f->rx_ms = ms;
    f->local_ms = LT_BASE + ms - 70000;
    f->cpu = 79.f + 3.f * sinf(s * 0.7f);
    f->gpu = 2.f;
    f->ram = 73.f;
    f->ram_used = 23.2f;
    f->ram_total = 32.f;
    f->vram = 5.4f;
    f->cores = 12;
    f->cpu_temp = 61.f;
    // Download: meist wenig, ab und zu ein Schub (für die Mini-Balken)
    double d = 6000 + 4000 * sin(s * 1.3) + ((int)s % 17 == 3 ? 2.5e6 : 0) + ((int)s % 23 == 9 ? 9e5 : 0);
    f->down = d < 0 ? 0 : d;
    f->up = 10 * 1024;
    f->tasks_total = 0;

    if (k == 0) {   // aktiv: Claude arbeitet, Task läuft, Limits mit Pace
        f->act.working = true;
        f->act.a = 2;
        set_str(f->act.project, sizeof(f->act.project), "desk-companion");
        f->ntasks = f->tasks_total = 1;
        f->task_running = true;
        set_str(f->task.label, sizeof(f->task.label), "Gradle Build");
        set_str(f->task.state, sizeof(f->task.state), "running");
        set_str(f->task.detail, sizeof(f->task.detail), ":app:compileDebugJava");
        f->task.progress = 64.f;
        f->task.eta = 37;
        f->has_claude = true;
        f->claude.ok = true;
        set_str(f->claude.acct, sizeof(f->claude.acct), "pro");
        f->claude.s = (dc_win_t){true, 42, 95, 35.f};
        f->claude.w = (dc_win_t){true, 63, 3 * 1440 + 310, 70.f};
        f->claude.fable = 20;
    } else if (k == 1) {   // Alert-Banner, zwei Tasks, Sitzungslimit voraus
        f->has_alert = true;
        f->alert.seq = 7;
        set_str(f->alert.text, sizeof(f->alert.text), "Claude wartet auf Freigabe");
        set_str(f->alert.project, sizeof(f->alert.project), "desk-companion");
        set_str(f->alert.hint, sizeof(f->alert.hint), "Tippen = öffnen");
        f->alert.more = 1;
        f->ntasks = 1;
        f->tasks_total = 2;
        set_str(f->task.label, sizeof(f->task.label), "Export");
        set_str(f->task.state, sizeof(f->task.state), "running");
        f->task.progress = NAN;
        f->has_claude = true;
        f->claude.ok = true;
        set_str(f->claude.acct, sizeof(f->claude.acct), "pro");
        f->claude.s = (dc_win_t){true, 88, 41, 60.f};
        f->claude.w = (dc_win_t){true, 97, 1 * 1440 + 125, 80.f};
        f->claude.fable = 46;
    } else {   // ohne Claude-Anmeldung: große Uhr, keine untere Zeile
        set_str(f->why, sizeof(f->why), "cpu");
        f->has_claude = true;
        f->claude.ok = false;
        set_str(f->claude.state, sizeof(f->claude.state), "no_login");
        f->gpu = NAN;
        f->vram = NAN;
    }
}

/** Wetter für die Vorschau: 7 = Teils bewölkt, 8 = Regen nachts, 9 = Schnee, 10 = wie 7. */
static void make_weather(dc_weather_t *w, int k)
{
    memset(w, 0, sizeof(*w));
    w->valid = true;
    w->serial = (uint32_t)k;
    set_str(w->place, sizeof(w->place), "Musterstadt");
    int code = k == 8 ? 63 : (k == 9 ? 73 : 2);
    w->code = code;
    set_str(w->text, sizeof(w->text), k == 8 ? "Mäßiger Regen" : (k == 9 ? "Mäßiger Schneefall" : "Teils bewölkt"));
    w->t = k == 9 ? -2.f : (k == 8 ? 6.f : 7.4f);
    w->feel = w->t - 3.f;
    w->hi = w->t + 2.f;
    w->lo = w->t - 5.f;
    w->wind = k == 8 ? 28.f : 12.f;
    w->wdeg = 250;
    set_str(w->wdir, sizeof(w->wdir), "WSW");
    w->uv = 1.f;
    w->hum = 81;
    w->cloud = 55;
    w->srm = 8 * 60 + 12;
    w->ssm = 16 * 60 + 20;
    set_str(w->sr, sizeof(w->sr), "08:12");
    set_str(w->ss, sizeof(w->ss), "16:20");
    w->day = k != 8;
    w->at = 1796913380000LL - 3600000LL;
    w->nh = 8;
    static const char *hl[8] = {"Jetzt", "15", "16", "17", "18", "19", "20", "21"};
    for (int i = 0; i < 8; i++) {
        set_str(w->h_label[i], sizeof(w->h_label[i]), hl[i]);
        w->h_temp[i] = w->t - i * 0.6f + (i == 2 ? 0.8f : 0.f);
        w->h_code[i] = i < 3 ? code : (i < 5 ? 3 : 61);
        w->h_pop[i] = i * 12;
        w->h_day[i] = i < 2;
    }
    w->nd = 7;
    static const char *dl[7] = {"Heute", "Fr", "Sa", "So", "Mo", "Di", "Mi"};
    static const int dc[7] = {2, 61, 3, 0, 71, 95, 45};
    for (int i = 0; i < 7; i++) {
        set_str(w->d_label[i], sizeof(w->d_label[i]), dl[i]);
        w->d_max[i] = w->t + 2.f - i * 0.7f + (i % 3);
        w->d_min[i] = w->d_max[i] - 6.f + (i % 2);
        w->d_code[i] = dc[i];
        w->d_pop[i] = i * 15;
    }
}

static sm_row_t *row(sm_model_t *m, const char *path, const char *label, int kind)
{
    sm_row_t *r = &m->r[m->nr++];
    m->g[m->ng - 1].n++;
    set_str(r->path, sizeof(r->path), path);
    set_str(r->label, sizeof(r->label), label);
    r->kind = (uint8_t)kind;
    r->opt0 = m->no;
    r->min = 0;
    r->max = 100;
    r->step = 1;
    return r;
}

static void group(sm_model_t *m, const char *name, const char *hint)
{
    sm_group_t *g = &m->g[m->ng++];
    set_str(g->name, sizeof(g->name), name);
    set_str(g->hint, sizeof(g->hint), hint);
    g->first = m->nr;
}

static sm_opt_t *opt_s(sm_model_t *m, sm_row_t *r, const char *v, const char *name)
{
    sm_opt_t *o = &m->o[m->no++];
    r->nopt++;
    o->v.t = SV_STR;
    set_str(o->v.s, sizeof(o->v.s), v);
    set_str(o->name, sizeof(o->name), name);
    return o;
}

/** Ausschnitt der echten Liste aus bridge/companion/device_settings.py. */
static void make_settings(sm_model_t *m)
{
    memset(m, 0, sizeof(*m));
    m->valid = true;
    static const char *gn[12] = {"Anzeige", "Leerlauf", "Nachtmodus", "Kacheln", "Claude", "Alerts", "Töne",
                                 "Wetter", "Musik", "Clips", "Vorschläge", "System"};
    group(m, gn[0], "Farben, Helligkeit und Uhr");
    sm_row_t *r = row(m, "palette", "Farbpalette", SK_PALETTE);
    static const char *pn[6][2] = {{"glut", "Glut"}, {"ozean", "Ozean"}, {"wald", "Wald"}, {"neon", "Neon"},
                                   {"pastell", "Pastell"}, {"mono", "Mono"}};
    static const uint32_t pc[6][4] = {{0xE8743B, 0xF2C14E, 0xD4483B, 0x9775C7}, {0x2E86AB, 0x5FC9F3, 0x1B4965, 0xBEE9E8},
                                      {0x2D6A4F, 0x74C69D, 0xB7E4C7, 0x95D5B2}, {0xFF2E88, 0x00F5D4, 0xFEE440, 0x9B5DE5},
                                      {0xFFADAD, 0xFFD6A5, 0xCAFFBF, 0x9BF6FF}, {0xF4F2EC, 0x9B9890, 0x5F5D58, 0x2A2A2A}};
    for (int i = 0; i < 6; i++) {
        sm_opt_t *o = opt_s(m, r, pn[i][0], pn[i][1]);
        o->ncols = 4;
        for (int q = 0; q < 4; q++) o->cols[q] = pc[i][q];
    }
    r->val.t = SV_STR;
    set_str(r->val.s, sizeof(r->val.s), "glut");
    r = row(m, "display.brightness", "Helligkeit", SK_NUM);
    r->min = 0.05;
    r->max = 1;
    r->step = 0.05;
    set_str(r->fmt, sizeof(r->fmt), "pct");
    r->val.t = SV_NUM;
    r->val.n = 0.8;
    r = row(m, "display.clock", "Uhr", SK_ENUM);
    opt_s(m, r, "24h", "24 h");
    opt_s(m, r, "12h", "12 h");
    opt_s(m, r, "off", "Aus");
    r->val.t = SV_STR;
    set_str(r->val.s, sizeof(r->val.s), "24h");
    r = row(m, "display.big_clock", "Große Uhr in der Stats-Ansicht", SK_BOOL);
    r->val.t = SV_BOOL;
    r->val.n = 1;
    r = row(m, "anim.fps", "Bildrate", SK_NUM);
    r->min = 10;
    r->max = 60;
    r->step = 5;
    set_str(r->fmt, sizeof(r->fmt), "");
    r->val.t = SV_NUM;
    r->val.n = 60;
    r = row(m, "anim.morph_ms", "Übergang Stats ⇄ Leerlauf", SK_NUM);
    r->min = 200;
    r->max = 3000;
    r->step = 100;
    set_str(r->fmt, sizeof(r->fmt), "ms");
    r->val.t = SV_NUM;
    r->val.n = 1200;
    r = row(m, "night.start", "Nacht ab", SK_TIME);
    r->step = 15;
    r->val.t = SV_STR;
    set_str(r->val.s, sizeof(r->val.s), "22:30");
    for (int i = 1; i < 12; i++) {
        group(m, gn[i], "");
        r = row(m, "x.y", "Beispiel", SK_BOOL);
        r->val.t = SV_BOOL;
    }
}

EXPORT("width") int width(void) { return W; }
EXPORT("height") int height(void) { return H; }

/** Simuliert 70 s Frames (4/s) bei 60 fps und zeichnet das letzte Bild. Gibt den Bildpuffer zurück. */
EXPORT("render") uint16_t *render(int k)
{
    dc_config_t c;
    config_defaults(&c);
    active_init(W, H);
    active_set_config(&c);
    const int64_t total = 70000;
    int64_t next_frame = 0;
    for (int64_t ms = 0; ms <= total; ms += 16) {
        if (ms >= next_frame) {
            dc_frame_t f;
            make_frame(&f, k, ms);
            active_on_frame(&f);
            next_frame += 250;
        }
        active_step(0.016f, ms);
    }
    gfx_buf_t b = {fb, W, H};
    memset(fb, 0, sizeof(fb));
    if (k < 3) {
        active_draw(&b, 1.f);
        return fb;
    }
    if (k == 14 || k == 15) {   // Auswahl nach dem Speichern; 15 = KI rechnet noch
        static dc_suggest_t sg;
        static uint8_t icons[SG_ICONS * SG_ICON_BYTES];
        memset(&sg, 0, sizeof(sg));
        sg.valid = true;
        set_str(sg.id, sizeof(sg.id), "a1b2c3");
        set_str(sg.name, sizeof(sg.name), "Clip 7");
        set_str(sg.text, sizeof(sg.text), "Das war jetzt aber wirklich knapp, Leute");
        sg.ready = k == 14;
        const char *t[] = {"Wirklich knapp", "Knapp!", "Puh, Leute"};
        for (int i = 0; i < 3; i++) set_str(sg.titles[i], sizeof(sg.titles[i]), t[i]);
        sg.ntitles = 3;
        sg.rgba = icons;
        for (int i = 0; i < SG_ICONS && SAMPLE_ICONS[i]; i++) {
            sg.nicons = i + 1;
            if (png_decode_b64(SAMPLE_ICONS[i], icons + i * SG_ICON_BYTES, SG_ICON_PX, SG_ICON_PX, &sg.icon_w[i], &sg.icon_h[i]) != 0)
                sg.icon_w[i] = sg.icon_h[i] = 0;
        }
        if (sg.nicons == 0) sg.nicons = 6;
        pick_init(W, H, NULL);
        pick_set_config(&c);
        pick_set(&sg);
        pick_draw(&b, 0.3f);
        if (k == 14) {   // zweiten Titel und das Feuer-Emoji wählen
            pick_down(300.f, 130.f);
            pick_up(300.f, 130.f);
            memset(fb, 0, sizeof(fb));
            pick_draw(&b, 0.016f);
        }
        return fb;
    }
    if (k == 16 || k == 17) {   // Clip-Editor; 17 mit Schnitt, Stimme fertig und laufender Wiedergabe
        static dc_clip_t cl;
        memset(&cl, 0, sizeof(cl));
        cl.valid = true;
        set_str(cl.id, sizeof(cl.id), "clip42");
        cl.dur = 8400;
        cl.npeaks = 400;
        for (int i = 0; i < 400; i++) {
            float x = i / 400.f, env = (x > 0.08f && x < 0.92f) ? 1.f : 0.25f;
            float v = env * (0.35f + 0.65f * fabsf(sinf(i * 0.21f) * sinf(i * 0.037f + 1.f)));
            cl.peaks[i] = (uint8_t)(v * 92.f);
            cl.vpeaks[i] = (uint8_t)(v * 70.f * (fabsf(sinf(i * 0.05f)) > 0.3f ? 1.f : 0.1f));
        }
        set_str(cl.voice, sizeof(cl.voice), k == 17 ? "ready" : "none");
        cl.has_vpeaks = k == 17;
        clip_init(W, H, NULL);
        clip_set_config(&c);
        clip_set(&cl);
        if (k == 17) {
            clip_down(22.f + 3, 200.f);   // linken Griff nach rechts ziehen
            clip_move(110.f, 200.f);
            clip_up(110.f, 200.f);
            clip_down(394.f, 18.f + 470.f - 92.f);   // Schneiden an (zweiter Knopf unten)
            clip_up(394.f, 18.f + 470.f - 92.f);
            clip_down(420.f, 200.f);   // Stück herausschneiden
            clip_move(500.f, 200.f);
            clip_up(500.f, 200.f);
            clip_live(true, 5600);
        }
        clip_draw(&b, 0.5f);
        return fb;
    }
    if (k == 12 || k == 13) {   // Einstellungen; 13 mit offener Palettenauswahl
        static sm_model_t m;
        make_settings(&m);
        settings_init(W, H, NULL);
        settings_set_config(&c);
        settings_set_model(&m);
        memset(fb, 0, sizeof(fb));
        settings_draw(&b, 0.016f, true, 1000);
        if (k == 13) {   // auf „Farbpalette“ tippen
            settings_down(500.f, 64.f + 30.f + 26.f, 1100);
            settings_up(500.f, 64.f + 30.f + 26.f, 1150);
            for (int i = 0; i < 40; i++) {
                memset(fb, 0, sizeof(fb));
                settings_draw(&b, 0.016f, true, 1200 + i * 16);
            }
        }
        return fb;
    }
    if (k == 11) {   // Seite „Dieses Display“ mit Beispielwerten
        device_vals_t v = {.load = 38.f, .psram = 21.f, .ram = 46.f, .bright = 80.f, .temp = 47.5f};
        set_str(v.load_sub, sizeof(v.load_sub), "6,3 ms · 60 FPS");
        set_str(v.psram_sub, sizeof(v.psram_sub), "6,8 / 32 MB");
        set_str(v.ram_sub, sizeof(v.ram_sub), "236 / 512 KB");
        set_str(v.bright_sub, sizeof(v.bright_sub), "Tag");
        set_str(v.temp_sub, sizeof(v.temp_sub), "Chip");
        set_str(v.info[0], sizeof(v.info[0]), "2 h 14 min");
        set_str(v.info[1], sizeof(v.info[1]), "USB · live");
        set_str(v.info[2], sizeof(v.info[2]), "0.3.0");
        set_str(v.info[3], sizeof(v.info[3]), "ESP-IDF v6.1.1");
        device_init(W, H);
        device_set_config(&c);
        device_set(&v);
        memset(fb, 0, sizeof(fb));
        device_draw(&b, 0.016f);
        return fb;
    }
    if (k >= 7) {   // Wetter: wolkig am Tag, Regen in der Nacht, Schnee; zuletzt Stats mit Wetter in der Kopfzeile
        static dc_weather_t w;
        make_weather(&w, k);
        if (k == 10) {
            active_set_weather(&w);
            active_step(0.016f, total);
            memset(fb, 0, sizeof(fb));
            active_draw(&b, 1.f);
            return fb;
        }
        static bool inited;
        if (!inited) {
            weather_init(W, H);
            inited = true;
        }
        c.weather_on = true;
        weather_set_config(&c);
        weather_set(&w);
        int64_t local = k == 8 ? LT_BASE + 9 * 3600000LL : LT_BASE;   // Regen: kurz vor Mitternacht
        weather_set_clock(local, 1796913380000LL - 3600000LL + 300000, 0);
        for (int i = 0; i < 300; i++) weather_draw(&b, 0.016f, true, i * 16);
        return fb;
    }
    // Leerlauf: Matrix bzw. Kugel 20 s laufen lassen; Morph-Bilder bei 55 % des Wegs aus den Stats
    static float ax[400], ay[400], ar[400];
    static uint32_t acol[400];
    matrix_init(W, H);
    matrix_configure(c.cols, c.rows, c.dot_size, c.speed, c.density, c.diagonal, c.dots, c.weights, c.ndots);
    show_init(W, H);
    show_configure(c.dots, c.weights, c.ndots, c.speed);
    show_set_mode(SHOW_KUGEL);
    show_snap();
    for (int i = 0; i < 1250; i++) {
        matrix_step(0.016f, true);
        show_step(0.016f);
    }
    gfx_box_t dirty;
    gfx_box_clear(&dirty);
    if (k == 3) {
        matrix_draw(&b, 1.f, &dirty);
    } else if (k == 4) {
        active_anchors(ax, ay, ar, acol, matrix_order(), matrix_count());
        active_draw(&b, 1.f - 0.55f);
        matrix_draw_morph(&b, 0.55f, ax, ay, ar, acol);
    } else if (k == 5) {
        show_sort_by_x();
        active_anchors(ax, ay, ar, acol, show_x_order(), show_count());
        active_draw(&b, 1.f - 0.55f);
        show_draw_morph(&b, 0.55f, ax, ay, ar, acol);
    } else {
        show_draw(&b, 1.f, &dirty);
    }
    return fb;
}
