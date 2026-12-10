// USB-Verbindung zur Bridge: JSON-Zeilen über den USB-UART des Boards (siehe ../PROTOKOLL.md).
#pragma once
#include <stdbool.h>

#define FW_VERSION "0.5.0"

void link_start(void);
/** Wird vom Zeichen-Task gesetzt und im status gemeldet. */
void link_set_fps(int fps);
/** Sendet eine fertige JSON-Zeile (ohne \n). */
void link_send(const char *json);
/** Aktion an die Bridge (focus | dismiss | long_press), seq < 0 = ohne Alert-Nummer. */
/** Einstellungen am Display geändert: {"type":"set","cfg":{…}} (Teilupdate als JSON-Objekt). */
void link_send_set(const char *cfg_json);
/** Schnitt-Editor: op = play | stop | save | discard | voice, edit = Schnitt als JSON (oder NULL). */
void link_send_clip(const char *op, const char *edit_json);
/** Titel-/Bildauswahl: ti = Titel (-1 = Name behalten), ii = Bild (-1 = Wellenform), skip = nichts ändern. */
void link_send_pick(int ti, int ii, bool skip);
void link_action(const char *action, int seq);
/** Wird vom Zeichen-Task gesetzt: zeigt das Display gerade den Leerlauf? (für status.mode) */
void link_set_mode_idle(bool idle);
