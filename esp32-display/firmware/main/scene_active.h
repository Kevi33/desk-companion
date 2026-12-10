// Stats-Ansicht (Aktiv-Modus), portiert aus ActiveScene.java: Kopfzeile mit Slime-Maskottchen,
// Status und Uhr; Punkt-Ringe für CPU/GPU/RAM, Netz-Kachel; Claude-Karten mit Prozent, Balken,
// Pace-Marker und Reset-Countdown; Task-Fortschritt bzw. Alert-Banner unten.
// Reines Zeichnen ohne ESP-Abhängigkeiten (läuft auch in der PC-Vorschau).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "frame.h"
#include "gfx.h"

void active_init(int w, int h);
void active_set_config(const dc_config_t *c);
/** Text statt des Status, solange keine Bridge da ist (NULL = verbunden). */
void active_set_waiting(const char *text);
/** Neuer Frame: Zielwerte setzen (Werte gleiten wie in der App). */
void active_on_frame(const dc_frame_t *f);
/** Animationen weiterrechnen; now_ms = Monotonzeit wie dc_frame_t.rx_ms (für die Uhr). */
void active_step(float dt, int64_t now_ms);
/** Zeichnet die Ansicht. alpha < 1 dunkelt alles ab (Überblendung in den Leerlauf). */
void active_draw(gfx_buf_t *b, float alpha);
/**
 * Morph-Anker: Punkte der Ringe, Limit-Balken und Netz-Kachel, nach x sortiert auf die n Punkte der
 * Leerlauf-Figur verteilt (order = deren Indizes nach x).
 */
void active_anchors(float *ax, float *ay, float *ar, uint32_t *acol, const int *order, int n);
/** Kleines Wetter in der Kopfzeile (NULL oder !valid = keins, z. B. weather.enabled aus). */
void active_set_weather(const dc_weather_t *w);
