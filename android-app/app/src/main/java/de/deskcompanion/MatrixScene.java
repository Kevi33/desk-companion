package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;

import java.util.Random;

/**
 * Idle-Modus: animierte Punktmatrix mit "Slime"-Brücken (Metaball-Hälsen).
 *
 * <ul>
 * <li>Gleichmäßiges Raster (Standard 14 × 8, hochkant 8 × 14) auf reinem Schwarz.</li>
 * <li>Nur ausgewählte, <b>gleichfarbige</b> Nachbarn (waagrecht, senkrecht, optional
 * diagonal) verbinden sich: ein Hals wächst zähflüssig, hält, atmet leicht, zieht
 * sich zusammen und reißt ab – an anderer Stelle entsteht ein neuer.</li>
 * <li>Ketten bleiben Linien: höchstens zwei Verbindungen pro Punkt (keine Zweige),
 * keine Ringe, keine spitzen 45°-Knicke. Waagrechte/senkrechte Hälse dürfen bis zur
 * vollen Kapsel wachsen, diagonale nur so weit, dass sie zu fremden Punkten den
 * normalen Abstand halten – nichts berührt etwas, mit dem es nicht verbunden ist.</li>
 * <li>Isolierte Punkte "atmen" minimal und wechseln ab und zu per Pop ihre Farbe
 * (bevorzugt zur Farbe eines Nachbarn) – so wachsen mit der Zeit Ketten und Schlangen.</li>
 * <li>Palettenwechsel laufen als Welle von links nach rechts über das Raster.</li>
 * </ul>
 * Gleicher Algorithmus wie die Live-Vorschau im Web-Konfigurator.
 */
final class MatrixScene {
    static final int E = 0, S = 1, SE = 2, SW = 3;
    private static final float[] ANGLE = {0f, 90f, 45f, 135f};
    private static final int[] DC = {1, 0, -1, 0, 1, -1, 1, -1};
    private static final int[] DR = {0, 1, 0, -1, 1, 1, -1, -1};
    private static final int NECK_LEVELS = 48;
    /** Diagonale Hälse halten mindestens 95 % des normalen Punktabstands zu allen anderen Punkten. */
    private static final float DIAG_KEEP = 0.95f;
    private static final byte GROW = 0, HOLD = 1, SHRINK = 2;

    private final Random rnd = new Random();
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    // Raster
    private float viewW = 854, viewH = 480;
    private int cols, rows, n;
    /** Konfiguriertes Raster (Querformat); hochkant wird es gedreht (14 × 8 -> 8 × 14). */
    private int cfgCols = 14, cfgRows = 8;
    private float pitch, radius, dotSize = 0.4f;
    float[] x, y;
    private int[] ci, deg;
    private float[] phase, rank;
    /** Punktindizes nach x (dann y) sortiert – für die Zuordnung zu den Morph-Ankern. */
    int[] order;
    // Farbwechsel ("Pop")
    private boolean[] pop;
    private float[] popT, popDur;
    private int[] popFrom;
    // aktuelle Darstellung
    int[] cur;
    private float[] scale;
    // Brücken
    private int bCount;
    private int[] bA, bB;
    private byte[] bDir, bPhase;
    private float[] bT, bDur, bHold, bV, bFrom, bWob;
    private boolean[] has;
    /** Partner jedes Punkts (max. 2: Ketten ohne Zweige), -1 = frei. */
    private int[] link0, link1;
    private NeckPaths ortho, diag;
    private float diagMax = 0.55f;

    // Parameter
    private int[] palette = {0xFFD95B26, 0xFFA8D5F2, 0xFF4A6B82, 0xFF2C353D};
    private int[] weights = {3, 4, 4, 2};
    private float speed = 1f, density = 0.45f;
    private boolean diagonal = true;
    private float t, spawnT, driftT = 1f;

    MatrixScene() {
        build(14, 8);
    }

    // ------------------------------------------------------------ Aufbau
    void setSize(float w, float h) {
        if (w == viewW && h == viewH) return;
        viewW = w;
        viewH = h;
        int c = gridCols(), r = gridRows();
        if (c != cols || r != rows) build(c, r);
        else layout();
    }

    private boolean swapped() {
        return (viewW >= viewH) != (cfgCols >= cfgRows);
    }

