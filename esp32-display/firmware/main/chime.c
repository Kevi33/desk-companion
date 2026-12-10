#include "chime.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "chime";

typedef struct {
    int16_t *pcm;   // mono
    int n;
} tone_t;

typedef struct {
    int which;
    int volume;
} req_t;

static tone_t tones[2];
static QueueHandle_t queue;

/** Grundton + leiser Oberton (4×), 8 ms weicher Einsatz, Spitzenpegel ~60 % (wie Chime.mix). */
static tone_t synth(float freq, float seconds)
{
    tone_t t = {0};
    int n = (int)(CHIME_RATE * seconds);
    float *buf = heap_caps_malloc(n * sizeof(float), MALLOC_CAP_SPIRAM);
    int16_t *out = heap_caps_malloc(n * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!buf || !out) {
        free(buf);
        free(out);
        return t;
    }
    const float partial[2] = {1.f, 4.f}, amp[2] = {1.f, 0.12f}, decay[2] = {6.5f, 18.f};
    float peak = 0.f;
    for (int i = 0; i < n; i++) {
        float tt = i / (float)CHIME_RATE;
        float attack = tt < 0.008f ? 0.5f - 0.5f * cosf((float)M_PI * tt / 0.008f) : 1.f;
        float v = 0.f;
        for (int p = 0; p < 2; p++) v += amp[p] * expf(-decay[p] * tt) * sinf(2.f * (float)M_PI * freq * partial[p] * tt);
        v *= attack;
        if (i > n - 1200) v *= (n - i) / 1200.f;
        buf[i] = v;
        peak = fmaxf(peak, fabsf(v));
    }
    float scale = peak > 0.0001f ? 0.6f * 32000.f / peak : 0.f;
    for (int i = 0; i < n; i++) out[i] = (int16_t)fmaxf(-32000.f, fminf(32000.f, buf[i] * scale));
    free(buf);
    t.pcm = out;
    t.n = n;
    return t;
}

static void chime_task(void *arg)
{
    static int16_t chunk[2 * 512];   // stereo, links = rechts
    req_t r;
    for (;;) {
        if (xQueueReceive(queue, &r, portMAX_DELAY) != pdTRUE) continue;
        tone_t *t = &tones[r.which];
        if (!t->pcm) continue;
        int vol = r.volume < 0 ? 0 : (r.volume > 100 ? 100 : r.volume);
        board_audio_enable(true);
        for (int off = 0; off < t->n; off += 512) {
            int m = t->n - off < 512 ? t->n - off : 512;
            for (int i = 0; i < m; i++) {
                int16_t s = (int16_t)((int32_t)t->pcm[off + i] * vol / 100);
                chunk[2 * i] = s;
                chunk[2 * i + 1] = s;
            }
            board_audio_write(chunk, m);
            if (uxQueueMessagesWaiting(queue)) break;   // neuer Ton unterbricht den alten
        }
        // etwas Stille hinterher, damit der DMA-Puffer sauber ausläuft
        memset(chunk, 0, sizeof(chunk));
        board_audio_write(chunk, 512);
    }
}

void chime_init(void)
{
    tones[0] = synth(880.00f, 0.70f);     // Alert: A5
    tones[1] = synth(1318.51f, 0.70f);    // Reset/fertig: E6
    queue = xQueueCreate(2, sizeof(req_t));
    xTaskCreatePinnedToCore(chime_task, "chime", 4096, NULL, 4, NULL, 0);
    ESP_LOGI(TAG, "Töne bereit (%d Samples)", tones[0].n);
}

void chime_play(const char *kind, int volume)
{
    if (!queue || volume <= 0) return;
    req_t r = {.which = (kind && strcmp(kind, "reset") == 0) ? 1 : 0, .volume = volume};
    xQueueSend(queue, &r, 0);
}
