// Gerätekonfiguration aus dem Frame-Feld "cfg" (gleiche Schlüssel wie Config.java).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define CFG_MAXPAL 8

typedef struct {
    int rev;
    uint32_t dots[CFG_MAXPAL];
    int weights[CFG_MAXPAL];
    int ndots;
    uint32_t accent;        // palette.accent (Alert-Banner, Spinner), sonst dots[0]
    float speed;            // anim.speed 0.2..3
    char idle[12];          // anim.idle: matrix | kugel | formen | wechsel
    int morph_ms;           // anim.morph_ms: Übergang Stats <-> Leerlauf
    int cols, rows;         // anim.cols/rows: Raster der Punktmatrix (quer)
    float dot_size;         // anim.dot_size: Punktradius im Verhältnis zum Abstand
    int cycle_min;          // anim.cycle_min: Minuten je Animation bei "wechsel"
    bool diagonal;          // anim.diagonal: auch schräge Brücken
    float density;          // anim.density: Anteil der Punkte mit Brücke
    int fps;                // anim.fps
    bool weather_on, weather_anim;   // weather.enabled / weather.anim
    char clock[4];          // display.clock: 24h | 12h | off
    bool pace;              // display.pace_marker
    bool m_cpu, m_gpu, m_ram, m_net, m_tasks, m_claude;   // metrics.*: Kacheln an/aus
    float brightness;       // display.brightness 0.05..1
    float night_brightness; // night.display_brightness
    bool night_mute;        // night.mute
    bool sound_alert, sound_reset;
    int volume;             // sound.volume 0..100
} dc_config_t;

/** Zustand aus dem laufenden Frame (nicht Teil von cfg). */
typedef struct {
    bool night;
    bool idle;
    bool linked;            // Bridge spricht mit uns
} dc_live_t;

void config_init(void);
void config_defaults(dc_config_t *c);
struct cJSON;
/** Überträgt die bekannten Felder aus cfg; unbekannte bleiben, wie sie sind. */
void config_parse(dc_config_t *c, const struct cJSON *cfg);

/** Threadsicherer Zugriff: Link schreibt, Zeichen-Task liest eine Kopie. */
void config_get(dc_config_t *out, dc_live_t *live);
void config_set(const dc_config_t *c);
void config_set_live(const dc_live_t *live);
/** Zählt bei jeder Änderung von cfg hoch. */
uint32_t config_version(void);
