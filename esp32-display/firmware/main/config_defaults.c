// Standardwerte der Gerätekonfiguration (ohne ESP-Abhängigkeiten, auch für die PC-Vorschau).
#include <string.h>
#include "config.h"

void config_defaults(dc_config_t *c)
{
    memset(c, 0, sizeof(*c));
    c->rev = -1;
    const uint32_t dots[4] = {0xD95B26, 0xA8D5F2, 0x4A6B82, 0x2C353D};
    const int w[4] = {3, 4, 4, 2};
    c->ndots = 4;
    memcpy(c->dots, dots, sizeof(dots));
    memcpy(c->weights, w, sizeof(w));
    c->accent = dots[0];
    c->speed = 1.f;
    strcpy(c->idle, "matrix");
    c->morph_ms = 1000;
    c->cols = 14;
    c->rows = 8;
    c->dot_size = 0.4f;
    c->cycle_min = 5;
    c->diagonal = true;
    c->density = 0.45f;
    c->fps = 60;
    c->weather_on = false;   // erst, wenn die Bridge Wetter meldet (wie Config.java)
    c->weather_anim = true;
    strcpy(c->clock, "24h");
    c->pace = true;
    c->m_cpu = c->m_gpu = c->m_ram = c->m_net = c->m_tasks = c->m_claude = true;
    c->brightness = 0.85f;
    c->night_brightness = 0.12f;
    c->night_mute = true;
    c->sound_alert = true;
    c->sound_reset = false;
    c->volume = 70;
}
