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

void config_defaults(dc_config_t *c)
{
    memset(c, 0, sizeof(*c));
    c->rev = -1;
    const uint32_t dots[4] = {0xD95B26, 0xA8D5F2, 0x4A6B82, 0x2C353D};
    const int w[4] = {3, 4, 4, 2};
    c->ndots = 4;
    memcpy(c->dots, dots, sizeof(dots));
    memcpy(c->weights, w, sizeof(w));
    c->speed = 1.f;
    strcpy(c->idle, "matrix");
    c->brightness = 0.85f;
    c->night_brightness = 0.12f;
    c->night_mute = true;
    c->sound_alert = true;
    c->sound_reset = false;
    c->volume = 70;
}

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
    }
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, "anim");
    if (cJSON_IsObject(a)) {
        c->speed = clampf(num(a, "speed", 1), 0.2, 3);
        const char *idle = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "idle"));
        if (idle) {
            strncpy(c->idle, idle, sizeof(c->idle) - 1);
            c->idle[sizeof(c->idle) - 1] = 0;
        }
    }
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, "night");
    if (cJSON_IsObject(n)) {
        c->night_brightness = clampf(num(n, "display_brightness", 0.12), 0.02, 1);
        c->night_mute = flag(n, "mute", true);
    }
    const cJSON *ds = cJSON_GetObjectItemCaseSensitive(o, "display");
    if (cJSON_IsObject(ds)) c->brightness = clampf(num(ds, "brightness", 0.85), 0.05, 1);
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
