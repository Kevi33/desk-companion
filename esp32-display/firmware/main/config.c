#include "config.h"
#include <string.h>
#include <stdlib.h>
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static dc_config_t cur;
static dc_live_t live_cur;
static uint32_t version;
static SemaphoreHandle_t lock;

static float clampf(double v, double lo, double hi) { return (float)(v < lo ? lo : (v > hi ? hi : v)); }

static uint32_t parse_hex(const char *s, uint32_t fallback)
{
    if (!s) return fallback;
    if (*s == '#') s++;
    if (strlen(s) != 6) return fallback;
    char *end;
    unsigned long v = strtoul(s, &end, 16);
    return *end ? fallback : (uint32_t)v;
}

static double num(const cJSON *o, const char *key, double def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : def;
}

static bool flag(const cJSON *o, const char *key, bool def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

void config_parse(dc_config_t *c, const cJSON *o)
{
    if (!cJSON_IsObject(o)) return;
    c->rev = (int)num(o, "rev", c->rev);
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(o, "palette");
    if (cJSON_IsObject(p)) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(p, "dots");
        const cJSON *wa = cJSON_GetObjectItemCaseSensitive(p, "weights");
        int n = cJSON_GetArraySize(d);
        if (cJSON_IsArray(d) && n >= 2) {
            if (n > CFG_MAXPAL) n = CFG_MAXPAL;
            for (int i = 0; i < n; i++) {
                c->dots[i] = parse_hex(cJSON_GetStringValue(cJSON_GetArrayItem(d, i)), 0xFFFFFF);
                const cJSON *w = cJSON_IsArray(wa) ? cJSON_GetArrayItem(wa, i) : NULL;
                c->weights[i] = cJSON_IsNumber(w) ? (w->valueint > 0 ? w->valueint : 0) : 1;
            }
            c->ndots = n;
        }
        c->accent = parse_hex(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(p, "accent")), c->dots[0]);
    }
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, "anim");
    if (cJSON_IsObject(a)) {
        c->speed = clampf(num(a, "speed", 1), 0.2, 3);
        const char *idle = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "idle"));
        if (idle) {
            strncpy(c->idle, idle, sizeof(c->idle) - 1);
            c->idle[sizeof(c->idle) - 1] = 0;
        }
        c->morph_ms = (int)clampf(num(a, "morph_ms", 1000), 300, 3000);
        c->cols = (int)clampf(num(a, "cols", 14), 4, 20);
        c->rows = (int)clampf(num(a, "rows", 8), 3, 14);
        c->dot_size = clampf(num(a, "dot_size", 0.4), 0.25, 0.48);
        c->cycle_min = (int)clampf(num(a, "cycle_min", 5), 1, 60);
        c->diagonal = flag(a, "diagonal", true);
        c->density = clampf(num(a, "density", 0.45), 0, 1);
        c->fps = (int)clampf(num(a, "fps", 60), 15, 60);
    }
    const cJSON *wx = cJSON_GetObjectItemCaseSensitive(o, "weather");
    if (cJSON_IsObject(wx)) {
        c->weather_on = flag(wx, "enabled", true);
        c->weather_anim = flag(wx, "anim", true);
    } else {
        c->weather_on = false;   // ältere Bridge ohne Wetter: keine leere Seite zeigen
    }
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, "night");
    if (cJSON_IsObject(n)) {
        c->night_brightness = clampf(num(n, "display_brightness", 0.12), 0.02, 1);
        c->night_mute = flag(n, "mute", true);
    }
    const cJSON *ds = cJSON_GetObjectItemCaseSensitive(o, "display");
    if (cJSON_IsObject(ds)) {
        c->brightness = clampf(num(ds, "brightness", 0.85), 0.05, 1);
        const char *clk = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(ds, "clock"));
        strcpy(c->clock, clk && (!strcmp(clk, "12h") || !strcmp(clk, "off")) ? clk : "24h");
        c->pace = flag(ds, "pace_marker", true);
    }
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(o, "metrics");
    if (cJSON_IsObject(m)) {
        c->m_cpu = flag(m, "cpu", true);
        c->m_gpu = flag(m, "gpu", true);
        c->m_ram = flag(m, "ram", true);
        c->m_net = flag(m, "net", true);
        c->m_tasks = flag(m, "tasks", true);
        c->m_claude = flag(m, "claude", true);
    }
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(o, "sound");
    if (cJSON_IsObject(s)) {
        c->sound_alert = flag(s, "alert", true);
        c->sound_reset = flag(s, "reset", false);
        c->volume = (int)clampf(num(s, "volume", 70), 0, 100);
    }
}

void config_init(void)
{
    lock = xSemaphoreCreateMutex();
    config_defaults(&cur);
}

void config_get(dc_config_t *out, dc_live_t *live)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (out) *out = cur;
    if (live) *live = live_cur;
    xSemaphoreGive(lock);
}

void config_set(const dc_config_t *c)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    cur = *c;
    version++;
    xSemaphoreGive(lock);
}

void config_set_live(const dc_live_t *l)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    live_cur = *l;
    xSemaphoreGive(lock);
}

uint32_t config_version(void) { return version; }
