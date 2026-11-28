package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;

/**
 * Kleine Wetter-Symbole aus Grundformen (Sonne, Mond, Wolke, Regen, Schnee, Gewitter, Nebel) für die Wetter-Seite
 * und die Kopfzeile der PC-Seite. Wolke, Blitz und Mondsichel sind einmal als Pfad in Grundgröße 24 angelegt und
 * werden nur verkleinert gezeichnet (Hardware-Canvas rastert Pfade in ihrer Grundgröße).
 */
final class WeatherIcons {
    static final int CLEAR = 0, PARTLY = 1, CLOUD = 2, FOG = 3, DRIZZLE = 4, RAIN = 5, SNOW = 6, STORM = 7, SHOWER = 8;

    private static final float BASE = 24f;
    private static final int SUN = 0xFFFFC93C, MOON = 0xFFEAE6D3, RAIN_C = 0xFF72C3FF, BOLT = 0xFFFFD54A;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path cloud = new Path(), bolt = new Path(), crescent = new Path();

    WeatherIcons() {
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
        // Wolke: drei Kreise + flacher Sockel (Füllregel WINDING = Vereinigung)
        cloud.addCircle(-9f, 3f, 8.5f, Path.Direction.CW);
        cloud.addCircle(1f, -3.5f, 11f, Path.Direction.CW);
        cloud.addCircle(11f, 3.5f, 7.5f, Path.Direction.CW);
        cloud.addRoundRect(new RectF(-17.5f, 2f, 18.5f, 11.5f), 5f, 5f, Path.Direction.CW);
        // Blitz
        bolt.moveTo(2f, -12f);
        bolt.lineTo(-7f, 2f);
        bolt.lineTo(-0.5f, 2f);
        bolt.lineTo(-4f, 13f);
        bolt.lineTo(7f, -2.5f);
        bolt.lineTo(0.5f, -2.5f);
        bolt.close();
        // Mondsichel (zunehmend, rechts beleuchtet)
        moonPath(crescent, 0.17f, 12f);
    }

