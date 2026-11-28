package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;

import java.util.Random;

/**
 * Weitere Idle-Animationen aus Punkten, neben der Slime-Matrix – alles echte 3D-Punktwolken:
 *
 * <ul>
 * <li><b>Kugel</b>: 360 Punkte (Fibonacci-Verteilung), Farbbänder aus der Palette, ab und zu
 * läuft eine Lichtwelle von Pol zu Pol.</li>
 * <li><b>Formen</b>: Kugel, Donut, Kleeblattknoten, Galaxie, DNA, Wellenfeld, Möbiusband,
 * Lorenz-Attraktor, Atom, Würfel, Herz und Tornado – alle 7 s fließen die Punkte im Raum in
 * die nächste Form.</li>
 * </ul>
 *
 * Alles dreht sich langsam und lässt sich mit dem Finger in jede Richtung drehen (mit
 * Schwung); danach übernimmt wieder die Eigendrehung. Vorne = größer und heller.
 * Beim Wechsel fliegen die Punkte aus der Matrix bzw. aus den Ringen der Aktiv-Ansicht hinein.
 * Gleiche Formeln wie die Live-Vorschau im Web-Konfigurator. Pro Frame keine Objekte.
 */
final class ShowScene {
    static final int KUGEL = 1, FORMEN = 2;
    static final int N = 360;
    static final String[] NAMES = {"Kugel", "Donut", "Knoten", "Galaxie", "DNA", "Welle", "Möbius",
            "Lorenz", "Atom", "Würfel", "Herz", "Tornado"};
    private static final int K = 12, WAVE = 5;
    /** Punkte je Platz: der Würfel zeigt 120 Punkte (je 3 übereinander, fächern beim Übergang auf). */
    private static final int[] G = {1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 1, 1};
    private static final float[] SIZE = {1f, .95f, .9f, .85f, 1f, .95f, .95f, .8f, .95f, 1.3f, 1f, .95f};
    private static final float R0 = 6f;                 // Basis-Kreis, wird skaliert (eine Textur)
    private static final float ENTER_S = 1.5f, HOLD_S = 7f, MORPH_S = 1.8f, STAGGER_S = 0.6f;
    private static final float CAM = 3.2f;

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Random rnd = new Random();
    private float W = 854f, H = 480f;
    private int mode = KUGEL;
    private float speed = 1f, t;
    private int[] palette = {0xFFD95B26, 0xFFA8D5F2, 0xFF4A6B82, 0xFF2C353D};
    private int[] weights = {3, 4, 4, 2};
    private int[] bright = {0xFFD95B26, 0xFFA8D5F2, 0xFF4A6B82};

    // Formen im Objektraum (Radius ~1), je Punkt x,y,z
    private final float[][] shp = new float[K][N * 3];
    private final float[] wave = new float[N * 3];
    private final int[] band = new int[N];
    private int shapeA, shapeB;
    private float shapeT;

    // Drehung: Matrix (Zeilen), Eigendrehung + Finger mit Schwung
    private final float[] M = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    private final float[] T9 = new float[9];
    private float velYaw, velPitch, orthoT;
    private boolean dragging;
    private long lastDragMs;

    // Ziel in diesem Frame
    private final float[] gx = new float[N], gy = new float[N], gr = new float[N], gz = new float[N];
    private final int[] gc = new int[N];
    // gezeichnet (nach Übergängen)
    private final float[] x = new float[N], y = new float[N], r = new float[N];
    private final int[] col = new int[N];
    private final int[] order = new int[N];
    final int[] xOrder = new int[N];
    private final float[] stag = new float[N];

    // Übergänge
    private final float[] fx = new float[N], fy = new float[N], fr = new float[N];
    private final int[] fc = new int[N];
    private float enterT = 99f;
    private final float[] lx = new float[N], ly = new float[N], lr = new float[N];
    private final int[] lc = new int[N];
    private boolean leaving;
    private float leaveT;

    ShowScene() {
        for (int i = 0; i < N; i++) {
            order[i] = i;
            xOrder[i] = i;
        }
        buildShapes();
        assignBands();
        rotate(0f, 0.38f);                       // leicht von oben
        shapeA = rnd.nextInt(K);
        shapeB = (shapeA + 1 + rnd.nextInt(K - 1)) % K;
    }

