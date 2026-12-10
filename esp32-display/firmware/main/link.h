// USB-Verbindung zur Bridge: JSON-Zeilen über den USB-UART des Boards (siehe ../PROTOKOLL.md).
#pragma once
#include <stdbool.h>

#define FW_VERSION "0.1.0"

void link_start(void);
/** Wird vom Zeichen-Task gesetzt und im status gemeldet. */
void link_set_fps(int fps);
/** Sendet eine fertige JSON-Zeile (ohne \n). */
void link_send(const char *json);
