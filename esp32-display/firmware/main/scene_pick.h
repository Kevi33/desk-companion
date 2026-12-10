// Auswahl nach dem Speichern eines Sound-Clips (Port von PickScene.java): Titel und Emoji-Bild wählen.
// Liegt über allen Seiten, solange die Bridge Vorschläge offen hat.
#pragma once
#include <stdbool.h>
#include "clip_data.h"
#include "config.h"
#include "gfx.h"

/** ti = gewählter Titel (-1 = Name behalten), ii = gewähltes Bild (-1 = Wellenform); skip = nichts ändern. */
typedef void (*pick_send_fn)(int ti, int ii, bool skip);

void pick_init(int w, int h, pick_send_fn send);
void pick_set_config(const dc_config_t *c);
/** Neuer Stand; s wird kopiert (Bilder bleiben im Puffer des Aufrufers, der darf sich nicht ändern). */
void pick_set(const dc_suggest_t *s);
bool pick_active(void);
void pick_draw(gfx_buf_t *b, float dt);
void pick_down(float x, float y);
void pick_move(float x, float y);
void pick_up(float x, float y);
void pick_cancel(void);