    // ------------------------------------------------------------ Formen
    private static float hash(int j, int s) {
        double v = Math.sin(j * 12.9898 + s * 78.233) * 43758.5453;
        return (float) (v - Math.floor(v));
    }

    private static void put(float[] a, int j, double px, double py, double pz) {
        a[j * 3] = (float) px;
        a[j * 3 + 1] = (float) py;
        a[j * 3 + 2] = (float) pz;
    }

    private void buildShapes() {
        float[] tmp = new float[N * 3];
        double golden = Math.PI * (3 - Math.sqrt(5));
        for (int k = 0; k < K; k++) {
            int n = N / G[k];
            for (int j = 0; j < n; j++) {
                double s = (double) j / n;
                switch (k) {
                    case 0: { // Kugel
                        double yy = 1 - 2 * (j + 0.5) / n, rr = Math.sqrt(1 - yy * yy), th = golden * j;
                        put(tmp, j, Math.cos(th) * rr, yy, Math.sin(th) * rr);
                        break;
                    }
                    case 1: { // Donut 24 x 15
                        int a = j % 24, b = j / 24;
                        double u = 2 * Math.PI * (a + 0.5 * (b & 1)) / 24, v = 2 * Math.PI * b / 15;
                        double rr = 0.68 + 0.3 * Math.cos(v);
                        put(tmp, j, rr * Math.cos(u), 0.3 * Math.sin(v), rr * Math.sin(u));
                        break;
                    }
                    case 2: { // Kleeblattknoten als Röhre: 120 entlang x 3 rundherum
                        double tt = 2 * Math.PI * (j / 3) / 120.0, ring = 2 * Math.PI * (j % 3) / 3 + tt * 3;
                        double rr = 2 + Math.cos(3 * tt);
                        double cx = rr * Math.cos(2 * tt) / 3.2, cy = rr * Math.sin(2 * tt) / 3.2, cz = Math.sin(3 * tt) / 3.2;
                        double nx = Math.cos(2 * tt), ny = Math.sin(2 * tt);
                        double off = 0.075;
                        put(tmp, j, cx + off * Math.cos(ring) * nx, cz + off * Math.sin(ring), cy + off * Math.cos(ring) * ny);
                        break;
                    }
                    case 3: { // Galaxie: Kern + zwei Spiralarme
                        if (j < 50) {
                            double rr = 0.18 * Math.cbrt(hash(j, 1)), th = 2 * Math.PI * hash(j, 2), ph = Math.acos(2 * hash(j, 3) - 1);
                            put(tmp, j, rr * Math.sin(ph) * Math.cos(th), rr * Math.cos(ph) * 0.6, rr * Math.sin(ph) * Math.sin(th));
                        } else {
                            int arm = j & 1;
                            double q = ((j - 50) / 2) / 155.0;
                            double rr = 0.15 + 0.85 * q + (hash(j, 4) - 0.5) * 0.08;
                            double th = arm * Math.PI + q * 3.4 * Math.PI + (hash(j, 5) - 0.5) * 0.45 * (1.2 - q);
                            put(tmp, j, rr * Math.cos(th), (hash(j, 6) - 0.5) * 0.1 * (1 - q), rr * Math.sin(th));
                        }
                        break;
                    }
                    case 4: { // DNA: 2 Stränge x 120 + 12 Sprossen x 10
                        if (j < 240) {
                            double q = (j / 2) / 120.0, a = q * 4 * Math.PI + (j & 1) * Math.PI;
                            put(tmp, j, 0.42 * Math.cos(a), -1 + 2 * q, 0.42 * Math.sin(a));
                        } else {
                            int rung = (j - 240) / 10, m = (j - 240) % 10;
                            double q = (rung + 0.5) / 12.0, a = q * 4 * Math.PI, f = -1 + 2 * (m + 0.5) / 10;
                            put(tmp, j, 0.42 * Math.cos(a) * f, -1 + 2 * q, 0.42 * Math.sin(a) * f);
                        }
                        break;
                    }
                    case 5: { // Wellenfeld 20 x 18 (Höhe wird pro Frame berechnet)
                        put(tmp, j, -1 + 2 * (j % 20) / 19.0, 0, -0.9 + 1.8 * (j / 20) / 17.0);
                        break;
                    }
                    case 6: { // Möbiusband 36 x 10
                        double u = 2 * Math.PI * (j % 36) / 36, v = -0.32 + 0.64 * (j / 36) / 9.0;
                        double rr = 0.8 + v * Math.cos(u / 2);
                        put(tmp, j, rr * Math.cos(u), v * Math.sin(u / 2), rr * Math.sin(u));
                        break;
                    }
                    case 7: // Lorenz-Attraktor: unten berechnet
                        break;
                    case 8: { // Atom: Kern + 3 geneigte Bahnen
                        if (j < 60) {
                            double yy = 1 - 2 * (j + 0.5) / 60, rr = Math.sqrt(1 - yy * yy), th = golden * j;
                            put(tmp, j, 0.16 * Math.cos(th) * rr, 0.16 * yy, 0.16 * Math.sin(th) * rr);
                        } else {
                            int orb = (j - 60) / 100;
                            double a = 2 * Math.PI * ((j - 60) % 100) / 100, tilt = orb * Math.PI / 3;
                            double ox = 0.95 * Math.cos(a), oz = 0.95 * Math.sin(a) * 0.35;
                            double oy = 0.95 * Math.sin(a);
                            // Ellipse in der x-y-Ebene, um z gedreht
                            put(tmp, j, ox * Math.cos(tilt) - oy * Math.sin(tilt), ox * Math.sin(tilt) + oy * Math.cos(tilt), oz);
                        }
                        break;
                    }
                    case 9: { // Würfel: 12 Kanten x 10
                        int e = j / 10;
                        double f = -0.65 + 1.3 * (j % 10) / 9.0, a = 0.65;
                        double[] c = {e & 1, (e >> 1) & 1};
                        double p = c[0] == 0 ? -a : a, q = c[1] == 0 ? -a : a;
                        if (e < 4) put(tmp, j, f, p, q);
                        else if (e < 8) put(tmp, j, p, f, q);
                        else put(tmp, j, p, q, f);
                        break;
                    }
                    case 10: { // Herz in 6 Schichten
                        int layer = j / 60;
                        double th = 2 * Math.PI * (j % 60) / 60, z = -0.3 + 0.6 * layer / 5.0;
                        double sc = Math.sqrt(Math.max(0.05, 1 - (z / 0.36) * (z / 0.36)));
                        double sn = Math.sin(th);
                        double hx = 16 * sn * sn * sn / 17, hy = (13 * Math.cos(th) - 5 * Math.cos(2 * th) - 2 * Math.cos(3 * th) - Math.cos(4 * th)) / 17;
                        put(tmp, j, hx * sc * 0.9, (hy * sc + 0.05) * 0.9, z);
                        break;
                    }
                    default: { // Tornado
                        double rr = 0.12 + 0.78 * s + (hash(j, 7) - 0.5) * 0.06;
                        double a = s * 16 * Math.PI;
                        put(tmp, j, rr * Math.cos(a), -1 + 2 * s, rr * Math.sin(a));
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
        System.arraycopy(shp[WAVE], 0, wave, 0, N * 3);
    }

    private static void lorenz(float[] out, int n) {
        double lx0 = 0.1, ly0 = 0, lz0 = 0, dt = 0.008;
        for (int s = 0; s < 1500; s++) {          // Einschwingen
            double dx = 10 * (ly0 - lx0), dy = lx0 * (28 - lz0) - ly0, dz = lx0 * ly0 - 8.0 / 3 * lz0;
            lx0 += dx * dt;
            ly0 += dy * dt;
            lz0 += dz * dt;
        }
        for (int j = 0; j < n; j++) {
            for (int s = 0; s < 3; s++) {
                double dx = 10 * (ly0 - lx0), dy = lx0 * (28 - lz0) - ly0, dz = lx0 * ly0 - 8.0 / 3 * lz0;
                lx0 += dx * dt;
                ly0 += dy * dt;
                lz0 += dz * dt;
            }
            put(out, j, lx0 / 22, -(lz0 - 25) / 22, ly0 / 22);
        }
    }

    // ------------------------------------------------------------ Aufbau
    void setSize(float w, float h) {
        W = w;
        H = h;
    }

    int mode() {
        return mode;
    }

    void setMode(int m) {
        mode = m == FORMEN ? FORMEN : KUGEL;
        shapeT = 0f;
    }

    void configure(Config c) {
        speed = c.speed;
        palette = c.dots.clone();
        weights = c.weights.clone();
        int k = 0;
        for (int cc : palette) if (Colors.luma(cc) >= 0.14f) k++;
        bright = new int[Math.max(1, k)];
        k = 0;
        for (int cc : palette) if (Colors.luma(cc) >= 0.14f) bright[k++] = cc;
        if (k == 0) bright[0] = palette[0];
        assignBands();
    }

    private void assignBands() {
        int sum = 0;
        for (int w : weights) sum += Math.max(0, w);
        for (int i = 0; i < N; i++) {
            float v = ((shp[0][i * 3 + 1] + 1f) * 0.5f * 2f) % 1f * Math.max(1, sum);
            int acc = 0, b = weights.length - 1;
            for (int j = 0; j < weights.length; j++) {
                acc += Math.max(0, weights[j]);
                if (v < acc) {
                    b = j;
                    break;
                }
            }
            band[i] = b;
        }
    }

    // ------------------------------------------------------------ Drehen
    /** Bildschirm-Achsen: yaw um die senkrechte, pitch um die waagrechte Achse. */
    private void rotate(float yaw, float pitch) {
        float cy = (float) Math.cos(yaw), sy = (float) Math.sin(yaw);
        float cp = (float) Math.cos(pitch), sp = (float) Math.sin(pitch);
        // R = Ry(yaw) * Rx(pitch)
        float r00 = cy, r01 = sy * sp, r02 = sy * cp;
        float r10 = 0, r11 = cp, r12 = -sp;
        float r20 = -sy, r21 = cy * sp, r22 = cy * cp;
        for (int c = 0; c < 3; c++) {
            float m0 = M[c], m1 = M[3 + c], m2 = M[6 + c];
            T9[c] = r00 * m0 + r01 * m1 + r02 * m2;
            T9[3 + c] = r10 * m0 + r11 * m1 + r12 * m2;
            T9[6 + c] = r20 * m0 + r21 * m1 + r22 * m2;
        }
        System.arraycopy(T9, 0, M, 0, 9);
    }

    private void orthonormalize() {
        float l = (float) Math.sqrt(M[0] * M[0] + M[1] * M[1] + M[2] * M[2]);
        M[0] /= l;
        M[1] /= l;
        M[2] /= l;
        float d = M[0] * M[3] + M[1] * M[4] + M[2] * M[5];
        M[3] -= d * M[0];
        M[4] -= d * M[1];
        M[5] -= d * M[2];
        l = (float) Math.sqrt(M[3] * M[3] + M[4] * M[4] + M[5] * M[5]);
        M[3] /= l;
        M[4] /= l;
        M[5] /= l;
        M[6] = M[1] * M[5] - M[2] * M[4];
        M[7] = M[2] * M[3] - M[0] * M[5];
        M[8] = M[0] * M[4] - M[1] * M[3];
    }

    /** Finger zieht (Design-Pixel): sofort mitdrehen, Tempo für den Schwung merken. */
    void drag(float dx, float dy, long timeMs) {
        float k = 3.2f / Math.min(W, H);
        float yaw = dx * k, pitch = dy * k;   // hoch/runter bewusst invertiert (Wunsch), seitlich normal
        rotate(yaw, pitch);
        float dt = lastDragMs > 0 ? Math.max(0.008f, Math.min(0.1f, (timeMs - lastDragMs) / 1000f)) : 0.016f;
        velYaw = 0.5f * velYaw + 0.5f * yaw / dt;
        velPitch = 0.5f * velPitch + 0.5f * pitch / dt;
        lastDragMs = timeMs;
        dragging = true;
    }

    void release() {
        dragging = false;
        lastDragMs = 0;
        float max = 9f;
        velYaw = Math.max(-max, Math.min(max, velYaw));
        velPitch = Math.max(-max, Math.min(max, velPitch));
    }

    // ------------------------------------------------------------ Übergänge
    void enterFrom(float[] sx, float[] sy, float sr, float[] sscale, int[] scol, int n) {
        for (int i = 0; i < N; i++) {
            int j = i % Math.max(1, n);
            fx[i] = sx[j];
            fy[i] = sy[j];
            fr[i] = i < n ? sr * (sscale != null ? sscale[j] : 1f) : 0f;
            fc[i] = scol[j];
        }
        enterT = 0f;
        leaving = false;
    }

    void switchTo(int newMode) {
        System.arraycopy(x, 0, fx, 0, N);
        System.arraycopy(y, 0, fy, 0, N);
        System.arraycopy(r, 0, fr, 0, N);
        System.arraycopy(col, 0, fc, 0, N);
        setMode(newMode);
        enterT = 0f;
        leaving = false;
    }

    void leaveTo(float[] dx, float[] dy, float dr, float[] dscale, int[] dcol, int n) {
        for (int i = 0; i < N; i++) {
            int j = i % Math.max(1, n);
            lx[i] = dx[j];
            ly[i] = dy[j];
            lr[i] = i < n ? dr * (dscale != null ? dscale[j] : 1f) : 0f;
            lc[i] = dcol[j];
        }
        leaving = true;
        leaveT = 0f;
    }

    void snap() {
        enterT = 99f;
        leaving = false;
    }

    boolean leaving() {
        return leaving;
    }

    boolean leaveDone() {
        return leaving && leaveT >= ENTER_S + STAGGER_S;
    }

    void cancelLeave() {
        leaving = false;
    }

    void sortByX() {
        for (int i = 0; i < N; i++) xOrder[i] = i;
        for (int i = 1; i < N; i++) {
            int v = xOrder[i];
            int j = i - 1;
            while (j >= 0 && x[xOrder[j]] > x[v]) {
                xOrder[j + 1] = xOrder[j];
                j--;
            }
            xOrder[j + 1] = v;
        }
        for (int k = 0; k < N; k++) stag[xOrder[k]] = (float) k / N;
    }

    // ------------------------------------------------------------ Simulation
    void step(float dt) {
        t += dt;
        float auto = 0.38f * speed;
        if (!dragging) {
            float a = Math.min(1f, dt * 1.4f);
            velYaw += (auto - velYaw) * a;
            velPitch -= velPitch * a;
            rotate(velYaw * dt, velPitch * dt);
        }
        orthoT += dt;
        if (orthoT > 2f) {
            orthoT = 0f;
            orthonormalize();
        }
        if (mode == FORMEN) {
            shapeT += dt * Math.max(0.5f, speed);
            if (shapeT >= HOLD_S + MORPH_S + STAGGER_S) {
                shapeA = shapeB;
                int nb = rnd.nextInt(K - 1);
                shapeB = nb >= shapeA ? nb + 1 : nb;
                shapeT = 0f;
            }
            if (shapeA == WAVE || shapeB == WAVE) updateWave();
        }
        project();
        enterT += dt;
        if (leaving) leaveT += dt;
        for (int i = 0; i < N; i++) {
            float px = gx[i], py = gy[i], pr = gr[i];
            int pc = gc[i];
            float d = STAGGER_S * i / N;
            if (enterT < ENTER_S + STAGGER_S) {
                float e = ease((enterT - d) / ENTER_S);
                px = fx[i] + (px - fx[i]) * e;
                py = fy[i] + (py - fy[i]) * e;
                pr = fr[i] + (pr - fr[i]) * e;
                pc = Colors.lerp(fc[i], pc, e);
            }
            if (leaving) {
                float e = ease((leaveT - d) / ENTER_S);
                px += (lx[i] - px) * e;
                py += (ly[i] - py) * e;
                pr += (lr[i] - pr) * e;
                pc = Colors.lerp(pc, lc[i], e);
            }
            x[i] = px;
            y[i] = py;
            r[i] = pr;
            col[i] = pc;
        }
        for (int i = 1; i < N; i++) {           // hinten zuerst (fast sortiert)
            int v = order[i];
            int j = i - 1;
            while (j >= 0 && gz[order[j]] > gz[v]) {
                order[j + 1] = order[j];
                j--;
            }
            order[j + 1] = v;
        }
    }

    private void updateWave() {
        float tt = t * speed;
        for (int i = 0; i < N; i++) {
            float wx = wave[i * 3], wz = wave[i * 3 + 2];
            float d = (float) Math.sqrt(wx * wx + wz * wz);
            shp[WAVE][i * 3 + 1] = 0.2f * (float) Math.sin(d * 7f - tt * 2.2f) * (1.1f - 0.5f * d);
        }
    }

    private void project() {
        float cx = W / 2f, cy = H / 2f, R = Math.min(W, H) * 0.40f;
        boolean kugel = mode == KUGEL;
        float[] A = shp[kugel ? 0 : shapeA], B = shp[kugel ? 0 : shapeB];
        float sizeA = kugel ? 1f : SIZE[shapeA], sizeB = kugel ? 1f : SIZE[shapeB];
        boolean morphing = !kugel && shapeT > HOLD_S;
        float wave = (t * 0.11f * speed) % 1f * 2.8f - 1.4f;
        float breathe = 1f + 0.015f * (float) Math.sin(t * 1.1f);
        for (int i = 0; i < N; i++) {
            float ox = A[i * 3], oy = A[i * 3 + 1], oz = A[i * 3 + 2], size = sizeA;
            if (morphing) {
                float e = ease((shapeT - HOLD_S - STAGGER_S * i / N) / MORPH_S);
                if (e > 0f) {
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
            float d = Math.max(0f, Math.min(1f, (pz + 1f) * 0.5f));
            gx[i] = cx + R * px * p;
            gy[i] = cy - R * py * p;
            gz[i] = pz;
            float base = R * 0.026f * size;
            if (kugel) {
                float dw = (shp[0][i * 3 + 1] - wave) * 7f;
                float bump = (float) Math.exp(-dw * dw);
                gr[i] = base * (0.45f + 0.8f * d) * p * (1f + 0.55f * bump);
                gc[i] = Colors.shade(palette[band[i] % palette.length], Math.min(1.15f, 0.16f + 0.84f * d + 0.35f * bump));
            } else {
                float q = ((float) i / N + t * 0.04f * speed) % 1f;
                float sp = ((float) i / N - (t * 0.22f * speed) % 1f + 1.5f) % 1f - 0.5f;
                float sparkle = (float) Math.exp(-sp * sp * 220f);
                gr[i] = base * (0.45f + 0.8f * d) * p * (1f + 0.6f * sparkle);
                gc[i] = Colors.shade(gradient(q), Math.min(1.25f, 0.22f + 0.85f * d + 0.35f * sparkle));
            }
        }
    }

    private int gradient(float q) {
        int n = bright.length;
        if (n == 1) return bright[0];
        float f = q * n;
        int a = (int) f % n;
        float u = f - (int) f;
        u = u * u * (3f - 2f * u);
        return Colors.lerp(bright[a], bright[(a + 1) % n], u);
    }

    private static float ease(float u) {
        if (u <= 0f) return 0f;
        if (u >= 1f) return 1f;
        return u < 0.5f ? 4f * u * u * u : 1f - (float) Math.pow(-2f * u + 2f, 3) / 2f;
    }

    // ------------------------------------------------------------ Zeichnen
    void draw(Canvas c, float dim) {
        for (int k = 0; k < N; k++) {
            int i = order[k];
            dot(c, x[i], y[i], r[i], dim >= 1f ? col[i] : Colors.shade(col[i], dim));
        }
    }

    void drawMorph(Canvas c, float m, float[] ax, float[] ay, float[] ar, int[] acol) {
        for (int k = 0; k < N; k++) {
            int i = order[k];
            float u = (m - 0.3f * stag[i]) / 0.7f;
            float e = ease(u);
            float cu = u <= 0f ? 0f : (u >= 1f ? 1f : u * u * (3f - 2f * u));
            dot(c, ax[i] + (x[i] - ax[i]) * e, ay[i] + (y[i] - ay[i]) * e, ar[i] + (r[i] - ar[i]) * e,
                    Colors.lerp(acol[i], col[i], cu));
        }
    }

    private void dot(Canvas c, float px, float py, float rad, int color) {
        if (rad < 0.35f) return;
        paint.setColor(color);
        float s = rad / R0;
        c.save();
        c.translate(px, py);
        c.scale(s, s);
        c.drawCircle(0, 0, R0, paint);
        c.restore();
    }
}
