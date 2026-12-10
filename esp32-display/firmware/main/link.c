#include "link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "chime.h"
#include "cJSON.h"
#include "config.h"
#include "frame.h"
#include "settings_model.h"
#include "clip_data.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "link";

#define LINK_UART UART_NUM_0
#define LINK_BAUD 2000000
#define RX_RING (32 * 1024)
#define MAX_LINE (96 * 1024)     // Frames mit cfg sind bis etwa 40 KB groß
#define HELLO_MS 1000
#define STATUS_MS 2000
#define SILENCE_MS 10000         // so lange ohne Frame gilt die Bridge als weg
#define RESYNC_MS 3000

static char dev_id[18];
static volatile int fps_now;
static volatile bool mode_idle = true;
static SemaphoreHandle_t tx_lock;

void link_set_fps(int fps) { fps_now = fps; }
void link_set_mode_idle(bool idle) { mode_idle = idle; }

void link_send(const char *json)
{
    xSemaphoreTake(tx_lock, portMAX_DELAY);
    uart_write_bytes(LINK_UART, json, strlen(json));
    uart_write_bytes(LINK_UART, "\n", 1);
    xSemaphoreGive(tx_lock);
}

void link_action(const char *action, int seq)
{
    char buf[160];
    if (seq >= 0) {
        snprintf(buf, sizeof(buf), "{\"type\":\"action\",\"id\":\"%s\",\"action\":\"%s\",\"seq\":%d}", dev_id, action,
                 seq);
    } else {
        snprintf(buf, sizeof(buf), "{\"type\":\"action\",\"id\":\"%s\",\"action\":\"%s\"}", dev_id, action);
    }
    link_send(buf);
}

void link_send_set(const char *cfg_json)
{
    size_t n = strlen(cfg_json) + 64;
    char *buf = malloc(n);
    if (!buf) return;
    snprintf(buf, n, "{\"type\":\"set\",\"id\":\"%s\",\"cfg\":%s}", dev_id, cfg_json);
    link_send(buf);
    free(buf);
}

void link_send_clip(const char *op, const char *edit_json)
{
    size_t n = (edit_json ? strlen(edit_json) : 0) + 96;
    char *buf = malloc(n);
    if (!buf) return;
    snprintf(buf, n, "{\"type\":\"clip\",\"id\":\"%s\",\"op\":\"%s\"%s%s}", dev_id, op, edit_json ? ",\"edit\":" : "",
             edit_json ? edit_json : "");
    link_send(buf);
    free(buf);
}

void link_send_pick(int ti, int ii, bool skip)
{
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"type\":\"clip\",\"id\":\"%s\",\"op\":\"%s\",\"ti\":%d,\"ii\":%d}", dev_id,
             skip ? "skip" : "pick", ti, ii);
    link_send(buf);
}

static void send_hello(void)
{
    char buf[200];
    snprintf(buf, sizeof(buf),
             "{\"type\":\"hello\",\"kind\":\"esp32-display\",\"proto\":1,\"id\":\"%s\",\"board\":\"%s\","
             "\"w\":%d,\"h\":%d,\"fw\":\"%s\"}",
             dev_id, board_name(), BOARD_W, BOARD_H, FW_VERSION);
    link_send(buf);
}

static void send_status(bool screen, const char *mode, int rev)
{
    char buf[256];
    snprintf(buf, sizeof(buf),
             "{\"type\":\"status\",\"id\":\"%s\",\"app\":\"%s\",\"model\":\"%s\",\"fps\":%d,\"w\":%d,\"h\":%d,"
             "\"screen\":%s,\"mode\":\"%s\",\"rev\":%d}",
             dev_id, FW_VERSION, board_name(), fps_now, BOARD_W, BOARD_H, screen ? "true" : "false", mode, rev);
    link_send(buf);
}

// ------------------------------------------------------------ Frames auswerten
static bool seeded;
static int last_chime_seq;
static int64_t last_frame_ms, last_resync_ms;
static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void ring(const char *kind, const dc_config_t *c, bool night)
{
    if (night && c->night_mute) return;
    if (strcmp(kind, "alert") == 0 && !c->sound_alert) return;
    if (strcmp(kind, "reset") == 0 && !c->sound_reset) return;
    chime_play(kind, c->volume);
}