    /** WMO-Wettercode -> Symbolart. */
    static int kind(int code) {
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

    /**
     * Beleuchteter Teil des Mondes als Pfad (Mittelpunkt 0/0).
     *
     * @param phase 0 = Neumond, 0,25 = erstes Viertel, 0,5 = Vollmond, 0,75 = letztes Viertel
     */
    static void moonPath(Path p, float phase, float r) {
        p.reset();
        float ph = phase - (float) Math.floor(phase);
        boolean waxing = ph < 0.5f;
        float c = (float) Math.cos(2 * Math.PI * ph);
        float rx = Math.max(0.01f, r * Math.abs(c));
        RectF outer = new RectF(-r, -r, r, r), term = new RectF(-rx, -r, rx, r);
        p.moveTo(0f, -r);
        p.arcTo(outer, -90f, waxing ? 180f : -180f, false);          // Rand der beleuchteten Seite
        p.arcTo(term, 90f, (waxing ? -1f : 1f) * (c > 0 ? 180f : -180f), false);   // Schattengrenze zurück
        p.close();
    }

    /** Symbol für {@code code} mittig bei cx/cy; {@code s} ≈ halbe Breite. */
    void draw(Canvas c, float cx, float cy, float s, int code, boolean day, float alpha) {
        int k = kind(code);
        switch (k) {
            case CLEAR:
                if (day) sun(c, cx, cy, s, alpha);
                else moon(c, cx, cy, s, alpha);
                break;
            case PARTLY:
                if (day) sun(c, cx - s * 0.32f, cy - s * 0.3f, s * 0.68f, alpha);
                else moon(c, cx - s * 0.3f, cy - s * 0.3f, s * 0.68f, alpha);
                cloud(c, cx + s * 0.12f, cy + s * 0.18f, s * 0.78f, 0xFFF4F6F9, alpha);
                break;
            case FOG:
                line.setColor(Colors.alpha(0xFFD6DCE3, alpha));
                line.setStrokeWidth(Math.max(1.5f, s * 0.16f));
                for (int i = 0; i < 3; i++) {
                    float y = cy - s * 0.42f + i * s * 0.42f, off = (i % 2 == 0 ? -1f : 1f) * s * 0.12f;
                    c.drawLine(cx - s * 0.8f + off, y, cx + s * 0.8f + off, y, line);
                }
                break;
            case DRIZZLE:
            case RAIN:
            case SHOWER:
                if (k == SHOWER) {
                    if (day) sun(c, cx - s * 0.38f, cy - s * 0.42f, s * 0.6f, alpha);
                    else moon(c, cx - s * 0.36f, cy - s * 0.42f, s * 0.6f, alpha);
                }
                cloud(c, cx + (k == SHOWER ? s * 0.1f : 0f), cy - s * 0.22f, s * 0.86f, 0xFFD3DAE2, alpha);
                line.setColor(Colors.alpha(RAIN_C, alpha));
                if (k == DRIZZLE) {
                    fill.setColor(Colors.alpha(RAIN_C, alpha));
                    for (int i = 0; i < 3; i++) c.drawCircle(cx - s * 0.4f + i * s * 0.4f, cy + s * 0.62f, s * 0.08f + 0.6f, fill);
                } else {
                    line.setStrokeWidth(Math.max(1.4f, s * 0.11f));
                    for (int i = 0; i < 3; i++) {
                        float x = cx - s * 0.36f + i * s * 0.38f;
                        c.drawLine(x, cy + s * 0.42f, x - s * 0.14f, cy + s * 0.82f, line);
                    }
                }
                break;
            case SNOW:
                cloud(c, cx, cy - s * 0.22f, s * 0.86f, 0xFFE4E9EF, alpha);
                fill.setColor(Colors.alpha(0xFFFFFFFF, alpha));
                for (int i = 0; i < 3; i++) {
                    c.drawCircle(cx - s * 0.4f + i * s * 0.4f, cy + s * (i == 1 ? 0.72f : 0.56f), s * 0.1f + 0.7f, fill);
                }
                break;
            case STORM:
                cloud(c, cx, cy - s * 0.25f, s * 0.86f, 0xFFA4ADB8, alpha);
                fill.setColor(Colors.alpha(BOLT, alpha));
                c.save();
                c.translate(cx + s * 0.05f, cy + s * 0.48f);
                float k2 = s * 0.5f / BASE;
                c.scale(k2, k2);
                c.drawPath(bolt, fill);
                c.restore();
                break;
            default:
                cloud(c, cx, cy, s, 0xFFE9EDF2, alpha);
                break;
        }
    }

    void sun(Canvas c, float cx, float cy, float s, float alpha) {
        fill.setColor(Colors.alpha(SUN, alpha));
        c.drawCircle(cx, cy, s * 0.4f, fill);
        line.setColor(Colors.alpha(SUN, alpha));
        line.setStrokeWidth(Math.max(1.3f, s * 0.11f));
        for (int i = 0; i < 8; i++) {
            double a = i * Math.PI / 4;
            float co = (float) Math.cos(a), si = (float) Math.sin(a);
            c.drawLine(cx + co * s * 0.6f, cy + si * s * 0.6f, cx + co * s * 0.86f, cy + si * s * 0.86f, line);
        }
    }

    void moon(Canvas c, float cx, float cy, float s, float alpha) {
        fill.setColor(Colors.alpha(MOON, alpha));
        c.save();
        c.translate(cx, cy);
        float k = s * 0.75f / 12f;
        c.scale(k, k);
        c.rotate(-25f);
        c.drawPath(crescent, fill);
        c.restore();
    }

    void cloud(Canvas c, float cx, float cy, float s, int col, float alpha) {
        fill.setColor(Colors.alpha(col, alpha));
        c.save();
        c.translate(cx, cy);
        float k = s / 18f;
        c.scale(k, k);
        c.drawPath(cloud, fill);
        c.restore();
    }
}
