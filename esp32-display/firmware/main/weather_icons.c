#include "weather_icons.h"
#include <math.h>

enum { CLEAR, PARTLY, CLOUD, FOG, DRIZZLE, RAIN, SNOW, STORM, SHOWER };

#define C_SUN 0xFFC93C
#define C_MOON 0xEAE6D3
#define C_RAIN 0x72C3FF
#define C_BOLT 0xFFD54A

static int kind(int code)
{
    if (code <= 1) return code < 0 ? CLOUD : CLEAR;
    if (code == 2) return PARTLY;
    if (code == 3) return CLOUD;
    if (code == 45 || code == 48) return FOG;
    if (code >= 51 && code <= 57) return DRIZZLE;
    if (code >= 61 && code <= 67) return RAIN;
    if (code >= 80 && code <= 82) return SHOWER;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return SNOW;
    if (code >= 95) return STORM;
    return CLOUD;
}

/** Bogen wie Path.arcTo (Winkel in Grad, 0° = rechts, positiv im Uhrzeigersinn). */
static int arc(float *xy, int k, float rx, float ry, float start, float sweep, int steps)
{
    for (int i = 0; i <= steps; i++) {
        float a = (start + sweep * i / steps) * (float)M_PI / 180.f;
        xy[k++] = rx * cosf(a);
        xy[k++] = ry * sinf(a);
    }
    return k;
}

int wx_moon_shape(float *xy, float phase, float r, float rot_deg)
{
    float ph = phase - floorf(phase);
    bool waxing = ph < 0.5f;
    float c = cosf(2.f * (float)M_PI * ph);
    float rx = fmaxf(0.01f, r * fabsf(c));
    int k = arc(xy, 0, r, r, -90.f, waxing ? 180.f : -180.f, 24);                     // Rand der hellen Seite
    k = arc(xy, k, rx, r, 90.f, (waxing ? -1.f : 1.f) * (c > 0 ? 180.f : -180.f), 24);   // Schattengrenze zurück
    float ra = rot_deg * (float)M_PI / 180.f, cr = cosf(ra), sr = sinf(ra);
    for (int i = 0; i < k; i += 2) {
        float x = xy[i], y = xy[i + 1];
        xy[i] = x * cr - y * sr;
        xy[i + 1] = x * sr + y * cr;
    }
    return k / 2;
}

static void sun(gfx_buf_t *b, float cx, float cy, float s, float alpha)
{
    gfx_dot_a(b, cx, cy, s * 0.4f, C_SUN, alpha);
    float w = fmaxf(1.3f, s * 0.11f);
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 4.f, co = cosf(a), si = sinf(a);
        gfx_line(b, cx + co * s * 0.6f, cy + si * s * 0.6f, cx + co * s * 0.86f, cy + si * s * 0.86f, w, C_SUN, alpha);
    }
}

void wx_moon_icon(gfx_buf_t *b, float cx, float cy, float s, float alpha)
{
    float xy[100];
    float k = s * 0.75f / 12.f;
    int n = wx_moon_shape(xy, 0.17f, 12.f * k, -25.f);
    for (int i = 0; i < n; i++) {
        xy[2 * i] += cx;
        xy[2 * i + 1] += cy;
    }
    int ends[1] = {n};
    gfx_poly(b, xy, ends, 1, C_MOON, alpha);
}

/** Wolke: drei Kreise und ein flacher Sockel (Grundgröße 18 = halbe Breite). */
static void cloud(gfx_buf_t *b, float cx, float cy, float s, uint32_t col, float alpha)
{
    float k = s / 18.f;
    gfx_round_rect(b, cx - 17.5f * k, cy + 2.f * k, cx + 18.5f * k, cy + 11.5f * k, 5.f * k, col, alpha);
    gfx_dot_a(b, cx - 9.f * k, cy + 3.f * k, 8.5f * k, col, alpha);
    gfx_dot_a(b, cx + 1.f * k, cy - 3.5f * k, 11.f * k, col, alpha);
    gfx_dot_a(b, cx + 11.f * k, cy + 3.5f * k, 7.5f * k, col, alpha);
}

static void bolt(gfx_buf_t *b, float cx, float cy, float k, float alpha)
{
    static const float P[12] = {2.f, -12.f, -7.f, 2.f, -0.5f, 2.f, -4.f, 13.f, 7.f, -2.5f, 0.5f, -2.5f};
    float xy[12];
    for (int i = 0; i < 6; i++) {
        xy[2 * i] = cx + P[2 * i] * k;
        xy[2 * i + 1] = cy + P[2 * i + 1] * k;
    }
    int ends[1] = {6};
    gfx_poly(b, xy, ends, 1, C_BOLT, alpha);
}

void wx_icon(gfx_buf_t *b, float cx, float cy, float s, int code, bool day, float alpha)
{
    int k = kind(code);
    switch (k) {
        case CLEAR:
            if (day) sun(b, cx, cy, s, alpha);
            else wx_moon_icon(b, cx, cy, s, alpha);
            break;
        case PARTLY:
            if (day) sun(b, cx - s * 0.32f, cy - s * 0.3f, s * 0.68f, alpha);
            else wx_moon_icon(b, cx - s * 0.3f, cy - s * 0.3f, s * 0.68f, alpha);
            cloud(b, cx + s * 0.12f, cy + s * 0.18f, s * 0.78f, 0xF4F6F9, alpha);
            break;
        case FOG:
            for (int i = 0; i < 3; i++) {
                float y = cy - s * 0.42f + i * s * 0.42f, off = (i % 2 == 0 ? -1.f : 1.f) * s * 0.12f;
                gfx_line(b, cx - s * 0.8f + off, y, cx + s * 0.8f + off, y, fmaxf(1.5f, s * 0.16f), 0xD6DCE3, alpha);
            }
            break;
        case DRIZZLE:
        case RAIN:
        case SHOWER:
            if (k == SHOWER) {
                if (day) sun(b, cx - s * 0.38f, cy - s * 0.42f, s * 0.6f, alpha);
                else wx_moon_icon(b, cx - s * 0.36f, cy - s * 0.42f, s * 0.6f, alpha);
            }
            cloud(b, cx + (k == SHOWER ? s * 0.1f : 0.f), cy - s * 0.22f, s * 0.86f, 0xD3DAE2, alpha);
            if (k == DRIZZLE) {
                for (int i = 0; i < 3; i++)
                    gfx_dot_a(b, cx - s * 0.4f + i * s * 0.4f, cy + s * 0.62f, s * 0.08f + 0.6f, C_RAIN, alpha);
            } else {
                for (int i = 0; i < 3; i++) {
                    float x = cx - s * 0.36f + i * s * 0.38f;
                    gfx_line(b, x, cy + s * 0.42f, x - s * 0.14f, cy + s * 0.82f, fmaxf(1.4f, s * 0.11f), C_RAIN, alpha);
                }
            }
            break;
        case SNOW:
            cloud(b, cx, cy - s * 0.22f, s * 0.86f, 0xE4E9EF, alpha);
            for (int i = 0; i < 3; i++)
                gfx_dot_a(b, cx - s * 0.4f + i * s * 0.4f, cy + s * (i == 1 ? 0.72f : 0.56f), s * 0.1f + 0.7f, 0xFFFFFF, alpha);
            break;
        case STORM:
            cloud(b, cx, cy - s * 0.25f, s * 0.86f, 0xA4ADB8, alpha);
            bolt(b, cx + s * 0.05f, cy + s * 0.48f, s * 0.5f / 24.f, alpha);
            break;
        default:
            cloud(b, cx, cy, s, 0xE9EDF2, alpha);
            break;
    }
}
