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
