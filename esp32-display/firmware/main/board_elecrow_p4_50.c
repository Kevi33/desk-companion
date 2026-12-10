// Elecrow CrowPanel Advance 5" ESP32-P4 (DHE04005D), 800×480 IPS über RGB, Touch GT911.
// Pins und Timings aus den ESP-IDF-Beispielen des Herstellers (Lesson07, Ordner peripheral/).
// Hintergrundlicht, Verstärker-Freigabe und Touch-Reset hängen an einem STC8H1K-Koprozessor (I2C 0x2F).
#include <string.h>
#include "board.h"
#include "chime.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_check.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "board";

// ---------------------------------------------------------------- Display (RGB, 16 Bit)
// Der Hersteller nimmt 18 MHz (≈ 42 Bilder/s). Für 60 Bilder/s braucht es
// (800+4+8+8) × (480+4+16+16) × 60 ≈ 25,4 MHz. Am echten Board prüfen; bei Bildfehlern zurück auf 18 MHz.
#define LCD_PCLK_HZ (26 * 1000 * 1000)
#define LCD_HSYNC_PW 4
#define LCD_HBP 8
#define LCD_HFP 8
#define LCD_VSYNC_PW 4
#define LCD_VBP 16
#define LCD_VFP 16
#define PIN_HSYNC 40
#define PIN_VSYNC 41
#define PIN_DE 2
#define PIN_PCLK 3
static const int PIN_DATA[16] = {8, 7, 6, 5, 4,          // B0..B4
                                 14, 13, 12, 11, 10, 9,  // G0..G5
                                 19, 18, 17, 16, 15};    // R0..R4

// ---------------------------------------------------------------- I2C, Koprozessor, Touch, Ton
#define I2C_PORT 0
#define PIN_SDA 45
#define PIN_SCL 46
#define STC8_ADDR 0x2F
#define STC8_REG_GPIO_SET 0x18
#define STC8_REG_PWM 0x20
#define STC8_OUT_TP_RST 0
#define STC8_OUT_AUDIO_SD 2
#define STC8_OUT_LCD_BL_POWER 3
#define STC8_PWM_LCD_BL 0
#define PIN_TP_INT 42
#define PIN_TP_RST 36
#define PIN_I2S_LRCK 21
#define PIN_I2S_BCLK 22
#define PIN_I2S_DOUT 23

static esp_lcd_panel_handle_t panel;
static uint16_t *fbs[2];
static int front;                       // Index des angezeigten Puffers
static SemaphoreHandle_t fb_free;       // gegeben, sobald der alte Puffer frei ist
static i2c_master_bus_handle_t i2c_bus;
static i2c_master_dev_handle_t stc8;
static esp_lcd_touch_handle_t touch;
static i2s_chan_handle_t i2s_tx;
static bool audio_on;

const char *board_name(void) { return "elecrow-p4-50"; }

static esp_err_t stc8_write(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    esp_err_t err = ESP_FAIL;
    for (int tries = 0; tries < 3 && err != ESP_OK; tries++) {
        err = i2c_master_transmit(stc8, buf, 2, 100);
        if (err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(5));
    }
    return err;
}

static bool IRAM_ATTR on_fb_done(esp_lcd_panel_handle_t p, const esp_lcd_rgb_panel_event_data_t *e, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(fb_free, &woken);
    return woken == pdTRUE;
}

static esp_err_t display_init(void)
{
    esp_lcd_rgb_panel_config_t cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz = LCD_PCLK_HZ,
            .h_res = BOARD_W,
            .v_res = BOARD_H,
            .hsync_pulse_width = LCD_HSYNC_PW,
            .hsync_back_porch = LCD_HBP,
            .hsync_front_porch = LCD_HFP,
            .vsync_pulse_width = LCD_VSYNC_PW,
            .vsync_back_porch = LCD_VBP,
            .vsync_front_porch = LCD_VFP,
            .flags = {.pclk_active_neg = 1, .pclk_idle_high = 1},
        },
        .data_width = 16,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565,
        .num_fbs = 2,
        .dma_burst_size = 64,
        .hsync_gpio_num = PIN_HSYNC,
        .vsync_gpio_num = PIN_VSYNC,
        .de_gpio_num = PIN_DE,
        .pclk_gpio_num = PIN_PCLK,
        .disp_gpio_num = GPIO_NUM_NC,
        .flags = {.fb_in_psram = 1},
    };
    for (int i = 0; i < 16; i++) cfg.data_gpio_nums[i] = PIN_DATA[i];
    ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, &panel), TAG, "RGB-Panel");
    fb_free = xSemaphoreCreateBinary();
    esp_lcd_rgb_panel_event_callbacks_t cbs = {.on_frame_buf_complete = on_fb_done};
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_register_event_callbacks(panel, &cbs, NULL), TAG, "Callbacks");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "Reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "Init");
    void *a, *b;
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_get_frame_buffer(panel, 2, &a, &b), TAG, "Bildpuffer");
    fbs[0] = a;
    fbs[1] = b;
    memset(fbs[0], 0, BOARD_W * BOARD_H * 2);
    memset(fbs[1], 0, BOARD_W * BOARD_H * 2);
    esp_lcd_panel_draw_bitmap(panel, 0, 0, BOARD_W, BOARD_H, fbs[1]);   // schreibt den Cache zurück
    esp_lcd_panel_draw_bitmap(panel, 0, 0, BOARD_W, BOARD_H, fbs[0]);
    front = 0;
    xSemaphoreGive(fb_free);   // Puffer 1 ist frei
    return ESP_OK;
}

