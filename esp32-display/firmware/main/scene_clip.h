// Schnitt-Editor für einen Sound-Clip (Port von ClipScene.java): Griffe für Anfang/Ende, Stücke herausschneiden,
// am PC abspielen, „Nur Stimme“, Speichern/Verwerfen. Liegt über allen Seiten, solange ein Clip offen ist.
#pragma once
#include <stdbool.h>
#include "clip_data.h"
#include "config.h"
#include "gfx.h"

/** op = play | stop | save | discard | voice; edit = Schnitt als JSON (oder NULL). */
typedef void (*clip_send_fn)(const char *op, const char *edit_json);

void clip_init(int w, int h, clip_send_fn send);
void clip_set_config(const dc_config_t *c);
/** Neuer Stand von der Bridge; ein anderer Clip setzt den Schnitt zurück. */
void clip_set(const dc_clip_t *c);
/** Wiedergabe am PC ("clp"). */
void clip_live(bool play, int pos);
bool clip_active(void);
void clip_draw(gfx_buf_t *b, float dt);
void clip_down(float x, float y);
void clip_move(float x, float y);
void clip_up(float x, float y);
void clip_cancel(void);
