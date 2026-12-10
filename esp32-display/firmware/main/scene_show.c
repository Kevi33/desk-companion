// Gleiche Formeln wie ShowScene.java und die Live-Vorschau im Web-Konfigurator.
#include "scene_show.h"
#include <math.h>
#include <string.h>
#include "esp_random.h"

#define N 360
#define K 12
#define WAVE 5
#define MAXPAL 8

static const int G[K] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 1, 1};
static const float SIZE[K] = {1.f, .95f, .9f, .85f, 1.f, .95f, .95f, .8f, .95f, 1.3f, 1.f, .95f};
static const float ENTER_S = 1.5f, HOLD_S = 7.f, MORPH_S = 1.8f, STAGGER_S = 0.6f;
static const float CAM = 3.2f;

static float W = 800.f, H = 480.f;
static int mode = SHOW_KUGEL;
static float speed = 1.f, t;
static uint32_t palette[MAXPAL] = {0xD95B26, 0xA8D5F2, 0x4A6B82, 0x2C353D};
static int weights[MAXPAL] = {3, 4, 4, 2};
static int npal = 4;
static uint32_t bright[MAXPAL] = {0xD95B26, 0xA8D5F2, 0x4A6B82};
static int nbright = 3;

static float shp[K][N * 3];
static float wave[N * 3];
static int band[N];
static int shapeA, shapeB;
static float shapeT;