uint16_t *board_back_buffer(void)
{
    // Kommt der Wechsel nicht (z. B. Panel hängt), nach 50 ms trotzdem weiterzeichnen
    xSemaphoreTake(fb_free, pdMS_TO_TICKS(50));
    return fbs[front ^ 1];
}

void board_present(uint16_t *fb)
{
    front = fb == fbs[1] ? 1 : 0;
    xSemaphoreTake(fb_free, 0);   // alte Freigabe verwerfen, auf den neuen Wechsel warten
    esp_lcd_panel_draw_bitmap(panel, 0, 0, BOARD_W, BOARD_H, fb);
}

void board_set_brightness(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    stc8_write(STC8_REG_PWM + STC8_PWM_LCD_BL, (uint8_t)pct);
}

// ---------------------------------------------------------------- Touch
static esp_err_t touch_init(void)
{
    // GT911-Adresse 0x5D: INT beim Loslassen des Resets auf Low halten
    gpio_config_t io = {.pin_bit_mask = (1ULL << PIN_TP_INT) | (1ULL << PIN_TP_RST), .mode = GPIO_MODE_OUTPUT};
    gpio_config(&io);
    gpio_set_level(PIN_TP_INT, 0);
    gpio_set_level(PIN_TP_RST, 0);
    stc8_write(STC8_REG_GPIO_SET + STC8_OUT_TP_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_TP_RST, 1);
    stc8_write(STC8_REG_GPIO_SET + STC8_OUT_TP_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_direction(PIN_TP_INT, GPIO_MODE_INPUT);
    vTaskDelay(pdMS_TO_TICKS(60));

    esp_lcd_panel_io_handle_t tp_io;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_cfg.scl_speed_hz = 400000;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(i2c_bus, &io_cfg, &tp_io), TAG, "Touch-IO");
    esp_lcd_touch_io_gt911_config_t gt = {.dev_addr = io_cfg.dev_addr};
    esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_W,
        .y_max = BOARD_H,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
        .driver_data = &gt,
    };
    return esp_lcd_touch_new_i2c_gt911(tp_io, &tp_cfg, &touch);
}

bool board_touch(int *x, int *y)
{
    if (!touch) return false;
    if (esp_lcd_touch_read_data(touch) != ESP_OK) return false;
    esp_lcd_touch_point_data_t pt[1];
    uint8_t n = 0;
    if (esp_lcd_touch_get_data(touch, pt, &n, 1) != ESP_OK || n == 0) return false;
    *x = pt[0].x;
    *y = pt[0].y;
    return true;
}

// ---------------------------------------------------------------- Ton (NS4168 über I2S)
static esp_err_t audio_init(void)
{
    i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    ch.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&ch, &i2s_tx, NULL), TAG, "I2S-Kanal");
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(CHIME_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = GPIO_NUM_NC,
            .bclk = PIN_I2S_BCLK,
            .ws = PIN_I2S_LRCK,
            .dout = PIN_I2S_DOUT,
            .din = GPIO_NUM_NC,
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(i2s_tx, &std), TAG, "I2S-Modus");
    return i2s_channel_enable(i2s_tx);
}

void board_audio_enable(bool on)
{
    if (on == audio_on) return;
    audio_on = on;
    stc8_write(STC8_REG_GPIO_SET + STC8_OUT_AUDIO_SD, on ? 1 : 0);
}

void board_audio_write(const int16_t *stereo, size_t frames)
{
    if (!i2s_tx) return;
    size_t done;
    i2s_channel_write(i2s_tx, stereo, frames * 4, &done, portMAX_DELAY);
}

// ---------------------------------------------------------------- Start
esp_err_t board_init(void)
{
    i2c_master_bus_config_t bus = {
        .i2c_port = I2C_PORT,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &i2c_bus), TAG, "I2C");
    i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = STC8_ADDR, .scl_speed_hz = 400000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(i2c_bus, &dev, &stc8), TAG, "STC8");

    stc8_write(STC8_REG_PWM + STC8_PWM_LCD_BL, 0);   // dunkel, bis das erste Bild steht
    ESP_RETURN_ON_ERROR(display_init(), TAG, "Display");
    stc8_write(STC8_REG_GPIO_SET + STC8_OUT_LCD_BL_POWER, 1);

    if (touch_init() != ESP_OK) ESP_LOGW(TAG, "Touch nicht gefunden – läuft ohne weiter");
    if (audio_init() != ESP_OK) ESP_LOGW(TAG, "Ton nicht verfügbar");
    board_audio_enable(true);
    ESP_LOGI(TAG, "Elecrow 5\" bereit: %d×%d, PCLK %d MHz", BOARD_W, BOARD_H, LCD_PCLK_HZ / 1000000);
    return ESP_OK;
}
