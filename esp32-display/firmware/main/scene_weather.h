// Wisch-Seite „Wetter“, portiert aus WeatherScene.java: animierter Himmel passend zu Wetter und Tageszeit
// (weiche Regler für Bewölkung, Regen, Schnee, Nebel, Gewitter, Nacht, Dämmerung), Sonne und Mond am echten
// Stand, darüber Temperatur, Stundenverlauf, 7 Tage und Sonnenbogen.
// Reines Zeichnen ohne ESP-Abhängigkeiten (läuft auch in der PC-Vorschau).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "frame.h"
#include "gfx.h"

void weather_init(int w, int h);
void weather_set_config(const dc_config_t *c);
/** Neues Wetter (valid = false: noch keins). */
void weather_set(const dc_weather_t *w);
/** PC-Zeit aus dem letzten Frame: Ortszeit für Tag/Nacht und Sonnenstand, Epoch für das Alter der Daten. */
void weather_set_clock(int64_t local_ms, int64_t server_ms, int64_t rx_ms);
/** Rechnet weiter und zeichnet die ganze Seite (deckt alles ab). now_ms = Monotonzeit wie rx_ms. */
void weather_draw(gfx_buf_t *b, float dt, bool connected, int64_t now_ms);
