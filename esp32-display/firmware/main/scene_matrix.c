// Punktmatrix mit Slime-Brücken, gleicher Algorithmus wie MatrixScene.java und die Web-Vorschau:
// Gleichfarbige Nachbarn verbinden sich zähflüssig (wachsen, halten, atmen, reißen ab), Ketten bleiben Linien
// (höchstens zwei Verbindungen je Punkt, keine Ringe, keine 45°-Knicke); freie Punkte atmen und wechseln ab und
// zu per Pop die Farbe; neue Paletten laufen als Welle von links nach rechts.
#include "scene_matrix.h"
#include <math.h>
#include <string.h>

#define E_ 0
#define S_ 1
#define SE_ 2
#define SW_ 3
#define GROW 0
#define HOLD 1
#define SHRINK 2
#define NECK_LV 32
#define NECK_SEG 10
#define NECK_PTS (2 * NECK_SEG + 2)
#define MAXB (MATRIX_MAX * 2)
#define MAXPAL 8
#define DIAG_KEEP 0.95f

static const float ANGLE[4] = {0.f, 90.f, 45.f, 135.f};
static const int DC[8] = {1, 0, -1, 0, 1, -1, 1, -1};
static const int DR[8] = {0, 1, 0, -1, 1, 1, -1, -1};

static uint32_t seed = 0x9E3779B9u;
static uint32_t rnd32(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
static int rnd(int n) { return n <= 1 ? 0 : (int)(rnd32() % (uint32_t)n); }
static float rndf(void) { return (rnd32() >> 8) * (1.f / 16777216.f); }

static float W = 800.f, H = 480.f;
static int cols, rows, n;
static int cfg_cols = 14, cfg_rows = 8;
static float pitch, radius, dot_size = 0.4f;
static float x[MATRIX_MAX], y[MATRIX_MAX], phase[MATRIX_MAX], rank_[MATRIX_MAX], scale_[MATRIX_MAX];
static int ci[MATRIX_MAX], deg[MATRIX_MAX], order[MATRIX_MAX], link0[MATRIX_MAX], link1[MATRIX_MAX];
static bool pop[MATRIX_MAX];
static float popT[MATRIX_MAX], popDur[MATRIX_MAX];
static uint32_t popFrom[MATRIX_MAX], cur[MATRIX_MAX];
static bool has[MATRIX_MAX * 4];
static gfx_box_t bounds;

static int bCount;
static int bA[MAXB], bB[MAXB];
static uint8_t bDir[MAXB], bPhase[MAXB];
static float bT[MAXB], bDur[MAXB], bHold[MAXB], bV[MAXB], bFrom[MAXB], bWob[MAXB];

// Halsformen je Stufe (lokal: Kreis A bei 0,0, Kreis B bei d,0)
static float ortho[NECK_LV][2 * NECK_PTS], diag[NECK_LV][2 * NECK_PTS];
static float diag_max = 0.55f;

static uint32_t palette[MAXPAL] = {0xD95B26, 0xA8D5F2, 0x4A6B82, 0x2C353D};
static int weights[MAXPAL] = {3, 4, 4, 2};
static int npal = 4;
static float speed = 1.f, density = 0.45f;
static bool diagonal = true;
static float t, spawnT, driftT = 1.f;

static float ease_io(float u) { return u < 0.5f ? 4.f * u * u * u : 1.f - powf(-2.f * u + 2.f, 3) / 2.f; }

// ------------------------------------------------------------ Hälse (wie NeckPaths.java)
static void neck_build(float *pts, float r, float d, float v)
{
    double a = v * M_PI / 2.0, ca = cos(a), sa = sin(a);
    double handle = r * fmin(v * 2.4, fmax(0.0, (d - 2.0 * r * ca) / (2.0 * r)));
    if (ca > 1e-3) handle = fmin(handle, 1.17 * r * sa / ca);   // Kanten dürfen sich nie kreuzen
    float p1x = (float)(r * ca), py = (float)(r * sa), p3x = (float)(d - r * ca);
    float hx = (float)(handle * sa), hy = (float)(handle * ca);
    int k = 0;
    for (int side = 0; side < 2; side++) {
        float s = side == 0 ? 1.f : -1.f;
        float ax = side == 0 ? p1x : p3x, bx = side == 0 ? p3x : p1x;
        float c1x = side == 0 ? p1x + hx : p3x - hx, c2x = side == 0 ? p3x - hx : p1x + hx;
        float yy = s * py, cy = s * (py - hy);
        for (int i = 0; i <= NECK_SEG; i++) {
            float tt = (float)i / NECK_SEG, u = 1.f - tt;
            pts[k++] = u * u * u * ax + 3 * u * u * tt * c1x + 3 * u * tt * tt * c2x + tt * tt * tt * bx;
            pts[k++] = u * u * u * yy + 3 * u * u * tt * cy + 3 * u * tt * tt * cy + tt * tt * tt * yy;
        }
    }
}

static double diagonal_gap(double r, double d, double v)
{
    double a = v * M_PI / 2.0, ca = cos(a), sa = sin(a);
    double h = r * fmin(v * 2.4, fmax(0.0, (d - 2.0 * r * ca) / (2.0 * r)));
    if (ca > 1e-3) h = fmin(h, 1.17 * r * sa / ca);
    double p0x = r * ca, p0y = r * sa, p3x = d - r * ca;
    double c1x = p0x + h * sa, c1y = p0y - h * ca, c2x = p3x - h * sa;
    double cx = d / 2, cy = d / 2, mn = 1e9;
    for (int i = 0; i <= 64; i++) {
        double tt = i / 64.0, u = 1 - tt;
        double px = u * u * u * p0x + 3 * u * u * tt * c1x + 3 * u * tt * tt * c2x + tt * tt * tt * p3x;
        double py = u * u * u * p0y + 3 * u * u * tt * c1y + 3 * u * tt * tt * c1y + tt * tt * tt * p0y;
        double g = sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy)) - r;
        if (g < mn) mn = g;
    }
    return mn;
}

