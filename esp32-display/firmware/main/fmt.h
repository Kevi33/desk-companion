// Zahlen-, Zeit- und Datumsformate fürs Display (wie Fmt.java: deutsch, Dezimalkomma).
// Ohne printf und ohne libc-Zeitfunktionen, damit dieselben Dateien auch in der PC-Vorschau laufen.
#pragma once
#include <stdint.h>

/** Kleiner Textbaukasten: hängt an, solange Platz ist, und hält den Text immer nullterminiert. */
typedef struct {
    char *p;
    int cap, n;
} sb_t;

void sb_init(sb_t *s, char *buf, int cap);
void sb_str(sb_t *s, const char *t);
void sb_int(sb_t *s, long v);
/** Eine Nachkommastelle mit Komma: 12,4 */
void sb_d1(sb_t *s, double v);
/** Bytes/s -> "12,4 MB/s", "830 KB/s", "0 B/s", "–" (negativ = unbekannt). */
void sb_rate(sb_t *s, double bps);
/** Minuten bis Reset -> "1h 20m" / "5d 2h" / "45m" / "–". */
void sb_reset(sb_t *s, int min);
/** Sekunden -> "0:42" / "12:05" / "1:02:03". */
void sb_eta(sb_t *s, int sec);
/** Zweistellig mit führender Null. */
void sb_two(sb_t *s, int v);

/** Java-Math.round für float/double (halbe Werte aufrunden). */
long fmt_round(double v);

typedef struct {
    int year, mon, day;    // mon 1..12
    int hour, min, sec;
    int wday;              // 0 = Sonntag (wie Calendar.DAY_OF_WEEK - 1)
} fmt_time_t;

/** Zerlegt Millisekunden seit 1970 (ohne Zeitzonenumrechnung – die Bridge schickt Ortszeit). */
void fmt_civil(int64_t ms, fmt_time_t *t);

extern const char *const FMT_WEEKDAYS[7];