    private int gridCols() {
        return swapped() ? cfgRows : cfgCols;
    }

    private int gridRows() {
        return swapped() ? cfgCols : cfgRows;
    }

    void configure(Config c) {
        speed = c.speed;
        density = c.density;
        diagonal = c.diagonal;
        if (c.cols != cfgCols || c.rows != cfgRows) {
            cfgCols = c.cols;
            cfgRows = c.rows;
            dotSize = c.dotSize;
            setPaletteRaw(c.dots, c.weights);
            build(gridCols(), gridRows());
            return;
        }
        if (Math.abs(c.dotSize - dotSize) > 1e-4) {
            dotSize = c.dotSize;
            releaseAll(0.01f);
            bCount = 0;
            clearBridgeState();
            layout();
        }
        if (!sameColors(c.dots, c.weights)) setPalette(c.dots, c.weights);
    }

    private boolean sameColors(int[] dots, int[] w) {
        if (dots.length != palette.length) return false;
        for (int i = 0; i < dots.length; i++) if (dots[i] != palette[i] || w[i] != weights[i]) return false;
        return true;
    }

    private void setPaletteRaw(int[] dots, int[] w) {
        palette = dots.clone();
        weights = w.clone();
    }

    /** Neue Palette: Farben laufen als Welle von links nach rechts um. */
    void setPalette(int[] dots, int[] w) {
        int[] old = cur != null ? cur.clone() : null;
        setPaletteRaw(dots, w);
        if (old == null) return;
        for (int i = 0; i < n; i++) {
            int nc = ci[i] < palette.length ? ci[i] : pick();
            pop[i] = true;
            popFrom[i] = old[i];
            popT[i] = -(x[i] / Math.max(1f, viewW)) * 0.7f;
            popDur[i] = 0.7f;
            ci[i] = nc;
        }
        releaseAll(0.25f);
    }

    private void build(int c, int r) {
        cols = c;
        rows = r;
        n = c * r;
        x = new float[n];
        y = new float[n];
        ci = new int[n];
        deg = new int[n];
        phase = new float[n];
        rank = new float[n];
        order = new int[n];
        pop = new boolean[n];
        popT = new float[n];
        popDur = new float[n];
        popFrom = new int[n];
        cur = new int[n];
        scale = new float[n];
        int maxB = n * 2;
        bA = new int[maxB];
        bB = new int[maxB];
        bDir = new byte[maxB];
        bPhase = new byte[maxB];
        bT = new float[maxB];
        bDur = new float[maxB];
        bHold = new float[maxB];
        bV = new float[maxB];
        bFrom = new float[maxB];
        bWob = new float[maxB];
        has = new boolean[n * 4];
        link0 = new int[n];
        link1 = new int[n];
        for (int i = 0; i < n; i++) link0[i] = link1[i] = -1;
        bCount = 0;
        for (int i = 0; i < n; i++) {
            ci[i] = pick();
            phase[i] = rnd.nextFloat() * 6.2832f;
            scale[i] = 1f;
            cur[i] = palette[ci[i]];
        }
        layout();
    }

    private void clearBridgeState() {
        for (int i = 0; i < n; i++) {
            deg[i] = 0;
            link0[i] = link1[i] = -1;
        }
        for (int i = 0; i < has.length; i++) has[i] = false;
    }

    private void layout() {
        float m = Math.min(viewW, viewH) * 0.035f;
        pitch = Math.min((viewW - 2 * m) / cols, (viewH - 2 * m) / rows);
        radius = pitch * dotSize;
        float ox = (viewW - pitch * cols) / 2f, oy = (viewH - pitch * rows) / 2f;
        for (int i = 0; i < n; i++) {
            x[i] = ox + (i % cols + 0.5f) * pitch;
            y[i] = oy + (i / cols + 0.5f) * pitch;
            // Rang für die Morph-Staffelung: links nach rechts, leicht diagonal
            rank[i] = ((i % cols) + 0.35f * (i / cols)) / (cols + 0.35f * rows);
        }
        // Spaltenweise Reihenfolge (x, dann y)
        int k = 0;
        for (int c = 0; c < cols; c++) {
            for (int r = 0; r < rows; r++) order[k++] = r * cols + c;
        }
        ortho = new NeckPaths(radius, pitch, NECK_LEVELS);
        diagMax = NeckPaths.diagonalLimit(dotSize, DIAG_KEEP);
        diag = new NeckPaths(radius, pitch * 1.41421356f, NECK_LEVELS, diagMax);
    }

