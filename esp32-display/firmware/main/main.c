// Desk Companion – Firmware fürs ESP32-P4-Touchdisplay (Nachfolger der Android-App aufs Xperia U).
#include <math.h>
#include <string.h>
#include "board.h"
#include "chime.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "link.h"
#include "scene_show.h"

static const char *TAG = "main";

// Beim Start kurz Farbbalken zeigen (Rot, Grün, Blau, Weiß): prüft Farbreihenfolge und Pixeltakt am neuen Board
#define BOOT_TEST_PATTERN 1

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

static int idle_mode(const char *idle)
{
    // Kugel und Formen gibt es schon; Matrix und Wechsel zeigen bis zur Portierung die Formen
    return strcmp(idle, "kugel") == 0 ? SHOW_KUGEL : SHOW_FORMEN;
}

static void render_task(void *arg)
{
    show_init(BOARD_W, BOARD_H);
    if (BOOT_TEST_PATTERN) test_pattern();

    uint16_t *bufs[2] = {NULL, NULL};
    gfx_box_t dirty[2];
    gfx_box_clear(&dirty[0]);
    gfx_box_clear(&dirty[1]);

    uint32_t cfg_seen = 0;
    int bright_set = -1;
    bool was_touch = false;
    int tx0 = 0, ty0 = 0;
    int64_t last = now_us(), fps_t0 = last;
    int frames = 0;

    for (;;) {
        dc_config_t c;
        dc_live_t live;
        config_get(&c, &live);
        if (config_version() != cfg_seen) {
            cfg_seen = config_version();
            show_configure(c.dots, c.weights, c.ndots, c.speed);
            int m = idle_mode(c.idle);
            if (m != show_mode()) show_set_mode(m);
        }
        int bright = (int)lroundf((live.night ? c.night_brightness : c.brightness) * 100.f);
        if (bright != bright_set) {
            bright_set = bright;
            board_set_brightness(bright);
        }

        int tx, ty;
        bool touching = board_touch(&tx, &ty);
        if (touching) {
            if (was_touch) show_drag((float)(tx - tx0), (float)(ty - ty0), now_us() / 1000);
            tx0 = tx;
            ty0 = ty;
        } else if (was_touch) {
            show_release();
        }
        was_touch = touching;

        int64_t now = now_us();
        float dt = (now - last) / 1e6f;
        last = now;
        if (dt > 0.1f) dt = 0.1f;
        show_step(dt);

        uint16_t *fb = board_back_buffer();
        int idx = fb == bufs[0] ? 0 : (fb == bufs[1] ? 1 : (bufs[0] ? 1 : 0));
        bufs[idx] = fb;
        gfx_buf_t b = {fb, BOARD_W, BOARD_H};
        gfx_fill(&b, &dirty[idx], 0);      // nur löschen, was dieser Puffer zuletzt gezeigt hat
        gfx_box_clear(&dirty[idx]);
        show_draw(&b, 1.f, &dirty[idx]);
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
    xTaskCreatePinnedToCore(render_task, "render", 8192, NULL, 6, NULL, 1);
}
