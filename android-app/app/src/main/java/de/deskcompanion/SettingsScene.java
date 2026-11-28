package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;

import org.json.JSONObject;

/**
 * Wisch-Seite „Einstellungen“: die wichtigsten Schalter aus dem Web-UI direkt am Handy.
 * Tippen schaltet weiter (bzw. −/+ bei Zahlen); die Änderung geht als {@code type:"set"} an die Bridge,
 * die sie wie das Web-UI prüft, speichert und mit neuer Revision zurückschickt. Bis dahin zeigt die Kachel
 * den neuen Wert vorläufig an (fällt nach 4 s ohne Bestätigung zurück).
 */
final class SettingsScene {
    private static final int ENUM = 0, BOOL = 1, NUM = 2;
    private static final float M = 14f, GAP = 10f, TOP = 64f, BOTTOM = 30f;
    private static final long PENDING_MS = 4000;

    private static final class Item {
        final String label, path;
        final int kind;
        final String[] values, names;
        final float min, max, step;
        final String unit;
        String pending;          // vorläufiger Wert (bis die Bridge bestätigt)
        long pendingUntil;
        int pendingRev;

        Item(String label, String path, String[] values, String[] names) {
            this.label = label;
            this.path = path;
            this.kind = ENUM;
            this.values = values;
            this.names = names;
            min = max = step = 0f;
            unit = "";
        }

        Item(String label, String path) {
            this.label = label;
            this.path = path;
            this.kind = BOOL;
            values = new String[]{"false", "true"};
            names = new String[]{"aus", "an"};
            min = max = step = 0f;
            unit = "";
        }

        Item(String label, String path, float min, float max, float step, String unit) {
            this.label = label;
            this.path = path;
            this.kind = NUM;
            values = names = null;
            this.min = min;
            this.max = max;
            this.step = step;
            this.unit = unit;
        }
    }

    private final Item[] items = {
            new Item("Farbpalette", "palette", new String[0], new String[0]),
            new Item("Idle-Animation", "animation.idle", new String[]{"matrix", "kugel", "formen", "wechsel"},
                    new String[]{"Matrix", "Kugel", "Formen", "Wechsel"}),
            new Item("Helligkeit", "display.brightness", 0.05f, 1f, 0.05f, "%"),
            new Item("Lautstärke", "claude.volume", 0f, 100f, 10f, "%"),
            new Item("Hinweiston", "claude.alert_chime"),
            new Item("Ansicht", "idle.mode", new String[]{"auto", "active", "idle"},
                    new String[]{"Automatisch", "Immer Werte", "Immer Animation"}),
            new Item("Ausrichtung", "display.orientation", new String[]{"auto", "quer", "hoch"},
                    new String[]{"Lagesensor", "Quer", "Hochkant"}),
            new Item("Uhr", "display.clock", new String[]{"24h", "12h", "off"}, new String[]{"24 h", "12 h", "aus"}),
            new Item("Nachtmodus", "night.enabled"),
            new Item("Windows-Mitteilungen", "alerts.apps"),
    };

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textR = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textC = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private Config cfg = new Config();
    private float W = 854f, H = 480f;
    private int pressed = -1;
    private float pressT = 9f;

