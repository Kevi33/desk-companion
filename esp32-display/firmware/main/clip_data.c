// "cl" und "sg" parsen und zwischen Link- und Render-Task austauschen.
#include "clip_data.h"
#include <string.h>
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "png_tiny.h"

static SemaphoreHandle_t lock;
static dc_clip_t clip;
static dc_suggest_t sg;
static uint8_t *shared_rgba;   // Bilder des zuletzt abgelegten Vorschlags (unter lock)
static uint32_t clip_ver, sg_ver;

static void init(void)
{
    if (!lock) lock = xSemaphoreCreateMutex();
}

static void copy(char *dst, size_t cap, const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    const char *s = cJSON_IsString(v) ? v->valuestring : "";
    size_t n = strlen(s);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, s, n);
    dst[n] = 0;
}

static int peaks(uint8_t *out, const cJSON *a)
{
    int n = 0;
    const cJSON *e;
    cJSON_ArrayForEach(e, a) {
        if (n >= CLIP_PEAKS) break;
        int v = cJSON_IsNumber(e) ? e->valueint : 0;
        out[n++] = (uint8_t)(v < 0 ? 0 : (v > 100 ? 100 : v));
    }
    return n;
}

void clip_store(const cJSON *cl)
{
    init();
    static dc_clip_t c;   // nur der Link-Task
    memset(&c, 0, sizeof(c));
    const cJSON *id = cJSON_IsObject(cl) ? cJSON_GetObjectItemCaseSensitive(cl, "id") : NULL;
    if (cJSON_IsString(id)) {
        c.valid = true;
        copy(c.id, sizeof(c.id), cl, "id");
        const cJSON *dur = cJSON_GetObjectItemCaseSensitive(cl, "dur");
        c.dur = cJSON_IsNumber(dur) ? dur->valueint : 0;
        c.npeaks = peaks(c.peaks, cJSON_GetObjectItemCaseSensitive(cl, "peaks"));
        const cJSON *vp = cJSON_GetObjectItemCaseSensitive(cl, "vpeaks");
        if (cJSON_IsArray(vp)) c.has_vpeaks = peaks(c.vpeaks, vp) == c.npeaks;
        copy(c.voice, sizeof(c.voice), cl, "voice");
        if (!c.voice[0]) strcpy(c.voice, "none");
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    clip = c;
    clip_ver++;
    xSemaphoreGive(lock);
}

void suggest_store(const cJSON *o)
{
    init();
    static dc_suggest_t s;   // nur der Link-Task
    static uint8_t *rgba;
    if (!rgba) rgba = heap_caps_malloc(SG_ICONS * SG_ICON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    memset(&s, 0, sizeof(s));
    s.rgba = rgba;
    const cJSON *id = cJSON_IsObject(o) ? cJSON_GetObjectItemCaseSensitive(o, "id") : NULL;
    if (cJSON_IsString(id)) {
        s.valid = true;
        copy(s.id, sizeof(s.id), o, "id");
        copy(s.name, sizeof(s.name), o, "name");
        copy(s.text, sizeof(s.text), o, "text");
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(o, "state");
        s.ready = cJSON_IsString(st) && strcmp(st->valuestring, "ready") == 0;
        const cJSON *e;
        cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(o, "titles")) {
            if (s.ntitles >= SG_TITLES) break;
            if (!cJSON_IsString(e)) continue;
            size_t n = strlen(e->valuestring);
            if (n >= sizeof(s.titles[0])) n = sizeof(s.titles[0]) - 1;
            while (n > 0 && ((unsigned char)e->valuestring[n] & 0xC0) == 0x80) n--;
            memcpy(s.titles[s.ntitles], e->valuestring, n);
            s.titles[s.ntitles++][n] = 0;
        }
        cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(o, "icons")) {
            if (s.nicons >= SG_ICONS) break;
            int i = s.nicons++, w = 0, h = 0;
            if (rgba && cJSON_IsString(e) &&
                png_decode_b64(e->valuestring, rgba + (size_t)i * SG_ICON_BYTES, SG_ICON_PX, SG_ICON_PX, &w, &h) == 0) {
                s.icon_w[i] = w;
                s.icon_h[i] = h;
            }
        }
    }
    if (!shared_rgba) shared_rgba = heap_caps_malloc(SG_ICONS * SG_ICON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    xSemaphoreTake(lock, portMAX_DELAY);
    sg = s;
    sg.rgba = shared_rgba;
    if (shared_rgba && rgba && s.valid) memcpy(shared_rgba, rgba, SG_ICONS * SG_ICON_BYTES);
    sg_ver++;
    xSemaphoreGive(lock);
}

bool clip_fetch(dc_clip_t *out, uint32_t *seen)
{
    if (!lock) return false;
    bool fresh = false;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (clip_ver != *seen) {
        *seen = clip_ver;
        *out = clip;
        fresh = true;
    }
    xSemaphoreGive(lock);
    return fresh;
}

bool suggest_fetch(dc_suggest_t *out, uint32_t *seen)
{
    if (!lock) return false;
    bool fresh = false;
    if (!out->rgba) out->rgba = heap_caps_malloc(SG_ICONS * SG_ICON_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    xSemaphoreTake(lock, portMAX_DELAY);
    if (sg_ver != *seen) {
        *seen = sg_ver;
        uint8_t *dst = out->rgba;
        *out = sg;
        out->rgba = dst;
        if (dst && sg.valid && sg.rgba) memcpy(dst, sg.rgba, SG_ICONS * SG_ICON_BYTES);
        fresh = true;
    }
    xSemaphoreGive(lock);
    return fresh;
}
