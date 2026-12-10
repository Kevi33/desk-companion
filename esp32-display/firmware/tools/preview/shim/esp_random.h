// Zufall für die PC-Vorschau (fester Startwert, damit die Bilder gleich bleiben).
#pragma once
#include <stdint.h>
static inline uint32_t esp_random(void)
{
    static uint32_t s = 0x2545F491u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}
