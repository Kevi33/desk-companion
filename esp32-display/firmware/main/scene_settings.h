// Wisch-Seite „Einstellungen“ (Port von SettingsScene.java, Querformat): Kategorien links, Einträge rechts.
// Schalter tippen, Zahlen/Uhrzeiten mit −/+ (gedrückt halten wiederholt), Auswahlen über eine Liste.
// Änderungen werden 0,45 s gesammelt und als ein "set" verschickt (Sender von außen, damit die Vorschau ohne
// Verbindung auskommt).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "gfx.h"
#include "settings_model.h"

typedef void (*settings_send_fn)(const char *cfg_json);

void settings_init(int w, int h, settings_send_fn send);
void settings_set_config(const dc_config_t *c);
/** Neue Liste von der Bridge (das Modell wird kopiert). */
void settings_set_model(const sm_model_t *m);
void settings_draw(gfx_buf_t *b, float dt, bool connected, int64_t now_ms);

void settings_down(float x, float y, int64_t now_ms);
/** true, wenn die Seite die Bewegung selbst nutzt (Scrollen, Auswahlliste, −/+ halten) – dann nicht blättern. */
bool settings_move(float x, float y, int64_t now_ms);
void settings_up(float x, float y, int64_t now_ms);
void settings_cancel(void);
/** Seite verlassen: Auswahl schließen, Offenes sofort senden. */
void settings_reset(void);
bool settings_overlay_open(void);
