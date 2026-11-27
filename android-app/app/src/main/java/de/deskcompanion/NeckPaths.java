package de.deskcompanion;

import android.graphics.Path;

/**
 * Vorberechnete "Slime"-Hälse (Metaball-Verbindungen) zwischen zwei gleich
 * großen Kreisen mit Radius {@code r} im Abstand {@code d}.
 *
 * Konstruktion nach dem bekannten Metaball-Verfahren (zwei konkave Bézierkanten,
 * die die Kreise tangential verlassen): Die "Spannweite" v (0..1) bestimmt, wo
 * die Kanten die Kreise verlassen – v→0 ergibt einen dünnen Faden, v≈0,5 einen
 * zähflüssigen Hals, v=1 eine gerade Kapsel. Lokales Koordinatensystem:
 * Kreis A bei (0,0), Kreis B bei (d,0); gezeichnet wird mit translate/rotate.
 *
 * Die Pfade sind unveränderlich und werden einmal pro Rastergröße gebaut. Unter
 * Android 4.0 cached der Hardware-Renderer jeden Pfad als Textur – so kostet ein
 * Hals pro Frame nur ein texturiertes Rechteck statt einer Software-Rasterung.
 */
final class NeckPaths {
    private final Path[] levels;

    NeckPaths(float r, float d, int count) {
        this(r, d, count, 1f);
    }

    /** @param vmax größte Spannweite (Stufe 1,0 von {@link #get} entspricht vmax). */
    NeckPaths(float r, float d, int count, float vmax) {
        levels = new Path[count];
        for (int k = 0; k < count; k++) {
            levels[k] = build(r, d, (k + 1f) / count * vmax);
        }
    }

    /**
     * Größte Spannweite eines diagonalen Halses, bei der er zu den beiden anderen
     * Punkten seiner 2x2-Zelle noch mindestens {@code keep} (Anteil) des normalen
     * Punktabstands hält. Rechnet in Rastereinheiten (Abstand 1, Radius rr).
     */
    static float diagonalLimit(float rr, float keep) {
        double d = Math.sqrt(2.0), target = keep * (1.0 - 2.0 * rr);
        double lo = 0.25, hi = 1.0;
        for (int it = 0; it < 24; it++) {
            double mid = (lo + hi) / 2;
            if (diagonalGap(rr, d, mid) >= target) lo = mid;
            else hi = mid;
        }
        return (float) lo;
    }

    /** Kleinster Abstand der Halskante zum Nachbarpunkt (lokal bei (d/2, d/2), Radius r). */
    private static double diagonalGap(double r, double d, double v) {
        double a = v * Math.PI / 2.0, ca = Math.cos(a), sa = Math.sin(a);
        double h = r * Math.min(v * 2.4, Math.max(0.0, (d - 2.0 * r * ca) / (2.0 * r)));
        if (ca > 1e-3) h = Math.min(h, 1.17 * r * sa / ca);
        double p0x = r * ca, p0y = r * sa, p3x = d - r * ca;
        double c1x = p0x + h * sa, c1y = p0y - h * ca, c2x = p3x - h * sa;
        double cx = d / 2, cy = d / 2, min = Double.MAX_VALUE;
        for (int i = 0; i <= 64; i++) {
            double t = i / 64.0, u = 1 - t;
            double x = u * u * u * p0x + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * p3x;
            double y = u * u * u * p0y + 3 * u * u * t * c1y + 3 * u * t * t * c1y + t * t * t * p0y;
            min = Math.min(min, Math.hypot(x - cx, y - cy) - r);
        }
        return min;
    }

    /** Pfad zur Spannweite v (quantisiert) oder null, wenn unsichtbar. */
    Path get(float v) {
        if (v <= 0.012f) return null;
        int k = Math.round(v * levels.length) - 1;
        if (k < 0) k = 0;
        if (k >= levels.length) k = levels.length - 1;
        return levels[k];
    }

    static Path build(float r, float d, float v) {
        double a = v * Math.PI / 2.0;
        double ca = Math.cos(a), sa = Math.sin(a);
        double handle = r * Math.min(v * 2.4, Math.max(0.0, (d - 2.0 * r * ca) / (2.0 * r)));
        if (ca > 1e-3) {
            // Bei dünnen Hälsen dürfen sich die beiden Kanten nie kreuzen
            handle = Math.min(handle, 1.17 * r * sa / ca);
        }
        float p1x = (float) (r * ca), py = (float) (r * sa), p3x = (float) (d - r * ca);
        float hx = (float) (handle * sa), hy = (float) (handle * ca);
        Path p = new Path();
        p.moveTo(p1x, py);
        p.cubicTo(p1x + hx, py - hy, p3x - hx, py - hy, p3x, py);
        p.lineTo(p3x, -py);
        p.cubicTo(p3x - hx, -py + hy, p1x + hx, -py + hy, p1x, -py);
        p.close();
        return p;
    }
}
