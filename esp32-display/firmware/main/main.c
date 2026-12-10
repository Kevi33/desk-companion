// Desk Companion – Firmware fürs ESP32-P4-Touchdisplay (Nachfolger der Android-App aufs Xperia U).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "chime.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "frame.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "link.h"
#include "scene_active.h"
#include "scene_matrix.h"
#include "scene_show.h"

static const char *TAG = "main";

// Beim Start kurz Farbbalken zeigen (Rot, Grün, Blau, Weiß): prüft Farbreihenfolge und Pixeltakt am neuen Board
#define BOOT_TEST_PATTERN 1

#define PEEK_MS 20000        // Tippen zeigt die jeweils andere Ansicht so lange
#define TAP_SLOP 22          // Pixel Bewegung, ab der aus Tippen Wischen wird (wie die App)
#define LONG_PRESS_MS 750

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
static void take_frame(const dc_frame_t *f)
{
    ui.frame = *f;
    ui.has_frame = true;
    if (ui.frame.has_alert && ui.frame.alert.seq == ui.dismissed_seq) ui.frame.has_alert = false;
    if (ui.frame.has_alert && ui.frame.alert.seq == ui.opened_seq) ui.frame.alert.opened = true;
    active_on_frame(&ui.frame);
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

static void render_task(void *arg)
{
    show_init(BOARD_W, BOARD_H);
    matrix_init(BOARD_W, BOARD_H);
    active_init(BOARD_W, BOARD_H);
    if (BOOT_TEST_PATTERN) test_pattern();

    uint16_t *bufs[2] = {NULL, NULL};
    gfx_box_t dirty[2];
    const gfx_box_t all = {0, 0, BOARD_W, BOARD_H};
    gfx_box_clear(&dirty[0]);
    gfx_box_clear(&dirty[1]);

    uint32_t cfg_seen = 0, frame_seen = 0;
    int bright_set = -1;
    bool ever_linked = false, was_linked = false;
    float dim = 0.55f;
    struct {
        bool down, moved, long_fired;
        int x0, y0, lx, ly;
        int64_t t0;
    } touch = {0};
    int64_t last = now_us(), fps_t0 = last;
    int frames = 0;

    for (;;) {
        dc_config_t c;
        dc_live_t live;
        config_get(&c, &live);
        if (config_version() != cfg_seen) {
            cfg_seen = config_version();
            show_configure(c.dots, c.weights, c.ndots, c.speed);
            matrix_configure(c.cols, c.rows, c.dot_size, c.speed, c.density, c.diagonal, c.dots, c.weights, c.ndots);
            active_set_config(&c);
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
        if (frame_fetch(&fr, &frame_seen)) take_frame(&fr);

        // Touch: Wischen dreht die Figur, Tippen öffnet den Alert bzw. zeigt kurz die andere Ansicht,
        // langes Drücken verwirft den Alert
        bool can_rotate = ui.idle_scene != 0 && !ui.morphing && ui.morph >= 0.999f && !show_leaving();
        int tx, ty;
        bool touching = board_touch(&tx, &ty);
        if (touching && !touch.down) {
            touch.down = true;
            touch.moved = touch.long_fired = false;
            touch.x0 = touch.lx = tx;
            touch.y0 = touch.ly = ty;
            touch.t0 = now_ms;
        } else if (touching) {
            if (!touch.moved && (abs(tx - touch.x0) > TAP_SLOP || abs(ty - touch.y0) > TAP_SLOP)) touch.moved = true;
            if (touch.moved && can_rotate) show_drag((float)(tx - touch.lx), (float)(ty - touch.ly), now_ms);
            if (!touch.moved && !touch.long_fired && now_ms - touch.t0 >= LONG_PRESS_MS) {
                touch.long_fired = true;
                on_long_press();
            }
            touch.lx = tx;
            touch.ly = ty;
        } else if (touch.down) {
            touch.down = false;
            if (touch.moved) {
                show_release();
            } else if (!touch.long_fired) {
                on_tap(now_ms);
            }
        }

        bool want_idle = effective_idle(live.linked, now_ms);
        if (want_idle != ui.target_idle) start_morph(want_idle, &c);
        step_morph(dt);
        link_set_mode_idle(ui.morph > 0.5f);
        float m = ui.morph;
        bool idle_settled = !ui.morphing && m >= 0.999f, active_settled = !ui.morphing && m <= 0.001f;
        update_idle_scene(&c, dt, idle_settled, active_settled);
        bool matrix_shown = ui.idle_scene == 0 || show_leaving();
        if (matrix_shown || !active_settled) matrix_step(dt, idle_settled && ui.idle_scene == 0);
        if (ui.idle_scene != 0) show_step(dt);
        active_step(dt, now_ms);

        uint16_t *fb = board_back_buffer();
        int idx = fb == bufs[0] ? 0 : (fb == bufs[1] ? 1 : (bufs[0] ? 1 : 0));
        bufs[idx] = fb;
        gfx_buf_t b = {fb, BOARD_W, BOARD_H};
        if (idle_settled) {
            // Leerlauf: nur löschen, was dieser Puffer zuletzt gezeigt hat
            gfx_fill(&b, &dirty[idx], 0);
            gfx_box_clear(&dirty[idx]);
            if (matrix_shown && !show_leaving()) matrix_draw(&b, dim, &dirty[idx]);
            else show_draw(&b, dim, &dirty[idx]);
        } else {
            // Stats und Morph: ganzes Bild neu; die Punkte fliegen aus Ringen und Balken in die Figur
            gfx_fill(&b, &all, 0);
            dirty[idx] = all;
            if (active_settled) {
                active_draw(&b, 1.f);
            } else {
                float aa = ui.target_idle ? 1.f - smoothstep(0.f, 0.45f, m) : smoothstep(0.55f, 1.f, 1.f - m);
                if (aa > 0.01f) active_draw(&b, aa);
                if (ui.idle_scene == 0) matrix_draw_morph(&b, m, ax, ay, ar, acol);
                else show_draw_morph(&b, m, ax, ay, ar, acol);
            }
        }
        board_present(fb);

        frames++;
        if (now - fps_t0 >= 1000000) {
            link_set_fps(frames);
            ESP_LOGD(TAG, "%d fps", frames);
            frames = 0;
            fps_t0 = now;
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
