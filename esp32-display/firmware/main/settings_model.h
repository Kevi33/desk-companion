// Einstellungsliste der Bridge (cfg.ui, siehe bridge/companion/device_settings.py) als feste Tabellen.
// settings_parse.c füllt das Modell aus JSON (nur Firmware), die PC-Vorschau baut es direkt.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SM_GROUPS 16
#define SM_ROWS 128
#define SM_OPTS 320
#define SM_COLS 8

enum { SV_NULL, SV_BOOL, SV_NUM, SV_STR, SV_LIST };
enum { SK_BOOL, SK_ENUM, SK_PALETTE, SK_SUBSET, SK_NUM, SK_TIME };

/** Ein Wert: Schalter, Zahl, Text oder (bei Mehrfachauswahl) Bitmaske über die Optionen der Zeile. */
typedef struct {
    uint8_t t;
    double n;       // SV_BOOL: 0/1, SV_NUM: Zahl
    char s[64];     // SV_STR
    uint32_t mask;  // SV_LIST
} sval_t;

typedef struct {
    char name[48], hint[96];
    int first, n;   // Zeilen r[first .. first+n)
} sm_group_t;

typedef struct {
    char path[40], label[64], fmt[8];
    uint8_t kind;
    bool has_dep;
    char dep_path[40];
    sval_t dep_val;
    double min, max, step;
    int opt0, nopt;   // Optionen o[opt0 .. opt0+nopt)
    sval_t val;       // Wert laut Bridge
} sm_row_t;

typedef struct {
    sval_t v;
    char name[64];
    uint32_t cols[SM_COLS];
    int ncols;
} sm_opt_t;

typedef struct {
    bool valid;
    int rev;
    int ng, nr, no;
    sm_group_t g[SM_GROUPS];
    sm_row_t r[SM_ROWS];
    sm_opt_t o[SM_OPTS];
} sm_model_t;

/** Link-Task: neue Liste merken (ui = Objekt mit "items" und "v", NULL = keine). */
struct cJSON;
void settings_store(const struct cJSON *ui, int rev);
/** Render-Task: true, wenn sich die Liste seit *seen geändert hat; füllt dann m. */
bool settings_fetch(sm_model_t *m, uint32_t *seen);