static void handle_frame(const cJSON *o)
{
    dc_config_t c;
    dc_live_t live;
    config_get(&c, &live);

    const cJSON *cfg = cJSON_GetObjectItemCaseSensitive(o, "cfg");
    if (cJSON_IsObject(cfg)) {
        config_parse(&c, cfg);
        config_set(&c);
        const cJSON *ui = cJSON_GetObjectItemCaseSensitive(cfg, "ui");
        settings_store(cJSON_IsObject(ui) ? ui : NULL, c.rev);
        ESP_LOGI(TAG, "Konfiguration rev %d", c.rev);
    }
    live.night = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "night"));
    live.idle = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "idle"));
    live.linked = true;
    config_set_live(&live);

    if (cJSON_HasObjectItem(o, "cl")) clip_store(cJSON_GetObjectItemCaseSensitive(o, "cl"));
    if (cJSON_HasObjectItem(o, "sg")) suggest_store(cJSON_GetObjectItemCaseSensitive(o, "sg"));

    static dc_frame_t fr;   // nur der Link-Task schreibt hinein
    frame_parse(&fr, o, now_ms());
    frame_store(&fr);

    // Wetter kommt nur bei neuer Revision mit (null = aus)
    if (cJSON_HasObjectItem(o, "wx")) {
        static dc_weather_t wx;   // groß, darum nicht auf dem Stack
        weather_parse(&wx, cJSON_GetObjectItemCaseSensitive(o, "wx"));
        weather_store(&wx);
    }

    const cJSON *ch = cJSON_GetObjectItemCaseSensitive(o, "chime");
    if (cJSON_IsObject(ch)) {
        int seq = (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(ch, "seq"));
        const char *kind = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(ch, "kind"));
        if (!seeded) {
            last_chime_seq = seq;        // alte Töne nach dem Verbinden nicht nachspielen
        } else if (seq != last_chime_seq) {
            last_chime_seq = seq;
            if (kind) ring(kind, &c, live.night);
        }
    }
    seeded = true;

    // Fehlt uns die Konfiguration (z. B. Zeile verloren), die Bridge um alles bitten
    const cJSON *rev = cJSON_GetObjectItemCaseSensitive(o, "cfg_rev");
    if (cJSON_IsNumber(rev) && rev->valueint != c.rev && !cJSON_IsObject(cfg) && now_ms() - last_resync_ms > RESYNC_MS) {
        last_resync_ms = now_ms();
        link_send("{\"type\":\"resync\"}");
    }
    last_frame_ms = now_ms();
}

static void handle_line(char *line, size_t len)
{
    cJSON *o = cJSON_ParseWithLength(line, len);
    if (!o) return;   // Bootmeldungen oder abgeschnittene Zeilen
    if (cJSON_IsObject(o) && !cJSON_HasObjectItem(o, "type")) handle_frame(o);
    cJSON_Delete(o);
}

static void link_task(void *arg)
{
    char *line = heap_caps_malloc(MAX_LINE, MALLOC_CAP_SPIRAM);
    uint8_t *chunk = malloc(4096);
    size_t used = 0;
    bool dropping = false;
    int64_t next_hello = 0, next_status = 0;
    for (;;) {
        int n = uart_read_bytes(LINK_UART, chunk, 4096, pdMS_TO_TICKS(20));
        for (int i = 0; i < n; i++) {
            char ch = (char)chunk[i];
            if (ch == '\n') {
                if (!dropping && used > 0) handle_line(line, used);
                used = 0;
                dropping = false;
            } else if (!dropping) {
                if (used < MAX_LINE) {
                    line[used++] = ch;
                } else {
                    dropping = true;   // zu lang: bis zum Zeilenende verwerfen
                    used = 0;
                }
            }
        }
        int64_t now = now_ms();
        bool linked = last_frame_ms && now - last_frame_ms < SILENCE_MS;
        if (!linked && now >= next_hello) {
            if (last_frame_ms) {       // Bridge war weg: beim nächsten Frame neu anfangen
                last_frame_ms = 0;
                seeded = false;
                dc_live_t live;
                config_get(NULL, &live);
                live.linked = false;
                config_set_live(&live);
            }
            send_hello();
            next_hello = now + HELLO_MS;
        }
        if (linked && now >= next_status) {
            dc_config_t c;
            dc_live_t live;
            config_get(&c, &live);
            send_status(true, mode_idle ? "idle" : "active", c.rev);
            next_status = now + STATUS_MS;
        }
    }
}

void link_start(void)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_BASE);
    snprintf(dev_id, sizeof(dev_id), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    tx_lock = xSemaphoreCreateMutex();
    const uart_config_t cfg = {
        .baud_rate = LINK_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(LINK_UART, RX_RING, 8192, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(LINK_UART, &cfg));
    xTaskCreatePinnedToCore(link_task, "link", 6144, NULL, 5, NULL, 0);
    ESP_LOGI(TAG, "USB-Verbindung bereit, id %s, %d Baud", dev_id, LINK_BAUD);
}
