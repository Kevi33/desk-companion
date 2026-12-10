// Wisch-Seite „Dieses Display“ (Gegenstück zu PhoneScene.java): Werte des ESP32-P4 selbst.
// Gemessen wird in main.c (Plattform), hier nur gezeichnet – so läuft die Seite auch in der PC-Vorschau.
#pragma once
#include <stdbool.h>
#include "config.h"
#include "gfx.h"

typedef struct {
    float load, psram, ram, bright, temp;   // Prozent bzw. °C; NaN = unbekannt
    char load_sub[32], psram_sub[32], ram_sub[32], bright_sub[32], temp_sub[32];
    char info[4][48];                       // Laufzeit, Verbindung, Firmware, System
} device_vals_t;

void device_init(int w, int h);
void device_set_config(const dc_config_t *c);
/** Neue Messwerte (etwa einmal pro Sekunde); die Ringe gleiten weich dorthin. */
void device_set(const device_vals_t *v);
void device_draw(gfx_buf_t *b, float dt);