static float diagonal_limit(float rr, float keep)
{
    double d = sqrt(2.0), target = keep * (1.0 - 2.0 * rr), lo = 0.25, hi = 1.0;
    for (int it = 0; it < 24; it++) {
        double mid = (lo + hi) / 2;
        if (diagonal_gap(rr, d, mid) >= target) lo = mid;
        else hi = mid;
    }
    return (float)lo;
}

static const float *neck_get(bool dg, float v)
{
    if (v <= 0.012f) return NULL;
    int k = (int)floorf(v * NECK_LV + 0.5f) - 1;
    if (k < 0) k = 0;
    if (k >= NECK_LV) k = NECK_LV - 1;
    return dg ? diag[k] : ortho[k];
}

// ------------------------------------------------------------ Aufbau
static int pick(void)
{
    int sum = 0;
    for (int i = 0; i < npal; i++) sum += weights[i];
    if (sum <= 0) return rnd(npal);
    int r = rnd(sum);
    for (int i = 0; i < npal; i++) {
        r -= weights[i];
        if (r < 0) return i;
    }
    return 0;
}

static int idx(int c, int r) { return (c < 0 || r < 0 || c >= cols || r >= rows) ? -1 : r * cols + c; }

static void clear_bridge_state(void)
{
    for (int i = 0; i < n; i++) {
        deg[i] = 0;
        link0[i] = link1[i] = -1;
    }
    memset(has, 0, sizeof(has));
}

static void layout(void)
{
    float m = fminf(W, H) * 0.035f;
    pitch = fminf((W - 2 * m) / cols, (H - 2 * m) / rows);
    radius = pitch * dot_size;
    float ox = (W - pitch * cols) / 2.f, oy = (H - pitch * rows) / 2.f;
    for (int i = 0; i < n; i++) {
        x[i] = ox + (i % cols + 0.5f) * pitch;
        y[i] = oy + (i / cols + 0.5f) * pitch;
        rank_[i] = ((i % cols) + 0.35f * (i / cols)) / (cols + 0.35f * rows);   // Morph-Staffelung
    }
    int k = 0;
    for (int c = 0; c < cols; c++)
        for (int r = 0; r < rows; r++) order[k++] = r * cols + c;
    for (int l = 0; l < NECK_LV; l++) neck_build(ortho[l], radius, pitch, (l + 1.f) / NECK_LV);
    diag_max = diagonal_limit(dot_size, DIAG_KEEP);
    for (int l = 0; l < NECK_LV; l++) neck_build(diag[l], radius, pitch * 1.41421356f, (l + 1.f) / NECK_LV * diag_max);
    bounds = (gfx_box_t){(int)floorf(ox - 2), (int)floorf(oy - 2), (int)ceilf(ox + pitch * cols + 2),
                         (int)ceilf(oy + pitch * rows + 2)};
}

