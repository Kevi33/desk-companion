// Sound-Clip zum Schneiden ("cl") und Titel-/Bildvorschläge ("sg") von der Bridge (bridge/companion/clips.py).
// Der Link-Task parst und legt ab, der Render-Task holt sich bei neuer Version eine Kopie.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define CLIP_PEAKS 400
#define SG_TITLES 6
#define SG_ICONS 6
#define SG_ICON_PX 72
#define SG_ICON_BYTES (SG_ICON_PX * SG_ICON_PX * 4)

typedef struct {
    bool valid;              // false = kein Clip offen
    char id[24];
    int dur;                 // ms
    int npeaks;
    uint8_t peaks[CLIP_PEAKS];
    bool has_vpeaks;         // Wellenform „nur Stimme“
    uint8_t vpeaks[CLIP_PEAKS];
    char voice[8];           // none | busy | ready | off | error
} dc_clip_t;

typedef struct {
    bool valid;              // false = keine Auswahl offen
    char id[24], name[64], text[200];
    bool ready;              // false = KI rechnet noch
    int ntitles;
    char titles[SG_TITLES][72];
    int nicons;
    int icon_w[SG_ICONS], icon_h[SG_ICONS];   // 0 = nicht darstellbar
    uint8_t *rgba;           // SG_ICONS × SG_ICON_BYTES (PSRAM), RGBA
} dc_suggest_t;

struct cJSON;
/** Link-Task: "cl" bzw. "sg" aus dem Frame (Objekt oder null). */
void clip_store(const struct cJSON *cl);
void suggest_store(const struct cJSON *sg);
/** Render-Task: true bei neuer Version. out->rgba legt suggest_fetch beim ersten Mal selbst an. */
bool clip_fetch(dc_clip_t *out, uint32_t *seen);
bool suggest_fetch(dc_suggest_t *out, uint32_t *seen);
