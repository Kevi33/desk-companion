// Schnittstelle zum Board. Je Board eine board_*.c, der Rest der Firmware ist gleich.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define BOARD_W 800
#define BOARD_H 480

esp_err_t board_init(void);
const char *board_name(void);

/** Bildpuffer, in den gezeichnet werden darf. Wartet, bis die Anzeige ihn nicht mehr liest. */
uint16_t *board_back_buffer(void);
/** Zeigt den Puffer ab dem nächsten Bild an (Wechsel im V-Sync, kein Kopieren). */
void board_present(uint16_t *fb);

/** Hintergrundbeleuchtung 0..100 %. */
void board_set_brightness(int pct);

/** Erster Finger auf dem Display; false, wenn keiner aufliegt. */
bool board_touch(int *x, int *y);

/** Lautsprecher: Stereo-Samples (links/rechts abwechselnd) mit CHIME_RATE schreiben, blockiert. */
void board_audio_write(const int16_t *stereo, size_t frames);
void board_audio_enable(bool on);
