#include "fmt.h"
#include <math.h>

const char *const FMT_WEEKDAYS[7] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};

void sb_init(sb_t *s, char *buf, int cap)
{
    s->p = buf;
    s->cap = cap;
    s->n = 0;
    if (cap > 0) buf[0] = 0;
}

void sb_str(sb_t *s, const char *t)
{
    if (!t) return;
    while (*t && s->n < s->cap - 1) s->p[s->n++] = *t++;
    if (s->cap > 0) s->p[s->n] = 0;
}

void sb_int(sb_t *s, long v)
{
    char tmp[24];
    int i = sizeof(tmp) - 1;
    tmp[i] = 0;
    unsigned long u = v < 0 ? 0UL - (unsigned long)v : (unsigned long)v;
    do {
        tmp[--i] = (char)('0' + u % 10);
        u /= 10;
    } while (u && i > 1);
    if (v < 0) tmp[--i] = '-';
    sb_str(s, tmp + i);
}

long fmt_round(double v)
{
    return (long)floor(v + 0.5);
}

void sb_d1(sb_t *s, double v)
{
    long t = fmt_round(v * 10.0);
    long whole = t / 10, frac = t % 10;
    if (frac < 0) frac = -frac;
    if (t < 0 && whole == 0) sb_str(s, "-");
    sb_int(s, whole);
    sb_str(s, ",");
    sb_int(s, frac);
}

void sb_rate(sb_t *s, double bps)
{
    const double mb = 1024.0 * 1024.0;
    if (bps < 0 || bps != bps) {
        sb_str(s, "\xE2\x80\x93");   // –
    } else if (bps >= mb * 100.0) {
        sb_int(s, fmt_round(bps / mb));
        sb_str(s, " MB/s");
    } else if (bps >= mb) {
        sb_d1(s, bps / mb);
        sb_str(s, " MB/s");
    } else if (bps >= 1024.0) {
        sb_int(s, fmt_round(bps / 1024.0));
        sb_str(s, " KB/s");
    } else {
        sb_int(s, fmt_round(bps));
        sb_str(s, " B/s");
    }
}

void sb_reset(sb_t *s, int min)
{
    if (min < 0) {
        sb_str(s, "\xE2\x80\x93");
    } else if (min >= 1440) {
        sb_int(s, min / 1440);
        sb_str(s, "d ");
        sb_int(s, (min % 1440) / 60);
        sb_str(s, "h");
    } else if (min >= 60) {
        sb_int(s, min / 60);
        sb_str(s, "h ");
        sb_int(s, min % 60);
        sb_str(s, "m");
    } else {
        sb_int(s, min);
        sb_str(s, "m");
    }
}

void sb_two(sb_t *s, int v)
{
    if (v >= 0 && v < 10) sb_str(s, "0");
    sb_int(s, v);
}

void sb_eta(sb_t *s, int sec)
{
    if (sec < 0) return;
    int h = sec / 3600, m = (sec % 3600) / 60, ss = sec % 60;
    if (h > 0) {
        sb_int(s, h);
        sb_str(s, ":");
        sb_two(s, m);
    } else {
        sb_int(s, m);
    }
    sb_str(s, ":");
    sb_two(s, ss);
}

void fmt_civil(int64_t ms, fmt_time_t *t)
{
    int64_t days = ms >= 0 ? ms / 86400000 : -((-ms + 86399999) / 86400000);
    int64_t rem = ms - days * 86400000;
    t->hour = (int)(rem / 3600000);
    t->min = (int)(rem / 60000 % 60);
    t->sec = (int)(rem / 1000 % 60);
    t->wday = (int)(((days + 4) % 7 + 7) % 7);   // 1.1.1970 war ein Donnerstag
    // Tage -> Datum (Verfahren nach H. Hinnant, proleptischer gregorianischer Kalender)
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    t->day = (int)(doy - (153 * mp + 2) / 5 + 1);
    t->mon = (int)(mp < 10 ? mp + 3 : mp - 9);
    t->year = (int)((int64_t)yoe + era * 400 + (t->mon <= 2));
}