static float M[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
static float velYaw, velPitch, orthoT;
static bool dragging;
static int64_t lastDragMs;

static float gx[N], gy[N], gr[N], gz[N];
static uint32_t gc[N];
static int order[N];
// Angezeigte Punkte (mit Übergang aus der Matrix bzw. zurück) und Übergangsziele
static float x[N], y[N], r[N], fx[N], fy[N], fr[N], lx[N], ly[N], lr[N], stag[N];
static uint32_t col[N], fc[N], lc[N];
static int x_order[N];
static float enterT = 99.f, leaveT;
static bool leaving;

static int rnd(int n) { return (int)(esp_random() % (uint32_t)n); }

static float hash(int j, int s)
{
    double v = sin(j * 12.9898 + s * 78.233) * 43758.5453;
    return (float)(v - floor(v));
}

static void put(float *a, int j, double px, double py, double pz)
{
    a[j * 3] = (float)px;
    a[j * 3 + 1] = (float)py;
    a[j * 3 + 2] = (float)pz;
}

static void lorenz(float *out, int n)
{
    double x = 0.1, y = 0, z = 0, dt = 0.008;
    for (int s = 0; s < 1500; s++) {
        double dx = 10 * (y - x), dy = x * (28 - z) - y, dz = x * y - 8.0 / 3 * z;
        x += dx * dt; y += dy * dt; z += dz * dt;
    }
    for (int j = 0; j < n; j++) {
        for (int s = 0; s < 3; s++) {
            double dx = 10 * (y - x), dy = x * (28 - z) - y, dz = x * y - 8.0 / 3 * z;
            x += dx * dt; y += dy * dt; z += dz * dt;
        }
        put(out, j, x / 22, -(z - 25) / 22, y / 22);
    }
}

static void build_shapes(void)
{
    static float tmp[N * 3];
    const double golden = M_PI * (3 - sqrt(5));
    for (int k = 0; k < K; k++) {
        int n = N / G[k];
        for (int j = 0; j < n; j++) {
            double s = (double)j / n;
            switch (k) {
            case 0: { // Kugel
                double yy = 1 - 2 * (j + 0.5) / n, rr = sqrt(1 - yy * yy), th = golden * j;
                put(tmp, j, cos(th) * rr, yy, sin(th) * rr);
                break;
            }
            case 1: { // Donut 24 × 15
                int a = j % 24, b = j / 24;
                double u = 2 * M_PI * (a + 0.5 * (b & 1)) / 24, v = 2 * M_PI * b / 15;
                double rr = 0.68 + 0.3 * cos(v);
                put(tmp, j, rr * cos(u), 0.3 * sin(v), rr * sin(u));
                break;
            }
            case 2: { // Kleeblattknoten als Röhre
                double tt = 2 * M_PI * (j / 3) / 120.0, ring = 2 * M_PI * (j % 3) / 3 + tt * 3;
                double rr = 2 + cos(3 * tt);
                double cx = rr * cos(2 * tt) / 3.2, cy = rr * sin(2 * tt) / 3.2, cz = sin(3 * tt) / 3.2;
                double nx = cos(2 * tt), ny = sin(2 * tt), off = 0.075;
                put(tmp, j, cx + off * cos(ring) * nx, cz + off * sin(ring), cy + off * cos(ring) * ny);
                break;
            }
            case 3: { // Galaxie
                if (j < 50) {
                    double rr = 0.18 * cbrt(hash(j, 1)), th = 2 * M_PI * hash(j, 2), ph = acos(2 * hash(j, 3) - 1);
                    put(tmp, j, rr * sin(ph) * cos(th), rr * cos(ph) * 0.6, rr * sin(ph) * sin(th));
                } else {
                    int arm = j & 1;
                    double q = ((j - 50) / 2) / 155.0;
                    double rr = 0.15 + 0.85 * q + (hash(j, 4) - 0.5) * 0.08;
                    double th = arm * M_PI + q * 3.4 * M_PI + (hash(j, 5) - 0.5) * 0.45 * (1.2 - q);
                    put(tmp, j, rr * cos(th), (hash(j, 6) - 0.5) * 0.1 * (1 - q), rr * sin(th));
                }
                break;
            }
            case 4: { // DNA
                if (j < 240) {
                    double q = (j / 2) / 120.0, a = q * 4 * M_PI + (j & 1) * M_PI;
                    put(tmp, j, 0.42 * cos(a), -1 + 2 * q, 0.42 * sin(a));
                } else {
                    int rung = (j - 240) / 10, m = (j - 240) % 10;
                    double q = (rung + 0.5) / 12.0, a = q * 4 * M_PI, f = -1 + 2 * (m + 0.5) / 10;
                    put(tmp, j, 0.42 * cos(a) * f, -1 + 2 * q, 0.42 * sin(a) * f);
                }
                break;
            }
            case 5: // Wellenfeld 20 × 18
                put(tmp, j, -1 + 2 * (j % 20) / 19.0, 0, -0.9 + 1.8 * (j / 20) / 17.0);
                break;
            case 6: { // Möbiusband 36 × 10
                double u = 2 * M_PI * (j % 36) / 36, v = -0.32 + 0.64 * (j / 36) / 9.0;
                double rr = 0.8 + v * cos(u / 2);
                put(tmp, j, rr * cos(u), v * sin(u / 2), rr * sin(u));
                break;
            }
            case 7: // Lorenz: unten
                break;
            case 8: { // Atom
                if (j < 60) {
                    double yy = 1 - 2 * (j + 0.5) / 60, rr = sqrt(1 - yy * yy), th = golden * j;
                    put(tmp, j, 0.16 * cos(th) * rr, 0.16 * yy, 0.16 * sin(th) * rr);
                } else {
                    int orb = (j - 60) / 100;
                    double a = 2 * M_PI * ((j - 60) % 100) / 100, tilt = orb * M_PI / 3;
                    double ox = 0.95 * cos(a), oz = 0.95 * sin(a) * 0.35, oy = 0.95 * sin(a);
                    put(tmp, j, ox * cos(tilt) - oy * sin(tilt), ox * sin(tilt) + oy * cos(tilt), oz);
                }
                break;
            }
            case 9: { // Würfel: 12 Kanten × 10
                int e = j / 10;
                double f = -0.65 + 1.3 * (j % 10) / 9.0, a = 0.65;
                double p = (e & 1) == 0 ? -a : a, q = ((e >> 1) & 1) == 0 ? -a : a;
                if (e < 4) put(tmp, j, f, p, q);
                else if (e < 8) put(tmp, j, p, f, q);
                else put(tmp, j, p, q, f);
                break;
            }
            case 10: { // Herz in 6 Schichten
                int layer = j / 60;
                double th = 2 * M_PI * (j % 60) / 60, z = -0.3 + 0.6 * layer / 5.0;
                double sc = sqrt(fmax(0.05, 1 - (z / 0.36) * (z / 0.36)));
                double sn = sin(th);
                double hx = 16 * sn * sn * sn / 17;
                double hy = (13 * cos(th) - 5 * cos(2 * th) - 2 * cos(3 * th) - cos(4 * th)) / 17;
                put(tmp, j, hx * sc * 0.9, (hy * sc + 0.05) * 0.9, z);
                break;
            }
            default: { // Tornado
                double rr = 0.12 + 0.78 * s + (hash(j, 7) - 0.5) * 0.06, a = s * 16 * M_PI;
                put(tmp, j, rr * cos(a), -1 + 2 * s, rr * sin(a));
            }
            }
        }
        if (k == 7) lorenz(tmp, n);
        for (int i = 0; i < N; i++) {
            int j = i / G[k];
            shp[k][i * 3] = tmp[j * 3];
            shp[k][i * 3 + 1] = tmp[j * 3 + 1];
            shp[k][i * 3 + 2] = tmp[j * 3 + 2];
        }
    }
    memcpy(wave, shp[WAVE], sizeof(wave));
}

static void assign_bands(void)
{
    int sum = 0;
    for (int i = 0; i < npal; i++) sum += weights[i] > 0 ? weights[i] : 0;
    if (sum < 1) sum = 1;
    for (int i = 0; i < N; i++) {
        float v = fmodf((shp[0][i * 3 + 1] + 1.f) * 0.5f * 2.f, 1.f) * (float)sum;
        int acc = 0, b = npal - 1;
        for (int j = 0; j < npal; j++) {
            acc += weights[j] > 0 ? weights[j] : 0;
            if (v < acc) { b = j; break; }
        }
        band[i] = b;
    }
}

static void rotate(float yaw, float pitch)
{
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float r00 = cy, r01 = sy * sp, r02 = sy * cp;
    float r10 = 0, r11 = cp, r12 = -sp;
    float r20 = -sy, r21 = cy * sp, r22 = cy * cp;
    float T[9];
    for (int c = 0; c < 3; c++) {
        float m0 = M[c], m1 = M[3 + c], m2 = M[6 + c];
        T[c] = r00 * m0 + r01 * m1 + r02 * m2;
        T[3 + c] = r10 * m0 + r11 * m1 + r12 * m2;
        T[6 + c] = r20 * m0 + r21 * m1 + r22 * m2;
    }
    memcpy(M, T, sizeof(M));
}

static void orthonormalize(void)
{
    float l = sqrtf(M[0] * M[0] + M[1] * M[1] + M[2] * M[2]);
    M[0] /= l; M[1] /= l; M[2] /= l;
    float d = M[0] * M[3] + M[1] * M[4] + M[2] * M[5];
    M[3] -= d * M[0]; M[4] -= d * M[1]; M[5] -= d * M[2];
    l = sqrtf(M[3] * M[3] + M[4] * M[4] + M[5] * M[5]);
    M[3] /= l; M[4] /= l; M[5] /= l;
    M[6] = M[1] * M[5] - M[2] * M[4];
    M[7] = M[2] * M[3] - M[0] * M[5];
    M[8] = M[0] * M[4] - M[1] * M[3];
}

static float ease(float u)
{
    if (u <= 0.f) return 0.f;
    if (u >= 1.f) return 1.f;
    return u < 0.5f ? 4.f * u * u * u : 1.f - powf(-2.f * u + 2.f, 3) / 2.f;
}

static uint32_t gradient(float q)
{
    if (nbright == 1) return bright[0];
    float f = q * nbright;
    int a = (int)f % nbright;
    float u = f - (int)f;
    u = u * u * (3.f - 2.f * u);
    return gfx_lerp(bright[a], bright[(a + 1) % nbright], u);
}

void show_init(float w, float h)
{
    W = w;
    H = h;
    for (int i = 0; i < N; i++) order[i] = i;
    build_shapes();
    assign_bands();
    rotate(0.f, 0.38f);
    shapeA = rnd(K);
    shapeB = (shapeA + 1 + rnd(K - 1)) % K;
}

void show_set_mode(int m)
{
    mode = m == SHOW_FORMEN ? SHOW_FORMEN : SHOW_KUGEL;
    shapeT = 0.f;
}

int show_mode(void) { return mode; }

void show_configure(const uint32_t *dots, const int *w, int n, float sp)
{
    if (n > MAXPAL) n = MAXPAL;
    if (n >= 2) {
        npal = n;
        for (int i = 0; i < n; i++) {
            palette[i] = dots[i];
            weights[i] = w[i];
        }
    }
    speed = sp;
    nbright = 0;
    for (int i = 0; i < npal; i++)
        if (gfx_luma(palette[i]) >= 0.14f) bright[nbright++] = palette[i];
    if (nbright == 0) bright[nbright++] = palette[0];
    assign_bands();
}

void show_drag(float dx, float dy, int64_t ms)
{
    float k = 3.2f / fminf(W, H);
    float yaw = dx * k, pitch = dy * k;
    rotate(yaw, pitch);
    float dt = lastDragMs > 0 ? fmaxf(0.008f, fminf(0.1f, (ms - lastDragMs) / 1000.f)) : 0.016f;
    velYaw = 0.5f * velYaw + 0.5f * yaw / dt;
    velPitch = 0.5f * velPitch + 0.5f * pitch / dt;
    lastDragMs = ms;
    dragging = true;
}

void show_release(void)
{
    dragging = false;
    lastDragMs = 0;
    velYaw = fmaxf(-9.f, fminf(9.f, velYaw));
    velPitch = fmaxf(-9.f, fminf(9.f, velPitch));
}

static void update_wave(void)
{
    float tt = t * speed;
    for (int i = 0; i < N; i++) {
        float wx = wave[i * 3], wz = wave[i * 3 + 2];
        float d = sqrtf(wx * wx + wz * wz);
        shp[WAVE][i * 3 + 1] = 0.2f * sinf(d * 7.f - tt * 2.2f) * (1.1f - 0.5f * d);
    }
}

static void project(void)
{
    float cx = W / 2.f, cy = H / 2.f, R = fminf(W, H) * 0.40f;
    bool kugel = mode == SHOW_KUGEL;
    const float *A = shp[kugel ? 0 : shapeA], *B = shp[kugel ? 0 : shapeB];
    float sizeA = kugel ? 1.f : SIZE[shapeA], sizeB = kugel ? 1.f : SIZE[shapeB];
    bool morphing = !kugel && shapeT > HOLD_S;
    float wv = fmodf(t * 0.11f * speed, 1.f) * 2.8f - 1.4f;
    float breathe = 1.f + 0.015f * sinf(t * 1.1f);
    for (int i = 0; i < N; i++) {
        float ox = A[i * 3], oy = A[i * 3 + 1], oz = A[i * 3 + 2], size = sizeA;
        if (morphing) {
            float e = ease((shapeT - HOLD_S - STAGGER_S * i / N) / MORPH_S);
            if (e > 0.f) {
                ox += (B[i * 3] - ox) * e;
                oy += (B[i * 3 + 1] - oy) * e;
                oz += (B[i * 3 + 2] - oz) * e;
                size += (sizeB - size) * e;
            }
        }
        float px = M[0] * ox + M[1] * oy + M[2] * oz;
        float py = M[3] * ox + M[4] * oy + M[5] * oz;
        float pz = M[6] * ox + M[7] * oy + M[8] * oz;
        float p = CAM / (CAM - pz) * breathe;
        float d = fmaxf(0.f, fminf(1.f, (pz + 1.f) * 0.5f));
        gx[i] = cx + R * px * p;
        gy[i] = cy - R * py * p;
        gz[i] = pz;
        float base = R * 0.026f * size;
        if (kugel) {
            float dw = (shp[0][i * 3 + 1] - wv) * 7.f;
            float bump = expf(-dw * dw);
            gr[i] = base * (0.45f + 0.8f * d) * p * (1.f + 0.55f * bump);
            gc[i] = gfx_shade(palette[band[i] % npal], fminf(1.15f, 0.16f + 0.84f * d + 0.35f * bump));
        } else {
            float q = fmodf((float)i / N + t * 0.04f * speed, 1.f);
            float sp = fmodf((float)i / N - fmodf(t * 0.22f * speed, 1.f) + 1.5f, 1.f) - 0.5f;
            float sparkle = expf(-sp * sp * 220.f);
            gr[i] = base * (0.45f + 0.8f * d) * p * (1.f + 0.6f * sparkle);
            gc[i] = gfx_shade(gradient(q), fminf(1.25f, 0.22f + 0.85f * d + 0.35f * sparkle));
        }
    }
}

void show_step(float dt)
{
    t += dt;
    float aut = 0.38f * speed;
    if (!dragging) {
        float a = fminf(1.f, dt * 1.4f);
        velYaw += (aut - velYaw) * a;
        velPitch -= velPitch * a;
        rotate(velYaw * dt, velPitch * dt);
    }
    orthoT += dt;
    if (orthoT > 2.f) {
        orthoT = 0.f;
        orthonormalize();
    }
    if (mode == SHOW_FORMEN) {
        shapeT += dt * fmaxf(0.5f, speed);
        if (shapeT >= HOLD_S + MORPH_S + STAGGER_S) {
            shapeA = shapeB;
            int nb = rnd(K - 1);
            shapeB = nb >= shapeA ? nb + 1 : nb;
            shapeT = 0.f;
        }
        if (shapeA == WAVE || shapeB == WAVE) update_wave();
    }
    project();
    enterT += dt;
    if (enterT > 99.f) enterT = 99.f;
    if (leaving) leaveT += dt;
    for (int i = 0; i < N; i++) {
        float px = gx[i], py = gy[i], pr = gr[i];
        uint32_t pc = gc[i];
        float d = STAGGER_S * i / N;
        if (enterT < ENTER_S + STAGGER_S) {
            float e = ease((enterT - d) / ENTER_S);
            px = fx[i] + (px - fx[i]) * e;
            py = fy[i] + (py - fy[i]) * e;
            pr = fr[i] + (pr - fr[i]) * e;
            pc = gfx_lerp(fc[i], pc, e);
        }
        if (leaving) {
            float e = ease((leaveT - d) / ENTER_S);
            px += (lx[i] - px) * e;
            py += (ly[i] - py) * e;
            pr += (lr[i] - pr) * e;
            pc = gfx_lerp(pc, lc[i], e);
        }
        x[i] = px;
        y[i] = py;
        r[i] = pr;
        col[i] = pc;
    }
    for (int i = 1; i < N; i++) {   // hinten zuerst (fast sortiert → Einfügesortieren)
        int v = order[i], j = i - 1;
        while (j >= 0 && gz[order[j]] > gz[v]) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = v;
    }
}

void show_draw(gfx_buf_t *b, float dim, gfx_box_t *dirty)
{
    for (int k = 0; k < N; k++) {
        int i = order[k];
        if (r[i] < 0.35f) continue;
        gfx_dot(b, x[i], y[i], r[i], dim >= 1.f ? col[i] : gfx_shade(col[i], dim), dirty);
    }
}

// ------------------------------------------------------------ Übergänge (wie ShowScene.java)
void show_enter_from(const float *sx, const float *sy, float sr, const float *sscale, const uint32_t *scol, int n)
{
    if (n < 1) n = 1;
    for (int i = 0; i < N; i++) {
        int j = i % n;
        fx[i] = sx[j];
        fy[i] = sy[j];
        fr[i] = i < n ? sr * (sscale ? sscale[j] : 1.f) : 0.f;
        fc[i] = scol[j];
    }
    enterT = 0.f;
    leaving = false;
}

void show_switch_to(int m)
{
    memcpy(fx, x, sizeof(x));
    memcpy(fy, y, sizeof(y));
    memcpy(fr, r, sizeof(r));
    memcpy(fc, col, sizeof(col));
    show_set_mode(m);
    enterT = 0.f;
    leaving = false;
}

void show_leave_to(const float *dx, const float *dy, float dr, const float *dscale, const uint32_t *dcol, int n)
{
    if (n < 1) n = 1;
    for (int i = 0; i < N; i++) {
        int j = i % n;
        lx[i] = dx[j];
        ly[i] = dy[j];
        lr[i] = i < n ? dr * (dscale ? dscale[j] : 1.f) : 0.f;
        lc[i] = dcol[j];
    }
    leaving = true;
    leaveT = 0.f;
}

void show_snap(void)
{
    enterT = 99.f;
    leaving = false;
}

bool show_leaving(void) { return leaving; }
bool show_leave_done(void) { return leaving && leaveT >= ENTER_S + STAGGER_S; }
void show_cancel_leave(void) { leaving = false; }
int show_count(void) { return N; }
const int *show_x_order(void) { return x_order; }

void show_sort_by_x(void)
{
    for (int i = 0; i < N; i++) x_order[i] = i;
    for (int i = 1; i < N; i++) {
        int v = x_order[i], j = i - 1;
        while (j >= 0 && x[x_order[j]] > x[v]) {
            x_order[j + 1] = x_order[j];
            j--;
        }
        x_order[j + 1] = v;
    }
    for (int k = 0; k < N; k++) stag[x_order[k]] = (float)k / N;
}

void show_draw_morph(gfx_buf_t *b, float m, const float *ax, const float *ay, const float *ar, const uint32_t *acol)
{
    gfx_box_t scratch;
    gfx_box_clear(&scratch);
    for (int k = 0; k < N; k++) {
        int i = order[k];
        float u = (m - 0.3f * stag[i]) / 0.7f;
        float e = ease(u);
        float cu = u <= 0.f ? 0.f : (u >= 1.f ? 1.f : u * u * (3.f - 2.f * u));
        float rr = ar[i] + (r[i] - ar[i]) * e;
        if (rr < 0.35f) continue;
        gfx_dot(b, ax[i] + (x[i] - ax[i]) * e, ay[i] + (y[i] - ay[i]) * e, rr, gfx_lerp(acol[i], col[i], cu), &scratch);
    }
}