    int count() {
        return n;
    }

    float radius() {
        return radius;
    }

    /** Aktuelle Skalierung je Punkt (für Übergänge in andere Idle-Animationen). */
    float[] scales() {
        return scale;
    }

    private int pick() {
        int sum = 0;
        for (int w : weights) sum += w;
        if (sum <= 0) return rnd.nextInt(palette.length);
        int r = rnd.nextInt(sum);
        for (int i = 0; i < weights.length; i++) {
            r -= weights[i];
            if (r < 0) return i;
        }
        return 0;
    }

    private int idx(int c, int r) {
        return (c < 0 || r < 0 || c >= cols || r >= rows) ? -1 : r * cols + c;
    }

    // ----------------------------------------------------------- Brücken
    private static int dirCode(int dc, int dr) {
        if (dr == 0) return E;
        if (dc == 0) return S;
        return dc > 0 ? SE : SW;
    }

    private boolean trySpawn() {
        for (int attempt = 0; attempt < 12; attempt++) {
            int a = -1;
            if (rnd.nextFloat() < 0.7f) {   // bevorzugt Kettenenden verlängern: wächst wie ein Virus
                for (int k = 0; k < 10; k++) {
                    int i = rnd.nextInt(n);
                    if (deg[i] == 1 && !pop[i]) {
                        a = i;
                        break;
                    }
                }
            }
            if (a < 0) a = rnd.nextInt(n);
            if (deg[a] >= 2 || pop[a]) continue;
            int k = rnd.nextInt(diagonal ? 8 : 4);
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
            int dir = dirCode(dc, dr);
            if (has[first * 4 + dir]) continue;
            int fc = first % cols, fr = first / cols;
            if (dir == SE) {
                int other = idx(fc + 1, fr);
                if (other >= 0 && has[other * 4 + SW]) continue;
            } else if (dir == SW) {
                int other = idx(fc - 1, fr);
                if (other >= 0 && has[other * 4 + SE]) continue;
            }
            if (!shapeOk(first, second)) continue;
            add(first, second, dir);
            return true;
        }
        return false;
    }

    /**
     * Formregeln für Ketten: keine Ringe und keine spitzen Knicke (45°). Zusammen mit
     * Grad <= 2 (keine Zweige) bleibt jede Kette eine Linie, und kein Hals kommt einem
     * Punkt oder Hals, mit dem er nicht direkt verbunden ist, näher als der normale Abstand.
     */
    private boolean shapeOk(int a, int b) {
        return !inChain(a, b) && bendOk(a, b) && bendOk(b, a);
    }

    /** Winkel zwischen vorhandener und neuer Verbindung am Punkt {@code at} mindestens 90°. */
    private boolean bendOk(int at, int to) {
        int p = link0[at] >= 0 ? link0[at] : link1[at];
        if (p < 0) return true;
        int ac = at % cols, ar = at / cols;
        int v1c = p % cols - ac, v1r = p / cols - ar;
        int v2c = to % cols - ac, v2r = to / cols - ar;
        return v1c * v2c + v1r * v2r <= 0;
    }

    /** Liegt {@code target} schon in der Kette von {@code start}? (dann gäbe es einen Ring) */
    private boolean inChain(int start, int target) {
        for (int side = 0; side < 2; side++) {
            int prev = start, curr = side == 0 ? link0[start] : link1[start];
            for (int guard = 0; curr >= 0 && guard < n; guard++) {
                if (curr == target) return true;
                int next = link0[curr] == prev ? link1[curr] : link0[curr];
                prev = curr;
                curr = next;
            }
        }
        return false;
    }