static void build(int c, int r)
{
    cols = c;
    rows = r;
    n = c * r;
    bCount = 0;
    clear_bridge_state();
    for (int i = 0; i < n; i++) {
        ci[i] = pick();
        phase[i] = rndf() * 6.2832f;
        scale_[i] = 1.f;
        cur[i] = palette[ci[i]];
        pop[i] = false;
    }
    layout();
}

void matrix_init(float w, float h)
{
    W = w;
    H = h;
    build(cfg_cols, cfg_rows);
}

static void release_b(int i, float dur)
{
    if (bPhase[i] == SHRINK) return;
    bPhase[i] = SHRINK;
    bT[i] = 0.f;
    bDur[i] = fmaxf(0.01f, dur);
    bFrom[i] = bV[i];
}

static void release_all(float dur)
{
    for (int i = 0; i < bCount; i++) release_b(i, dur);
}

static bool same_colors(const uint32_t *dots, const int *w, int k)
{
    if (k != npal) return false;
    for (int i = 0; i < k; i++)
        if (dots[i] != palette[i] || w[i] != weights[i]) return false;
    return true;
}

void matrix_configure(int c, int r, float ds, float sp, float dens, bool dg, const uint32_t *dots, const int *w, int k)
{
    speed = sp;
    density = dens;
    diagonal = dg;
    if (k < 1) return;
    if (k > MAXPAL) k = MAXPAL;
    if (c * r > MATRIX_MAX) r = MATRIX_MAX / c;
    if (c != cfg_cols || r != cfg_rows) {
        cfg_cols = c;
        cfg_rows = r;
        dot_size = ds;
        memcpy(palette, dots, k * sizeof(uint32_t));
        memcpy(weights, w, k * sizeof(int));
        npal = k;
        build(c, r);
        return;
    }
    if (fabsf(ds - dot_size) > 1e-4f) {
        dot_size = ds;
        bCount = 0;
        clear_bridge_state();
        layout();
    }
    if (!same_colors(dots, w, k)) {   // neue Palette: Farben laufen als Welle von links nach rechts um
        memcpy(palette, dots, k * sizeof(uint32_t));
        memcpy(weights, w, k * sizeof(int));
        npal = k;
        for (int i = 0; i < n; i++) {
            int nc = ci[i] < npal ? ci[i] : pick();
            pop[i] = true;
            popFrom[i] = cur[i];
            popT[i] = -(x[i] / fmaxf(1.f, W)) * 0.7f;
            popDur[i] = 0.7f;
            ci[i] = nc;
        }
        release_all(0.25f);
    }
}

// ------------------------------------------------------------ Brücken
static int dir_code(int dc, int dr)
{
    if (dr == 0) return E_;
    if (dc == 0) return S_;
    return dc > 0 ? SE_ : SW_;
}

/** Winkel zwischen vorhandener und neuer Verbindung am Punkt at mindestens 90°. */
static bool bend_ok(int at, int to)
{
    int p = link0[at] >= 0 ? link0[at] : link1[at];
    if (p < 0) return true;
    int ac = at % cols, ar = at / cols;
    int v1c = p % cols - ac, v1r = p / cols - ar, v2c = to % cols - ac, v2r = to / cols - ar;
    return v1c * v2c + v1r * v2r <= 0;
}

/** Liegt target schon in der Kette von start? (dann gäbe es einen Ring) */
static bool in_chain(int start, int target)
{
    for (int side = 0; side < 2; side++) {
        int prev = start, c = side == 0 ? link0[start] : link1[start];
        for (int guard = 0; c >= 0 && guard < n; guard++) {
            if (c == target) return true;
            int next = link0[c] == prev ? link1[c] : link0[c];
            prev = c;
            c = next;
        }
    }
    return false;
}

static void add(int a, int b, int dir)
{
    if (bCount >= MAXB) return;
    int i = bCount++;
    bA[i] = a;
    bB[i] = b;
    bDir[i] = (uint8_t)dir;
    bPhase[i] = GROW;
    bT[i] = 0.f;
    bDur[i] = (1.2f + rndf()) / speed;
    bHold[i] = (2.5f + rndf() * 5.f) / speed;
    bV[i] = 0.f;
    bWob[i] = rndf() * 6.2832f;
    has[a * 4 + dir] = true;
    deg[a]++;
    deg[b]++;
    if (link0[a] < 0) link0[a] = b; else link1[a] = b;
    if (link0[b] < 0) link0[b] = a; else link1[b] = a;
}