    SettingsScene() {
        Typeface reg = Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL);
        Typeface bold = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
        text.setTypeface(reg);
        textR.setTypeface(bold);
        textR.setTextAlign(Paint.Align.RIGHT);
        textC.setTypeface(bold);
        textC.setTextAlign(Paint.Align.CENTER);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
    }

    void setConfig(Config c) {
        cfg = c;
    }

    void setSize(float w, float h) {
        W = w;
        H = h;
    }

    // ----------------------------------------------------------- Werte
    private String configured(int i) {
        Config c = cfg;
        switch (i) {
            case 0: return c.paletteId;
            case 1: return c.idleAnim;
            case 2: return Float.toString(Math.round(c.brightness * 100f) / 100f);
            case 3: return Integer.toString(c.volume);
            case 4: return Boolean.toString(c.soundAlert);
            case 5: return c.idleMode;
            case 6: return c.orientation;
            case 7: return c.clock;
            case 8: return Boolean.toString(c.nightEnabled);
            default: return Boolean.toString(c.apps);
        }
    }

    private String shown(int i) {
        Item it = items[i];
        if (it.pending != null && SystemClock.uptimeMillis() < it.pendingUntil && cfg.rev == it.pendingRev) {
            return it.pending;
        }
        it.pending = null;
        return configured(i);
    }

    private String[] values(Item it) {
        return it == items[0] ? cfg.paletteIds : it.values;
    }

    private String label(Item it, String v) {
        if (it.kind == NUM) {
            float f = parse(v);
            return Math.round(it.max <= 1f ? f * 100f : f) + " " + it.unit;
        }
        String[] vals = values(it), names = it == items[0] ? cfg.paletteNames : it.names;
        for (int k = 0; k < vals.length; k++) if (vals[k].equals(v)) return names[k];
        return it == items[0] && "custom".equals(v) ? "Eigene Farben" : v;
    }

    // ------------------------------------------------------------ Tippen
    /** @return JSON-Teilupdate für die Bridge oder {@code null}, wenn nichts getroffen wurde. */
    String tap(float x, float y, boolean connected) {
        if (!connected || !cfg.uiKnown) return null;
        for (int i = 0; i < items.length; i++) {
            tileRect(i);
            if (!rect.contains(x, y)) continue;
            Item it = items[i];
            String cur = shown(i), next;
            if (it.kind == NUM) {
                boolean plus = land() ? x >= rect.right - 89f : x >= rect.centerX();
                float f = parse(cur) + (plus ? it.step : -it.step);
                f = Math.max(it.min, Math.min(it.max, Math.round(f / it.step) * it.step));
                next = it.max <= 1f ? Float.toString(Math.round(f * 100f) / 100f) : Integer.toString(Math.round(f));
            } else {
                String[] vals = values(it);
                if (vals.length == 0) return null;
                int k = 0;
                while (k < vals.length && !vals[k].equals(cur)) k++;
                next = vals[(k + 1) % vals.length];   // unbekannt (k == length) -> erster Wert
            }
            if (next.equals(cur)) return null;
            it.pending = next;
            it.pendingRev = cfg.rev;
            it.pendingUntil = SystemClock.uptimeMillis() + PENDING_MS;
            pressed = i;
            pressT = 0f;
            return json(it, next);
        }
        return null;
    }

    private static String json(Item it, String v) {
        try {
            Object val = it.kind == BOOL ? Boolean.valueOf(v)
                    : it.kind == NUM ? (it.max <= 1f ? (Object) Double.valueOf(v) : (Object) Integer.valueOf(v)) : v;
            String[] p = it.path.split("\\.");
            JSONObject root = new JSONObject();
            if (p.length == 1) {
                root.put(p[0], val);
            } else {
                JSONObject inner = new JSONObject();
                inner.put(p[1], val);
                root.put(p[0], inner);
            }
            return root.toString();
        } catch (Exception e) {
            return null;
        }
    }

    // ----------------------------------------------------------- Zeichnen
    private boolean land() {
        return W >= H;
    }

    private void tileRect(int i) {
        float w = W - 2 * M, h = H - TOP - BOTTOM;
        int rows = (items.length + 1) / 2;
        float tw = (w - GAP) / 2f, th = (h - GAP * (rows - 1)) / rows;
        float x = M + (i % 2) * (tw + GAP), y = TOP + (i / 2) * (th + GAP);
        rect.set(x, y, x + tw, y + th);
    }

    void draw(Canvas c, float dt, boolean connected) {
        pressT += dt;
        text.setTextSize(24f);
        text.setColor(Colors.TEXT);
        c.drawText("Einstellungen", M + 8f, 44f, text);
        Paint r = textR;
        r.setTypeface(text.getTypeface());
        r.setTextSize(14f);
        r.setColor(connected && cfg.uiKnown ? Colors.DIM : Colors.WARN);
        String hint = !connected ? "nicht verbunden – nur mit PC änderbar"
                : !cfg.uiKnown ? "Bridge neu starten, dann geht's"
                : land() ? "wirkt sofort · auch im Browser" : "wirkt sofort";
        c.drawText(hint, W - M - 4f, 42f, r);
        r.setTypeface(textC.getTypeface());
        boolean enabled = connected && cfg.uiKnown;
        for (int i = 0; i < items.length; i++) drawTile(c, i, enabled);
    }

    private void drawTile(Canvas c, int i, boolean enabled) {
        tileRect(i);
        float x = rect.left, y = rect.top, w = rect.width(), h = rect.height();
        Item it = items[i];
        float flash = i == pressed && pressT < 0.35f ? 1f - pressT / 0.35f : 0f;
        fill.setColor(Colors.lerp(Colors.CARD, Colors.shade(cfg.accent, 0.35f), flash));
        c.drawRoundRect(rect, 14f, 14f, fill);
        String v = shown(i);
        boolean pending = it.pending != null;
        int valCol = !enabled ? Colors.FAINT : pending ? Colors.DIM : Colors.TEXT;
        boolean land = land();
        float labelY = land ? y + h / 2f + 6f : y + 28f;
        text.setTextSize(land ? 16f : 15f);
        text.setColor(enabled ? Colors.DIM : Colors.FAINT);
        c.drawText(it.label, x + 16f, labelY, text);
        float vy = land ? y + h / 2f + 7f : y + h * 0.62f + 8f;
        if (it.kind == NUM) {
            float minusX = land ? x + w - 150f : x + 34f, plusX = land ? x + w - 28f : x + w - 34f;
            float midX = (minusX + plusX) / 2f;
            roundButton(c, minusX, vy - 7f, false, enabled);
            roundButton(c, plusX, vy - 7f, true, enabled);
            textC.setTextSize(20f);
            textC.setColor(valCol);
            c.drawText(label(it, v), midX, vy, textC);
        } else if (it.kind == BOOL) {
            boolean on = "true".equals(v);
            float sw = 50f, sh = 26f, sx = land ? x + w - 16f - sw : x + (w - sw) / 2f, sy = vy - 7f - sh / 2f;
            rect.set(sx, sy, sx + sw, sy + sh);
            fill.setColor(on && enabled ? Colors.alpha(cfg.accent, pending ? 0.55f : 1f) : Colors.TRACK);
            c.drawRoundRect(rect, sh / 2f, sh / 2f, fill);
            fill.setColor(enabled ? Colors.TEXT : Colors.FAINT);
            c.drawCircle(on ? sx + sw - sh / 2f : sx + sh / 2f, sy + sh / 2f, sh / 2f - 4f, fill);
        } else {
            String s = label(it, v);
            textC.setTextSize(land ? 19f : 18f);
            textC.setColor(valCol);
            if (land) {
                float maxW = w * 0.55f;
                textR.setTextSize(19f);
                textR.setColor(valCol);
                s = fit(s, textR, maxW);
                c.drawText(s, x + w - 34f, vy, textR);
            } else {
                s = fit(s, textC, w - 28f);
                c.drawText(s, x + w / 2f, vy, textC);
            }
            // Weiter-Pfeil
            line.setStrokeWidth(2.4f);
            line.setColor(enabled ? Colors.alpha(cfg.accent, 0.9f) : Colors.FAINT);
            float ax = land ? x + w - 18f : x + w - 18f, ay = land ? vy - 7f : y + 22f;
            c.drawLine(ax - 4f, ay - 6f, ax + 2f, ay, line);
            c.drawLine(ax + 2f, ay, ax - 4f, ay + 6f, line);
        }
    }

    private void roundButton(Canvas c, float cx, float cy, boolean plus, boolean enabled) {
        fill.setColor(Colors.TRACK);
        c.drawCircle(cx, cy, 17f, fill);
        line.setStrokeWidth(2.6f);
        line.setColor(enabled ? Colors.TEXT : Colors.FAINT);
        c.drawLine(cx - 7f, cy, cx + 7f, cy, line);
        if (plus) c.drawLine(cx, cy - 7f, cx, cy + 7f, line);
    }

    private static String fit(String s, Paint p, float maxW) {
        if (p.measureText(s) <= maxW) return s;
        int n = p.breakText(s, true, Math.max(0f, maxW - p.measureText("…")), null);
        return s.substring(0, Math.max(0, n)).trim() + "…";
    }

    private static float parse(String s) {
        try {
            return Float.parseFloat(s);
        } catch (NumberFormatException e) {
            return 0f;
        }
    }
}
