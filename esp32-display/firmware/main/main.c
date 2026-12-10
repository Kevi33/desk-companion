// Desk Companion – Firmware fürs ESP32-P4-Touchdisplay (Nachfolger der Android-App aufs Xperia U).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "driver/temperature_sensor.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "chime.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "frame.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "gfx_text.h"
#include "link.h"
#include "fmt.h"
#include "scene_active.h"
#include "scene_device.h"
#include "scene_settings.h"
#include "scene_clip.h"
#include "scene_pick.h"
#include "scene_matrix.h"
#include "scene_show.h"
#include "scene_weather.h"

static const char *TAG = "main";

// Beim Start kurz Farbbalken zeigen (Rot, Grün, Blau, Weiß): prüft Farbreihenfolge und Pixeltakt am neuen Board
#define BOOT_TEST_PATTERN 1

#define PEEK_MS 20000        // Tippen zeigt die jeweils andere Ansicht so lange
#define TAP_SLOP 22          // Pixel Bewegung, ab der aus Tippen Wischen wird (wie die App)
#define LONG_PRESS_MS 750
#define PAGE_RETURN_MS 60000 // ohne Berührung zurück zur PC-Seite

static int64_t now_us(void) { return esp_timer_get_time(); }

static void test_pattern(void)
{
    const uint32_t bars[4] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF};
    for (int k = 0; k < 2; k++) {   // beide Puffer, damit kein schwarzes Bild dazwischen kommt
        uint16_t *fb = board_back_buffer();
        gfx_buf_t b = {fb, BOARD_W, BOARD_H};
        for (int i = 0; i < 4; i++) {
            gfx_box_t box = {i * BOARD_W / 4, 0, (i + 1) * BOARD_W / 4, BOARD_H};
            gfx_fill(&b, &box, bars[i]);
        }
        board_present(fb);
    }
    board_set_brightness(80);
    vTaskDelay(pdMS_TO_TICKS(1500));
    for (int k = 0; k < 2; k++) {
        uint16_t *fb = board_back_buffer();
        gfx_buf_t b = {fb, BOARD_W, BOARD_H};
        gfx_box_t all = {0, 0, BOARD_W, BOARD_H};
        gfx_fill(&b, &all, 0);
        board_present(fb);
    }
}

