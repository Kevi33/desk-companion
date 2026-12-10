// Inhalt eines Frames der Bridge, soweit die Stats-Ansicht ihn braucht (wie Frame.java).
// Fehlende Messwerte sind NAN (float) bzw. -1 (Raten, Minuten, Sekunden).
#pragma once
#include <stdbool.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    char id[40], label[80], state[10], detail[80];   // state: running | done | error
    float progress;                                   // 0..100, NAN = unbestimmt
    int eta;                                          // Sekunden, -1 = unbekannt
} dc_task_t;

typedef struct {
    bool has;
    int pct;
    int reset_min;     // -1 = unbekannt
    float pace;        // Soll-Stand in %, NAN = keiner
} dc_win_t;

typedef struct {
    char state[16], acct[8];    // acct: pro | week | ent
    bool ok, stale;
    dc_win_t s, w;              // 5-h-Sitzung, Woche
    int fable;                  // -1 = keiner
    int spend_pct;              // -1 = keiner
    char spend_reset[24];
} dc_claude_t;

typedef struct {
    uint32_t seq;      // zählt jeden ausgewerteten Frame (lokal)
    int64_t rx_ms;     // Empfangszeit (esp_timer, ms)
    int64_t local_ms;  // "lt": Ortszeit am PC als ms seit 1970 (für Uhr und Datum)
    int64_t server_ms; // "t": Epoch-ms am PC (Alter der Wetterdaten)
    bool idle, night;
    char why[8];       // cpu | gpu | net | …: warum der PC als aktiv gilt

    float cpu, gpu, ram, ram_used, ram_total, vram, cpu_temp;
    int cores;
    double down, up;   // Bytes/s, -1 = fehlt

    int ntasks, tasks_total;
    bool task_running;          // irgendein Task läuft
    dc_task_t task;             // wichtigster Task (der erste), wenn ntasks > 0

    bool has_claude;
    dc_claude_t claude;

    struct {
        int a, n, es;               // Aktivität 0..3, Zahl, Ereignis-Nummer
        bool working, hooks;
        char e[4];                  // letztes Ereignis: p (Prompt), b, …
        char project[64];
    } act;

    bool has_alert;
    struct {
        int seq;
        char text[120], project[64], hint[48];
        bool opened;
        int more;
    } alert;
    bool has_clp, cl_play;   // "clp": Wiedergabe des Clips am PC
    int cl_pos;              // Position im Clip (ms), -1 = keine
} dc_frame_t;

/** Leerer Frame: keine Messwerte, keine Tasks, kein Claude, kein Alert. */
static inline void frame_empty(dc_frame_t *f)
{
    memset(f, 0, sizeof(*f));
    f->cpu = f->gpu = f->ram = f->ram_used = f->ram_total = f->vram = f->cpu_temp = NAN;
    f->down = f->up = -1;
    f->task.progress = NAN;
    f->task.eta = -1;
    f->claude.fable = f->claude.spend_pct = -1;
}

struct cJSON;
/** Liest die Felder aus einem Bridge-Frame (Gegenstück zu Frame.parse). */
void frame_parse(dc_frame_t *f, const struct cJSON *o, int64_t rx_ms);

/** Threadsicherer Austausch: Link legt ab, der Zeichen-Task holt neue Frames ab. */
void frame_store(const dc_frame_t *f);
/** Kopiert den neuesten Frame, wenn er neuer als *seen ist. */
bool frame_fetch(dc_frame_t *out, uint32_t *seen);

// ------------------------------------------------------------ Wetter ("wx", nur bei neuer Revision "wxr")
#define WX_HOURS 24
#define WX_DAYS 10

/** Wetter von Open-Meteo, aufbereitet von bridge/companion/weather.py (wie Frame.Weather). */
typedef struct {
    bool valid;                 // false = kein Wetter (aus oder noch nicht geladen)
    uint32_t serial;            // zählt jede neue Lieferung
    char place[48], text[48], sr[8], ss[8], wdir[8];
    float t, feel, hi, lo, wind, uv, precip;          // NAN = fehlt
    int code, hum, cloud, srm, ssm, wdeg;             // -1 = fehlt
    bool day;
    int64_t at;                 // Epoch-ms des Abrufs
    int nh;                     // Stunden ab jetzt
    char h_label[WX_HOURS][8];
    float h_temp[WX_HOURS];
    int h_code[WX_HOURS], h_pop[WX_HOURS];
    bool h_day[WX_HOURS];
    int nd;                     // Tage ab heute
    char d_label[WX_DAYS][8];
    float d_max[WX_DAYS], d_min[WX_DAYS];
    int d_code[WX_DAYS], d_pop[WX_DAYS];
} dc_weather_t;

/** Liest "wx" (Objekt) bzw. leert das Wetter (null). */
void weather_parse(dc_weather_t *w, const struct cJSON *o);
void weather_store(const dc_weather_t *w);
/** Kopiert das Wetter, wenn es neuer als *seen ist. */
bool weather_fetch(dc_weather_t *out, uint32_t *seen);