static void unlink_(int a, int b)
{
    if (link0[a] == b) link0[a] = -1;
    else if (link1[a] == b) link1[a] = -1;
}

static void remove_b(int i)
{
    has[bA[i] * 4 + bDir[i]] = false;
    deg[bA[i]]--;
    deg[bB[i]]--;
    unlink_(bA[i], bB[i]);
    unlink_(bB[i], bA[i]);
    int last = --bCount;
    if (i != last) {
        bA[i] = bA[last];
        bB[i] = bB[last];
        bDir[i] = bDir[last];
        bPhase[i] = bPhase[last];
        bT[i] = bT[last];
        bDur[i] = bDur[last];
        bHold[i] = bHold[last];
        bV[i] = bV[last];
        bFrom[i] = bFrom[last];
        bWob[i] = bWob[last];
    }
}

static bool try_spawn(void)
{
    for (int attempt = 0; attempt < 12; attempt++) {
        int a = -1;
        if (rndf() < 0.7f) {   // bevorzugt Kettenenden verlängern: wächst wie ein Virus
            for (int k = 0; k < 10; k++) {
                int i = rnd(n);
                if (deg[i] == 1 && !pop[i]) {
                    a = i;
                    break;
                }
            }
        }
        if (a < 0) a = rnd(n);
        if (deg[a] >= 2 || pop[a]) continue;
        int k = rnd(diagonal ? 8 : 4);
        int ca = a % cols, ra = a / cols;
        int b = idx(ca + DC[k], ra + DR[k]);
        if (b < 0 || ci[b] != ci[a] || deg[b] >= 2 || pop[b]) continue;
        int first = a, second = b, dc = DC[k], dr = DR[k];
        if (dr < 0 || (dr == 0 && dc < 0)) {
            first = b;
            second = a;
            dc = -dc;
            dr = -dr;
        }
        int dir = dir_code(dc, dr);
        if (has[first * 4 + dir]) continue;
        int fc = first % cols, fr = first / cols;
        if (dir == SE_) {
            int other = idx(fc + 1, fr);
            if (other >= 0 && has[other * 4 + SW_]) continue;
        } else if (dir == SW_) {
            int other = idx(fc - 1, fr);
            if (other >= 0 && has[other * 4 + SE_]) continue;
        }
        if (in_chain(first, second) || !bend_ok(first, second) || !bend_ok(second, first)) continue;
        add(first, second, dir);
        return true;
    }
    return false;
}

static void drift(void)
{
    for (int attempt = 0; attempt < 8; attempt++) {
        int i = rnd(n);
        if (deg[i] != 0 || pop[i]) continue;
        int c = i % cols, r = i / cols;
        int nb = -1, seen = 0;
        for (int k = 0; k < 4; k++) {
            int j = idx(c + DC[k], r + DR[k]);
            if (j >= 0 && ci[j] != ci[i] && rnd(++seen) == 0) nb = j;
        }
        int nc = nb >= 0 && rndf() < 0.55f ? ci[nb] : pick();
        if (nc == ci[i]) return;
        pop[i] = true;
        popFrom[i] = palette[ci[i] % npal];
        popT[i] = 0.f;
        popDur[i] = 0.8f / fminf(2.f, speed);
        ci[i] = nc;
        return;
    }
}