static float smoothstep(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// ------------------------------------------------------------ Stats <-> Leerlauf (wie DisplayView)
static struct {
    bool target_idle;
    float morph;                  // 0 = Stats, 1 = Leerlauf-Animation
    float morph_from, morph_t, morph_dur;
    bool morphing;
    int64_t peek_until;
    bool peek_idle;
    int dismissed_seq, opened_seq;
    dc_frame_t frame;
    bool has_frame;
    // Leerlauf-Animation, die gerade läuft: 0 = Matrix, sonst SHOW_KUGEL / SHOW_FORMEN
    int idle_scene;
    int cycle_idx;
    float cycle_acc;
} ui = {.target_idle = true, .morph = 1.f, .dismissed_seq = -1, .opened_seq = -1};

// ------------------------------------------------------------ Wisch-Seiten (wie DisplayView)
enum { P_MAIN, P_WEATHER, P_DEVICE, P_SETTINGS };
static struct {
    int ids[4], n, cur;
    float slide, target;   // Versatz der aktuellen Seite in Pixeln
    bool paging, auto_return;
    int64_t touched_at;
    int last_alert_seq;
} pg = {.ids = {P_MAIN, P_DEVICE, P_SETTINGS}, .n = 3, .last_alert_seq = -1};

static void pages_configure(const dc_config_t *c)
{
    int want[4], n = 0;
    want[n++] = P_MAIN;
    if (c->weather_on) want[n++] = P_WEATHER;
    want[n++] = P_DEVICE;
    want[n++] = P_SETTINGS;
    if (n == pg.n) return;
    int cur = pg.ids[pg.cur];
    memcpy(pg.ids, want, sizeof(want));
    pg.n = n;
    pg.cur = 0;
    for (int i = 0; i < n; i++)
        if (pg.ids[i] == cur) pg.cur = i;
    pg.slide = pg.target = 0.f;
    pg.paging = false;
}

static void go_home(void)
{
    pg.cur = 0;
    pg.slide = pg.target = 0.f;
    pg.paging = pg.auto_return = false;
}

/** Laufendes Einrasten abschließen. */
static void finish_slide(void)
{
    if (pg.target <= -BOARD_W + 1.f) pg.cur = (pg.cur + 1) % pg.n;
    else if (pg.target >= BOARD_W - 1.f) pg.cur = (pg.cur + pg.n - 1) % pg.n;
    pg.slide = pg.target = 0.f;
}

/** Einrasten nach dem Loslassen (weich) und Rückkehr zur PC-Seite nach einer Minute ohne Berührung. */
static void update_paging(float dt, int64_t now_ms)
{
    if (pg.paging) return;
    if (pg.cur != 0 && pg.target == 0.f && pg.slide == 0.f && (pg.auto_return || now_ms - pg.touched_at > PAGE_RETURN_MS)) {
        pg.auto_return = true;
        pg.target = pg.cur <= pg.n / 2 ? BOARD_W : -BOARD_W;   // auf kürzestem Weg zurück zu Seite 0
    }
    if (pg.slide == pg.target) return;
    pg.slide += (pg.target - pg.slide) * fminf(1.f, dt * 14.f);
    if (fabsf(pg.target - pg.slide) < 0.8f) {
        finish_slide();
        if (pg.cur == 0) pg.auto_return = false;
        if (!pg.auto_return) pg.touched_at = now_ms;
    }
}

static void draw_page_dots(gfx_buf_t *b, uint32_t accent)
{
    float pos = pg.cur - pg.slide / BOARD_W, cx = BOARD_W / 2.f, y = BOARD_H - 13.f;
    int n = pg.n;
    for (int i = 0; i < n; i++) {
        float d = fabsf(i - pos);
        d = fminf(d, n - d);
        float on = fmaxf(0.f, 1.f - d);
        gfx_dot_a(b, cx + (i - (n - 1) / 2.f) * 18.f, y, 3.5f + 1.5f * on, gfx_lerp(0x5F5D58, accent, on), 1.f);
    }
}

// Morph-Anker: wo jeder Punkt der Leerlauf-Figur in der Stats-Ansicht sitzt
#define ANCHORS (MATRIX_MAX > 360 ? MATRIX_MAX : 360)
static float ax[ANCHORS], ay[ANCHORS], ar[ANCHORS];
static uint32_t acol[ANCHORS];

static int wanted_scene(const dc_config_t *c)
{
    if (strcmp(c->idle, "kugel") == 0) return SHOW_KUGEL;
    if (strcmp(c->idle, "formen") == 0) return SHOW_FORMEN;
    if (strcmp(c->idle, "wechsel") == 0) return ui.cycle_idx;
    return 0;
}

/** Ohne Übergang (unsichtbar, z. B. während die Stats zu sehen sind). */
static void set_scene(int s)
{
    ui.idle_scene = s;
    if (s) {
        show_set_mode(s);
        show_snap();
    }
}

static void compute_anchors(void)
{
    if (ui.idle_scene == 0) {
        active_anchors(ax, ay, ar, acol, matrix_order(), matrix_count());
    } else {
        show_step(0.f);
        show_sort_by_x();
        active_anchors(ax, ay, ar, acol, show_x_order(), show_count());
    }
}

/** "wechsel" weiterschalten und Wechsel sichtbar machen: die Punkte fliegen um (wie DisplayView). */
static void update_idle_scene(const dc_config_t *c, float dt, bool idle_settled, bool active_settled)
{
    if (show_leave_done()) {
        show_cancel_leave();
        ui.idle_scene = 0;
    }
    if (strcmp(c->idle, "wechsel") == 0 && idle_settled && !show_leaving()) {
        ui.cycle_acc += dt;
        if (ui.cycle_acc >= c->cycle_min * 60.f) {
            ui.cycle_acc = 0.f;
            ui.cycle_idx = (ui.cycle_idx + 1) % 3;
        }
    }
    int want = wanted_scene(c);
    if (want == ui.idle_scene || show_leaving()) return;
    if (active_settled) {
        set_scene(want);
    } else if (idle_settled) {
        if (ui.idle_scene == 0) {
            show_set_mode(want);
            show_enter_from(matrix_x(), matrix_y(), matrix_radius(), matrix_scales(), matrix_colors(), matrix_count());
            ui.idle_scene = want;
        } else if (want == 0) {
            show_leave_to(matrix_x(), matrix_y(), matrix_radius(), matrix_scales(), matrix_colors(), matrix_count());
        } else {
            show_switch_to(want);
            ui.idle_scene = want;
        }
    }
}

static bool effective_idle(bool linked, int64_t now_ms)
{
    if (!linked || !ui.has_frame) return true;
    if (ui.frame.has_alert) return false;
    if (now_ms < ui.peek_until) return ui.peek_idle;
    return ui.frame.idle;
}

static void start_morph(bool to_idle, const dc_config_t *c)
{
    int morph_ms = c->morph_ms;
    ui.target_idle = to_idle;
    if (show_leaving()) {
        show_cancel_leave();
        ui.idle_scene = 0;
    }
    if (to_idle && ui.morph <= 0.001f) set_scene(wanted_scene(c));
    compute_anchors();
    ui.morph_from = ui.morph;
    float to = to_idle ? 1.f : 0.f;
    ui.morph_dur = fmaxf(0.12f, morph_ms / 1000.f * fabsf(to - ui.morph_from));
    ui.morph_t = 0.f;
    ui.morphing = true;
}

static void step_morph(float dt)
{
    if (!ui.morphing) return;
    ui.morph_t += dt;
    float x = ui.morph_t / ui.morph_dur;
    if (x >= 1.f) {
        x = 1.f;
        ui.morphing = false;
    }
    float e = (1.f - cosf(x * 3.14159265f)) / 2.f;   // AccelerateDecelerateInterpolator
    float to = ui.target_idle ? 1.f : 0.f;
    ui.morph = ui.morph_from + (to - ui.morph_from) * e;
}

/** Neuer Frame von der Bridge: lokal schon weggewischte oder geöffnete Alerts berücksichtigen. */
static void take_frame(const dc_frame_t *f, int64_t now_ms)
{
    ui.frame = *f;
    weather_set_clock(f->local_ms, f->server_ms, now_ms);
    clip_live(f->has_clp && f->cl_play, f->has_clp ? f->cl_pos : -1);
    ui.has_frame = true;
    if (ui.frame.has_alert && ui.frame.alert.seq == ui.dismissed_seq) ui.frame.has_alert = false;
    if (ui.frame.has_alert && ui.frame.alert.seq == ui.opened_seq) ui.frame.alert.opened = true;
    active_on_frame(&ui.frame);
    // neuer Alert: sofort zurück auf die PC-Seite, damit er nicht hinter den Wisch-Seiten verschwindet
    if (ui.frame.has_alert && ui.frame.alert.seq != pg.last_alert_seq) {
        pg.last_alert_seq = ui.frame.alert.seq;
        go_home();
    }
}

static void on_tap(int64_t now_ms)
{
    if (ui.has_frame && ui.frame.has_alert) {
        // Bridge holt das wartende Programm am PC nach vorn; erledigt wird automatisch
        ui.opened_seq = ui.frame.alert.seq;
        ui.frame.alert.opened = true;
        active_on_frame(&ui.frame);
        link_action("focus", ui.opened_seq);
    } else {
        ui.peek_idle = !ui.target_idle;   // kurz die andere Ansicht zeigen
        ui.peek_until = now_ms + PEEK_MS;
    }
}

static void on_long_press(void)
{
    if (ui.has_frame && ui.frame.has_alert) {
        ui.dismissed_seq = ui.frame.alert.seq;
        ui.frame.has_alert = false;
        active_on_frame(&ui.frame);
        link_action("dismiss", ui.dismissed_seq);
    } else {
        link_action("long_press", -1);
    }
}

// ------------------------------------------------------------ Kurze Meldungen und Sender für Clip/Auswahl
static char flash_text[96];
static float flash_t = 99.f;
static bool clip_saving;
static const char *pick_done;

static void flash(const char *s)
{
    sb_t b;
    sb_init(&b, flash_text, sizeof(flash_text));
    sb_str(&b, s);
    flash_t = 0.f;
}

/** Meldung unten als Pille (wie DisplayView.drawFlash). */
static void draw_flash(gfx_buf_t *b, float dt)
{
    if (!flash_text[0] || flash_t > 3.5f) return;
    flash_t += dt;
    float a = flash_t < 3.f ? 1.f : fmaxf(0.f, 1.f - (flash_t - 3.f) / 0.5f);
    float tw = gfx_text_width(flash_text, 17.f, false), cx = BOARD_W / 2.f, cy = BOARD_H - 44.f;
    gfx_round_rect(b, cx - tw / 2.f - 22.f, cy - 24.f, cx + tw / 2.f + 22.f, cy + 14.f, 19.f, 0x202020, a * 0.88f);
    gfx_text(b, cx, cy + 1.f, flash_text, 17.f, false, 0xF4F2EC, a, GFX_CENTER);
}

static void on_clip(const char *op, const char *edit)
{
    if (strcmp(op, "save") == 0) clip_saving = true;
    if (strcmp(op, "discard") == 0) clip_saving = false;
    link_send_clip(op, edit);
}

static void on_pick(int ti, int ii, bool skip)
{
    pick_done = skip ? "Bleibt bei Wellenform" : "Titel und Bild übernommen";
    link_send_pick(ti, ii, skip);
}

// ------------------------------------------------------------ Messwerte für die Seite „Dieses Display“
static temperature_sensor_handle_t tsens;

static void device_sample(const dc_live_t *live, int bright, float busy_ms, int fps, int64_t now_ms)
{
    static device_vals_t v;
    sb_t s;
    float frame_ms = fps > 0 ? busy_ms / fps : 0.f;
    v.load = fps > 0 ? fminf(100.f, busy_ms / 10.f) : NAN;   // Rechenzeit pro Sekunde in %
    sb_init(&s, v.load_sub, sizeof(v.load_sub));
    sb_d1(&s, frame_ms);
    sb_str(&s, " ms · ");
    sb_int(&s, fps);
    sb_str(&s, " FPS");

    size_t pt = heap_caps_get_total_size(MALLOC_CAP_SPIRAM), pf = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    v.psram = pt > 0 ? (pt - pf) * 100.f / pt : NAN;
    sb_init(&s, v.psram_sub, sizeof(v.psram_sub));
    sb_d1(&s, (pt - pf) / 1048576.0);
    sb_str(&s, " / ");
    sb_int(&s, (long)((pt + 524288) / 1048576));
    sb_str(&s, " MB");

    size_t it = heap_caps_get_total_size(MALLOC_CAP_INTERNAL), inf = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    v.ram = it > 0 ? (it - inf) * 100.f / it : NAN;
    sb_init(&s, v.ram_sub, sizeof(v.ram_sub));
    sb_int(&s, (long)((it - inf) / 1024));
    sb_str(&s, " / ");
    sb_int(&s, (long)(it / 1024));
    sb_str(&s, " KB");

    v.bright = (float)bright;
    sb_init(&s, v.bright_sub, sizeof(v.bright_sub));
    sb_str(&s, live->night ? "Nachtmodus" : "Tag");

    float t = NAN;
    if (tsens && temperature_sensor_get_celsius(tsens, &t) != ESP_OK) t = NAN;
    v.temp = t;
    sb_init(&s, v.temp_sub, sizeof(v.temp_sub));
    sb_str(&s, "Chip");

    long up = (long)(now_ms / 1000);
    sb_init(&s, v.info[0], sizeof(v.info[0]));
    if (up >= 86400) {
        sb_int(&s, up / 86400);
        sb_str(&s, " d ");
        sb_int(&s, (up % 86400) / 3600);
        sb_str(&s, " h");
    } else {
        sb_int(&s, up / 3600);
        sb_str(&s, " h ");
        sb_int(&s, (up % 3600) / 60);
        sb_str(&s, " min");
    }
    sb_init(&s, v.info[1], sizeof(v.info[1]));
    sb_str(&s, live->linked ? "USB · live" : "keine Bridge");
    sb_init(&s, v.info[2], sizeof(v.info[2]));
    sb_str(&s, FW_VERSION);
    sb_init(&s, v.info[3], sizeof(v.info[3]));
    sb_str(&s, "ESP-IDF ");
    sb_str(&s, esp_get_idf_version());
    device_set(&v);
}

// ------------------------------------------------------------ Zeichnen
static float dim = 0.55f;

/** Laufzeit der PC-Seite (Morph, Leerlauf-Wechsel, Simulation) – nur, solange sie zu sehen ist (wie die App). */
static void step_main(const dc_config_t *c, float dt, bool linked, int64_t now_ms)
{
    bool want_idle = effective_idle(linked, now_ms);
    if (want_idle != ui.target_idle) start_morph(want_idle, c);
    step_morph(dt);
    float m = ui.morph;
    bool idle_settled = !ui.morphing && m >= 0.999f, active_settled = !ui.morphing && m <= 0.001f;
    update_idle_scene(c, dt, idle_settled, active_settled);
    bool matrix_shown = ui.idle_scene == 0 || show_leaving();
    if (matrix_shown || !active_settled) matrix_step(dt, idle_settled && ui.idle_scene == 0);
    if (ui.idle_scene != 0) show_step(dt);
}

/** PC-Seite zeichnen. partial: im ruhenden Leerlauf nur löschen, was dieser Puffer zuletzt gezeigt hat. */
static void draw_main(gfx_buf_t *b, gfx_box_t *dirty, bool partial)
{
    static const gfx_box_t all = {0, 0, BOARD_W, BOARD_H};
    float m = ui.morph;
    bool idle_settled = !ui.morphing && m >= 0.999f, active_settled = !ui.morphing && m <= 0.001f;
    bool matrix_shown = ui.idle_scene == 0 || show_leaving();
    if (idle_settled) {
        if (partial) {
            gfx_fill(b, dirty, 0);
            gfx_box_clear(dirty);
        } else {
            gfx_fill(b, &all, 0);
            *dirty = all;
        }
        if (matrix_shown && !show_leaving()) matrix_draw(b, dim, dirty);
        else show_draw(b, dim, dirty);
        return;
    }
    // Stats und Morph: ganzes Bild neu; die Punkte fliegen aus Ringen und Balken in die Figur
    gfx_fill(b, &all, 0);
    *dirty = all;
    if (active_settled) {
        active_draw(b, 1.f);
    } else {
        float aa = ui.target_idle ? 1.f - smoothstep(0.f, 0.45f, m) : smoothstep(0.55f, 1.f, 1.f - m);
        if (aa > 0.01f) active_draw(b, aa);
        if (ui.idle_scene == 0) matrix_draw_morph(b, m, ax, ay, ar, acol);
        else show_draw_morph(b, m, ax, ay, ar, acol);
    }
}

static void draw_page(gfx_buf_t *b, int id, float dt, bool linked, int64_t now_ms)
{
    static const gfx_box_t all = {0, 0, BOARD_W, BOARD_H};
    if (id == P_MAIN) {
        gfx_box_t d;
        draw_main(b, &d, false);
    } else if (id == P_WEATHER) {
        weather_draw(b, dt, linked, now_ms);   // malt den ganzen Himmel, kein Löschen nötig
    } else if (id == P_SETTINGS) {
        gfx_fill(b, &all, 0);
        settings_draw(b, dt, linked, now_ms);
    } else {
        gfx_fill(b, &all, 0);
        device_draw(b, dt);
    }
}

/** Zwei Seiten nebeneinander: die aktuelle um off verschoben, die Nachbarseite daneben. */
static void compose(uint16_t *dst, const uint16_t *cur, const uint16_t *other, int off)
{
    int W = BOARD_W;
    for (int y = 0; y < BOARD_H; y++) {
        uint16_t *d = dst + (size_t)y * W;
        const uint16_t *c = cur + (size_t)y * W, *o = other + (size_t)y * W;
        if (off >= 0) {   // nach rechts gezogen: vorherige Seite links
            memcpy(d, o + (W - off), (size_t)off * 2);
            memcpy(d + off, c, (size_t)(W - off) * 2);
        } else {
            int k = -off;
            memcpy(d, c + k, (size_t)(W - k) * 2);
            memcpy(d + (W - k), o, (size_t)k * 2);
        }
    }
}

static void render_task(void *arg)
{
    show_init(BOARD_W, BOARD_H);
    matrix_init(BOARD_W, BOARD_H);
    active_init(BOARD_W, BOARD_H);
    weather_init(BOARD_W, BOARD_H);
    device_init(BOARD_W, BOARD_H);
    settings_init(BOARD_W, BOARD_H, link_send_set);
    clip_init(BOARD_W, BOARD_H, on_clip);
    pick_init(BOARD_W, BOARD_H, on_pick);
    temperature_sensor_config_t tcfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(10, 80);
    if (temperature_sensor_install(&tcfg, &tsens) == ESP_OK) temperature_sensor_enable(tsens);
    else tsens = NULL;
    if (BOOT_TEST_PATTERN) test_pattern();

    uint16_t *bufs[2] = {NULL, NULL}, *off[2] = {NULL, NULL};
    gfx_box_t dirty[2];
    const gfx_box_t all = {0, 0, BOARD_W, BOARD_H};
    gfx_box_clear(&dirty[0]);
    gfx_box_clear(&dirty[1]);

    static dc_weather_t wx;
    static sm_model_t sm;
    static dc_clip_t cl;
    static dc_suggest_t sgg;
    uint32_t cfg_seen = 0, frame_seen = 0, wx_seen = 0, sm_seen = 0, cl_seen = 0, sg_seen = 0;
    int prev_page = P_MAIN;
    int bright_set = -1;
    bool ever_linked = false, was_linked = false;
    struct {
        bool down, moved, long_fired, rotating, settings;
        int x0, y0, lx, ly;
        int64_t t0;
    } touch = {0};
    int64_t last = now_us(), fps_t0 = last;
    int frames = 0, fps_shown = 0;
    float busy_ms = 0.f;

    for (;;) {
        int64_t t_start = now_us();
        dc_config_t c;
        dc_live_t live;
        config_get(&c, &live);
        if (config_version() != cfg_seen) {
            cfg_seen = config_version();
            show_configure(c.dots, c.weights, c.ndots, c.speed);
            matrix_configure(c.cols, c.rows, c.dot_size, c.speed, c.density, c.diagonal, c.dots, c.weights, c.ndots);
            active_set_config(&c);
            weather_set_config(&c);
            device_set_config(&c);
            settings_set_config(&c);
            clip_set_config(&c);
            pick_set_config(&c);
            active_set_weather(c.weather_on ? &wx : NULL);
            pages_configure(&c);
        }
        int bright = (int)lroundf((live.night ? c.night_brightness : c.brightness) * 100.f);
        if (bright != bright_set) {
            bright_set = bright;
            board_set_brightness(bright);
        }

        int64_t now = now_us(), now_ms = now / 1000;
        float dt = (now - last) / 1e6f;
        last = now;
        if (dt > 0.1f) dt = 0.1f;

        // Bridge da? Sonst Wartetext wie in der App und Leerlauf gedämpft
        if (live.linked != was_linked) {
            was_linked = live.linked;
            if (live.linked) ever_linked = true;
            active_set_waiting(live.linked ? NULL
                                           : (ever_linked ? "Verbindung zum PC unterbrochen …" : "Warte auf PC …"));
        }
        dim += ((live.linked ? 1.f : 0.55f) - dim) * fminf(1.f, dt * 4.f);

        dc_frame_t fr;
        if (frame_fetch(&fr, &frame_seen)) take_frame(&fr, now_ms);
        if (settings_fetch(&sm, &sm_seen)) settings_set_model(&sm);
        if (clip_fetch(&cl, &cl_seen)) {   // Editor öffnen (neuer Clip) bzw. schließen (gespeichert/verworfen)
            bool was = clip_active();
            clip_set(&cl);
            if (was && !clip_active()) flash(clip_saving ? "Gespeichert – liegt auf dem nächsten freien Stream-Deck-Platz" : "Clip verworfen");
            if (was != clip_active()) clip_saving = false;
        }
        if (suggest_fetch(&sgg, &sg_seen)) {
            bool was = pick_active();
            pick_set(&sgg);
            if (was && !pick_active()) {
                flash(pick_done ? pick_done : "Auswahl geschlossen");
                pick_done = NULL;
            }
        }
        if (weather_fetch(&wx, &wx_seen)) {
            weather_set(&wx);
            active_set_weather(c.weather_on ? &wx : NULL);
        }

        // Touch: waagerecht wischen blättert die Seiten, auf Kugel/Formen dreht es die Figur;
        // Tippen öffnet den Alert bzw. zeigt kurz die andere Ansicht, langes Drücken verwirft den Alert
        bool can_rotate = pg.cur == 0 && pg.slide == 0.f && ui.idle_scene != 0 && !ui.morphing && ui.morph >= 0.999f
                          && !show_leaving();
        int tx, ty;
        bool touching = board_touch(&tx, &ty);
        bool overlay = clip_active() || pick_active();   // Clip-Editor / Auswahl liegen über allem
        if (overlay) {
            if (touching && !touch.down) {
                touch.down = true;
                touch.lx = tx;
                touch.ly = ty;
                if (clip_active()) clip_down((float)tx, (float)ty);
                else pick_down((float)tx, (float)ty);
            } else if (touching) {
                touch.lx = tx;
                touch.ly = ty;
                if (clip_active()) clip_move((float)tx, (float)ty);
                else pick_move((float)tx, (float)ty);
            } else if (touch.down) {
                touch.down = false;
                if (clip_active()) clip_up((float)touch.lx, (float)touch.ly);
                else pick_up((float)touch.lx, (float)touch.ly);
            }
            pg.touched_at = now_ms;
            touch.moved = true;   // kein Tippen/Wischen auf der Seite darunter
        } else if (touching && !touch.down) {
            touch.down = true;
            touch.moved = touch.long_fired = touch.rotating = false;
            touch.x0 = touch.lx = tx;
            touch.y0 = touch.ly = ty;
            touch.t0 = now_ms;
            pg.paging = false;
            if (pg.slide != 0.f) finish_slide();   // Einrasten läuft noch: sofort abschließen
            pg.auto_return = false;
            pg.touched_at = now_ms;
            touch.settings = pg.ids[pg.cur] == P_SETTINGS;
            if (touch.settings) settings_down((float)tx, (float)ty, now_ms);
        } else if (touching) {
            int dx = tx - touch.x0, dy = ty - touch.y0;
            if (!touch.moved && (abs(dx) > TAP_SLOP || abs(dy) > TAP_SLOP)) touch.moved = true;
            // Einstellungen scrollen / Auswahlliste / −/+ halten: dann nicht blättern
            bool used = touch.settings && !pg.paging && settings_move((float)tx, (float)ty, now_ms);
            if (used) touch.long_fired = true;
            if (!used && !touch.rotating && !pg.paging && !can_rotate && abs(dx) > 22 && abs(dx) > abs(dy) * 1.4f) {
                pg.paging = true;   // waagerecht gewischt: Seite wechseln
                if (touch.settings) settings_cancel();
            }
            if (used) {
            } else if (pg.paging) {
                pg.slide = pg.target = fmaxf(-BOARD_W, fminf(BOARD_W, (float)dx));
            } else {
                if (!touch.rotating && can_rotate && hypotf((float)dx, (float)dy) > 14.f) touch.rotating = true;
                if (touch.rotating) show_drag((float)(tx - touch.lx), (float)(ty - touch.ly), now_ms);
            }
            // langes Drücken: nicht auf der Einstellungsseite (dort halten −/+ gedrückt)
            if (!touch.settings && !touch.moved && !touch.long_fired && now_ms - touch.t0 >= LONG_PRESS_MS) {
                touch.long_fired = true;
                on_long_press();
            }
            touch.lx = tx;
            touch.ly = ty;
            pg.touched_at = now_ms;
        } else if (touch.down) {
            touch.down = false;
            if (pg.paging) {
                pg.paging = false;
                float dx = (float)(touch.lx - touch.x0);
                bool fling = fabsf(dx) > 50.f && now_ms - touch.t0 < 280;
                pg.target = dx < -BOARD_W * 0.2f || (fling && dx < 0) ? -BOARD_W
                            : dx > BOARD_W * 0.2f || (fling && dx > 0) ? BOARD_W : 0.f;
            } else if (touch.rotating) {
                show_release();
            } else if (touch.settings) {
                settings_up((float)touch.lx, (float)touch.ly, now_ms);
            } else if (!touch.moved && !touch.long_fired && pg.cur == 0 && pg.slide == 0.f) {
                on_tap(now_ms);
            }
        }
        update_paging(dt, now_ms);
        if (prev_page == P_SETTINGS && pg.ids[pg.cur] != P_SETTINGS) settings_reset();   // Offenes sofort senden
        prev_page = pg.ids[pg.cur];

        int other = pg.slide < 0.f ? (pg.cur + 1) % pg.n : (pg.cur + pg.n - 1) % pg.n;
        bool main_vis = pg.cur == 0 || (pg.slide != 0.f && other == 0);
        if (main_vis) step_main(&c, dt, live.linked, now_ms);
        link_set_mode_idle(ui.morph > 0.5f);
        active_step(dt, now_ms);

        uint16_t *fb = board_back_buffer();
        int idx = fb == bufs[0] ? 0 : (fb == bufs[1] ? 1 : (bufs[0] ? 1 : 0));
        bufs[idx] = fb;
        gfx_buf_t b = {fb, BOARD_W, BOARD_H};
        int cur_id = pg.ids[pg.cur];
        if (overlay) {
            if (clip_active()) clip_draw(&b, dt);
            else pick_draw(&b, dt);
            dirty[idx] = all;
        } else if (pg.slide == 0.f) {
            if (cur_id == P_MAIN) draw_main(&b, &dirty[idx], true);
            else {
                draw_page(&b, cur_id, dt, live.linked, now_ms);
                dirty[idx] = all;
            }
        } else {
            // Beim Blättern beide Seiten fertig zeichnen und verschoben zusammensetzen
            if (!off[0]) {
                for (int i = 0; i < 2; i++)
                    off[i] = heap_caps_malloc((size_t)BOARD_W * BOARD_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            }
            if (off[0] && off[1]) {
                gfx_buf_t pa = {off[0], BOARD_W, BOARD_H}, pb = {off[1], BOARD_W, BOARD_H};
                draw_page(&pa, cur_id, dt, live.linked, now_ms);
                draw_page(&pb, pg.ids[other], dt, live.linked, now_ms);
                compose(fb, off[0], off[1], (int)lroundf(pg.slide));
            }
            dirty[idx] = all;
        }
        if (!overlay && (pg.cur != 0 || pg.slide != 0.f)) draw_page_dots(&b, c.accent);
        draw_flash(&b, dt);
        busy_ms += (now_us() - t_start) / 1000.f;
        board_present(fb);

        frames++;
        if (now - fps_t0 >= 1000000) {
            link_set_fps(frames);
            fps_shown = frames;
            ESP_LOGD(TAG, "%d fps", frames);
            device_sample(&live, bright_set, busy_ms, fps_shown, now_ms);
            busy_ms = 0.f;
            frames = 0;
            fps_t0 = now;
        }
        // Bildrate begrenzen: anim.fps, auf der Wetter-Seite höchstens 30 (ohne Animation 5) – Himmel braucht keine 60
        int fps_max = c.fps > 0 ? c.fps : 60;
        if (cur_id == P_WEATHER && pg.slide == 0.f && !pg.paging) fps_max = fps_max < 30 ? fps_max : (c.weather_anim ? 30 : 5);
        if (fps_max < 58) {
            int64_t spent = now_us() - t_start, period = 1000000 / fps_max;
            if (spent < period) vTaskDelay(pdMS_TO_TICKS((period - spent) / 1000) + 1);
        }
    }
}

void app_main(void)
{
    config_init();
    ESP_ERROR_CHECK(board_init());
    chime_init();
    link_start();
    xTaskCreatePinnedToCore(render_task, "render", 12288, NULL, 6, NULL, 1);
}
