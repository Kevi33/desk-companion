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

// Übergänge aus der bzw. in die Punktmatrix (Punkte fliegen um) und Morph aus der Stats-Ansicht
void show_enter_from(const float *sx, const float *sy, float sr, const float *sscale, const uint32_t *scol, int n);
void show_switch_to(int mode);
void show_leave_to(const float *dx, const float *dy, float dr, const float *dscale, const uint32_t *dcol, int n);
void show_snap(void);
bool show_leaving(void);
bool show_leave_done(void);
void show_cancel_leave(void);
int show_count(void);
/** Nach x sortieren (für die Morph-Anker und die Staffelung); vorher einmal show_step(0). */
void show_sort_by_x(void);
const int *show_x_order(void);
void show_draw_morph(gfx_buf_t *b, float m, const float *ax, const float *ay, const float *ar, const uint32_t *acol);