    private void add(int a, int b, int dir) {
        if (bCount >= bA.length) return;
        int i = bCount++;
        bA[i] = a;
        bB[i] = b;
        bDir[i] = (byte) dir;
        bPhase[i] = GROW;
        bT[i] = 0f;
        bDur[i] = (1.2f + rnd.nextFloat()) / speed;
        bHold[i] = (2.5f + rnd.nextFloat() * 5f) / speed;
        bV[i] = 0f;
        bWob[i] = rnd.nextFloat() * 6.2832f;
        has[a * 4 + dir] = true;
        deg[a]++;
        deg[b]++;
        if (link0[a] < 0) link0[a] = b; else link1[a] = b;
        if (link0[b] < 0) link0[b] = a; else link1[b] = a;
    }

    private void release(int i, float dur) {
        if (bPhase[i] == SHRINK) return;
        bPhase[i] = SHRINK;
        bT[i] = 0f;
        bDur[i] = Math.max(0.01f, dur);
        bFrom[i] = bV[i];
    }

    void releaseAll(float dur) {
        for (int i = 0; i < bCount; i++) release(i, dur);
    }

    private void remove(int i) {
        has[bA[i] * 4 + bDir[i]] = false;
        deg[bA[i]]--;
        deg[bB[i]]--;
        unlink(bA[i], bB[i]);
        unlink(bB[i], bA[i]);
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

    private void unlink(int a, int b) {
        if (link0[a] == b) link0[a] = -1;
        else if (link1[a] == b) link1[a] = -1;
    }

    // ------------------------------------------------------------ Simulation
    /** @param simulate false während des Morphs: keine neuen Brücken/Farbwechsel. */
    void step(float dt, boolean simulate) {
        t += dt;
        if (simulate) {
            int target = Math.round(density * n * 0.45f);
            spawnT -= dt;
            if (spawnT <= 0f) {
                spawnT = (0.12f + rnd.nextFloat() * 0.45f) / speed;
                if (bCount < target) {
                    trySpawn();
                } else if (bCount > target + 2) {
                    for (int i = 0; i < bCount; i++) {
                        if (bPhase[i] == HOLD) {
                            release(i, (0.9f + rnd.nextFloat() * 0.7f) / speed);
                            break;
                        }
                    }
                }
            }
            driftT -= dt;
            if (driftT <= 0f) {
                driftT = (1.2f + rnd.nextFloat() * 1.8f) / speed;
                drift();
            }
        }
        for (int i = 0; i < bCount; i++) {
            bT[i] += dt;
            float u = Math.min(1f, bT[i] / bDur[i]);
            if (bPhase[i] == GROW) {
                bV[i] = easeInOut(u);
                if (u >= 1f) {
                    bPhase[i] = HOLD;
                    bT[i] = 0f;
                }
            } else if (bPhase[i] == HOLD) {
                bV[i] = 0.93f + 0.07f * (float) Math.cos(t * 1.6f * speed + bWob[i]);
                if (bT[i] >= bHold[i]) release(i, (0.9f + rnd.nextFloat() * 0.7f) / speed);
            } else {
                // zäh dünner werden, dann abreißen
                bV[i] = bFrom[i] * (1f - u * u);
                if (bV[i] < 0.1f && u > 0.5f) bV[i] = 0f;
            }
        }
        for (int i = bCount - 1; i >= 0; i--) {
            if (bPhase[i] == SHRINK && (bT[i] >= bDur[i] || bV[i] <= 0f)) remove(i);
        }
        for (int i = 0; i < n; i++) {
            if (pop[i]) {
                popT[i] += dt;
                if (popT[i] >= popDur[i]) pop[i] = false;
            }
        }
        // Darstellung: Farbe + Skalierung je Punkt
        float breathe = 6.2832f / 4.5f * speed;
        for (int i = 0; i < n; i++) {
            int col = palette[ci[i] % palette.length];
            float s = 1f;
            if (pop[i]) {
                if (popT[i] < 0f) {
                    col = popFrom[i];
                } else {
                    float u = popT[i] / popDur[i];
                    s = Math.abs((float) Math.cos(u * Math.PI));
                    s = s * s * (3f - 2f * s);
                    if (u < 0.5f) col = popFrom[i];
                }
            } else if (deg[i] == 0) {
                s = 1f - 0.05f * (0.5f + 0.5f * (float) Math.sin(t * breathe + phase[i]));
            }
            cur[i] = col;
            scale[i] = s;
        }
    }

    private void drift() {
        for (int attempt = 0; attempt < 8; attempt++) {
            int i = rnd.nextInt(n);
            if (deg[i] != 0 || pop[i]) continue;
            int c = i % cols, r = i / cols;
            int nb = -1, seen = 0;
            for (int k = 0; k < 4; k++) {
                int j = idx(c + DC[k], r + DR[k]);
                if (j >= 0 && ci[j] != ci[i] && rnd.nextInt(++seen) == 0) nb = j;
            }
            int nc = nb >= 0 && rnd.nextFloat() < 0.55f ? ci[nb] : pick();
            if (nc == ci[i]) return;
            pop[i] = true;
            popFrom[i] = palette[ci[i] % palette.length];
            popT[i] = 0f;
            popDur[i] = 0.8f / Math.min(2f, speed);
            ci[i] = nc;
            return;
        }
    }

    // --------------------------------------------------------------- Zeichnen
    /** Vollständige Matrix. {@code bridgeK} skaliert die Halsstärke (Morph), {@code alpha} dunkelt alles ab. */
    void draw(Canvas c, float bridgeK, float alpha) {
        if (bridgeK > 0.01f) {
            for (int i = 0; i < bCount; i++) {
                float v = Math.min(1f, bV[i]) * bridgeK;
                Path p = (bDir[i] >= SE ? diag : ortho).get(v);   // diag ist auf diagMax skaliert
                if (p == null) continue;
                int a = bA[i];
                paint.setColor(alpha >= 1f ? cur[a] : Colors.shade(cur[a], alpha));
                c.save();
                c.translate(x[a], y[a]);
                c.rotate(ANGLE[bDir[i]]);
                c.drawPath(p, paint);
                c.restore();
            }
        }
        // Abdunkeln statt Transparenz: auf reinem Schwarz optisch gleich, aber deckend –
        // so addieren sich überlappende Hälse und Punkte nicht zu helleren Säumen.
        for (int i = 0; i < n; i++) dot(c, x[i], y[i], radius * scale[i], alpha >= 1f ? cur[i] : Colors.shade(cur[i], alpha));
    }

    /**
     * Morph zwischen Aktiv-Ansicht (Anker-Punkte der Ringe/Balken) und Raster.
     * m = 0: alle Punkte an ihren Ankern, m = 1: alle im Raster.
     */
    void drawMorph(Canvas c, float m, float[] ax, float[] ay, float[] ar, int[] acol) {
        float bridgeK = m > 0.8f ? (m - 0.8f) / 0.2f : 0f;
        if (bridgeK > 0f) {
            for (int i = 0; i < bCount; i++) {
                Path p = (bDir[i] >= SE ? diag : ortho).get(Math.min(1f, bV[i]) * bridgeK);
                if (p == null) continue;
                int a = bA[i];
                paint.setColor(cur[a]);
                c.save();
                c.translate(x[a], y[a]);
                c.rotate(ANGLE[bDir[i]]);
                c.drawPath(p, paint);
                c.restore();
            }
        }
        for (int i = 0; i < n; i++) {
            float u = (m - 0.3f * rank[i]) / 0.7f;
            u = u < 0f ? 0f : (u > 1f ? 1f : u);
            float e = easeInOut(u);
            float px = ax[i] + (x[i] - ax[i]) * e;
            float py = ay[i] + (y[i] - ay[i]) * e;
            float r = ar[i] + (radius * scale[i] - ar[i]) * e;
            float cu = u * u * (3f - 2f * u);
            dot(c, px, py, r, Colors.lerp(acol[i], cur[i], cu));
        }
    }

    private void dot(Canvas c, float px, float py, float r, int color) {
        if (r < 0.4f || (color >>> 24) == 0) return;
        paint.setColor(color);
        if (Math.abs(r - radius) < 0.05f) {
            c.drawCircle(px, py, radius, paint);
        } else {
            // Skalieren statt neuer Radius: der HW-Renderer nutzt dieselbe Kreis-Textur
            float s = r / radius;
            c.save();
            c.translate(px, py);
            c.scale(s, s);
            c.drawCircle(0, 0, radius, paint);
            c.restore();
        }
    }

    static float easeInOut(float u) {
        return u < 0.5f ? 4f * u * u * u : 1f - (float) Math.pow(-2f * u + 2f, 3) / 2f;
    }
}
