// Hinweistöne wie Chime.java: weicher Marimba-/Glaston, synthetisiert (keine Audiodateien).
#pragma once

#define CHIME_RATE 22050

void chime_init(void);
/** kind: "alert" (A5) oder "reset" (E6); volume 0..100. Kehrt sofort zurück. */
void chime_play(const char *kind, int volume);
