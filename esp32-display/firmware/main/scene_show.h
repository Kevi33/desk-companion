// 3D-Punktwolken (Kugel und wechselnde Formen), portiert aus android-app/.../ShowScene.java.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "gfx.h"

#define SHOW_KUGEL 1
#define SHOW_FORMEN 2

void show_init(float w, float h);
void show_set_mode(int mode);
int show_mode(void);
/** Palette (0xRRGGBB), Gewichte der Farbbänder und Tempo wie in cfg.palette / cfg.anim. */
void show_configure(const uint32_t *dots, const int *weights, int n, float speed);
void show_drag(float dx, float dy, int64_t time_ms);
void show_release(void);
void show_step(float dt);
/** Zeichnet von hinten nach vorne; {@code dim} &lt; 1 dunkelt ab (Nacht). */
void show_draw(gfx_buf_t *b, float dim, gfx_box_t *dirty);