// ------------------------------------------------------------ Simulation
void matrix_step(float dt, bool simulate)
{
    t += dt;
    if (t > 6283.2f) t -= 6283.2f;
    if (simulate) {
        int target = (int)lroundf(density * n * 0.45f);
        spawnT -= dt;
        if (spawnT <= 0.f) {
            spawnT = (0.12f + rndf() * 0.45f) / speed;
            if (bCount < target) {
                try_spawn();
            } else if (bCount > target + 2) {
                for (int i = 0; i < bCount; i++) {
                    if (bPhase[i] == HOLD) {
                        release_b(i, (0.9f + rndf() * 0.7f) / speed);
                        break;
                    }
                }
            }
        }
        driftT -= dt;
        if (driftT <= 0.f) {
            driftT = (1.2f + rndf() * 1.8f) / speed;
            drift();
        }
    }
    for (int i = 0; i < bCount; i++) {
        bT[i] += dt;
        float u = fminf(1.f, bT[i] / bDur[i]);
        if (bPhase[i] == GROW) {
            bV[i] = ease_io(u);
            if (u >= 1.f) {
                bPhase[i] = HOLD;
                bT[i] = 0.f;
            }
        } else if (bPhase[i] == HOLD) {
            bV[i] = 0.93f + 0.07f * cosf(t * 1.6f * speed + bWob[i]);
            if (bT[i] >= bHold[i]) release_b(i, (0.9f + rndf() * 0.7f) / speed);
        } else {   // zäh dünner werden, dann abreißen
            bV[i] = bFrom[i] * (1.f - u * u);
            if (bV[i] < 0.1f && u > 0.5f) bV[i] = 0.f;
        }
    }
    for (int i = bCount - 1; i >= 0; i--)
        if (bPhase[i] == SHRINK && (bT[i] >= bDur[i] || bV[i] <= 0.f)) remove_b(i);
    for (int i = 0; i < n; i++) {
        if (pop[i]) {
            popT[i] += dt;
            if (popT[i] >= popDur[i]) pop[i] = false;
        }
    }
    float breathe = 6.2832f / 4.5f * speed;
    for (int i = 0; i < n; i++) {
        uint32_t col = palette[ci[i] % npal];
        float s = 1.f;
        if (pop[i]) {
            if (popT[i] < 0.f) {
                col = popFrom[i];
            } else {
                float u = popT[i] / popDur[i];
                s = fabsf(cosf(u * (float)M_PI));
                s = s * s * (3.f - 2.f * s);
                if (u < 0.5f) col = popFrom[i];
            }
        } else if (deg[i] == 0) {
            s = 1.f - 0.05f * (0.5f + 0.5f * sinf(t * breathe + phase[i]));
        }
        cur[i] = col;
        scale_[i] = s;
    }
}

// ------------------------------------------------------------ Zeichnen
static void draw_neck(gfx_buf_t *b, int i, float v, uint32_t col)
{
    const float *p = neck_get(bDir[i] >= SE_, v);
    if (!p) return;
    int a = bA[i];
    float ang = ANGLE[bDir[i]] * (float)M_PI / 180.f, c = cosf(ang), s = sinf(ang);
    float pts[2 * NECK_PTS];
    for (int k = 0; k < NECK_PTS; k++) {
        float px = p[2 * k], py = p[2 * k + 1];
        pts[2 * k] = x[a] + px * c - py * s;
        pts[2 * k + 1] = y[a] + px * s + py * c;
    }
    const int ends[1] = {NECK_PTS};
    gfx_poly(b, pts, ends, 1, col, 1.f);
}

void matrix_draw(gfx_buf_t *b, float dim, gfx_box_t *dirty)
{
    // Abdunkeln statt Transparenz: auf Schwarz gleich, aber deckend (keine helleren Säume an Überlappungen)
    for (int i = 0; i < bCount; i++) {
        uint32_t c = dim >= 1.f ? cur[bA[i]] : gfx_shade(cur[bA[i]], dim);
        draw_neck(b, i, fminf(1.f, bV[i]), c);
    }
    for (int i = 0; i < n; i++) {
        float r = radius * scale_[i];
        if (r < 0.4f) continue;
        gfx_dot(b, x[i], y[i], r, dim >= 1.f ? cur[i] : gfx_shade(cur[i], dim), dirty);
    }
    if (dirty) gfx_box_add(dirty, &bounds);
}

void matrix_draw_morph(gfx_buf_t *b, float m, const float *ax, const float *ay, const float *ar, const uint32_t *acol)
{
    float bridge_k = m > 0.8f ? (m - 0.8f) / 0.2f : 0.f;
    if (bridge_k > 0.f)
        for (int i = 0; i < bCount; i++) draw_neck(b, i, fminf(1.f, bV[i]) * bridge_k, cur[bA[i]]);
    gfx_box_t scratch;
    gfx_box_clear(&scratch);
    for (int i = 0; i < n; i++) {
        float u = (m - 0.3f * rank_[i]) / 0.7f;
        u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
        float e = ease_io(u);
        float px = ax[i] + (x[i] - ax[i]) * e, py = ay[i] + (y[i] - ay[i]) * e;
        float r = ar[i] + (radius * scale_[i] - ar[i]) * e;
        float cu = u * u * (3.f - 2.f * u);
        if (r >= 0.4f) gfx_dot(b, px, py, r, gfx_lerp(acol[i], cur[i], cu), &scratch);
    }
}

int matrix_count(void) { return n; }
float matrix_radius(void) { return radius; }
const float *matrix_x(void) { return x; }
const float *matrix_y(void) { return y; }
const float *matrix_scales(void) { return scale_; }
const uint32_t *matrix_colors(void) { return cur; }
const int *matrix_order(void) { return order; }
