package de.deskcompanion;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;

/**
 * Auswahl nach dem Speichern eines Sound-Clips (bridge/companion/clip_ai.py): Die Bridge hat mitgeschrieben, was
 * gesagt wurde, und schlägt Titel und Emoji-Bilder vor. Antippen wählt, „Übernehmen“ setzt Titel und Bild auf die
 * Stream-Deck-Taste, „Überspringen“ lässt „Sound N“ mit der Wellenform. Liegt über allen Seiten.
 */
final class PickScene {
    interface Sender {
        /** ti = gewählter Titel (-1 = Name behalten), ii = gewähltes Bild (-1 = Wellenform); skip = nichts ändern. */
        void pick(int ti, int ii, boolean skip);
    }

    private static final float M = 22f;
    private final Sender sender;
    private Frame.Suggest sg;
    private String sgId;
    private int selTitle, selIcon;      // selTitle: 0..n-1 Vorschlag, n = „Sound N“ behalten; selIcon: -1 Welle
    private Config cfg = new Config();
    private float W = 854f, H = 480f, t;

    // Trefferflächen (bei jedem Zeichnen neu gesetzt)
    private RectF[] titleR = new RectF[0], iconR = new RectF[0];
    private final RectF skipR = new RectF(), okR = new RectF(), rect = new RectF();
    private int pressed = -1;           // 0..: Titel, 100..: Bild, 200 Überspringen, 201 Übernehmen

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textC = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint bmp = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);

    PickScene(Sender sender) {
        this.sender = sender;
        text.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL));
        textC.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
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

    boolean active() {
        return sg != null && sg.id != null;
    }

    void setSuggest(Frame.Suggest s) {
        boolean wasBusy = sg != null && !sg.ready;
        sg = s;
        if (s == null || s.id == null) {
            sgId = null;
            return;
        }
        if (!s.id.equals(sgId) || (wasBusy && s.ready)) {
            sgId = s.id;
            selTitle = 0;                              // erster Vorschlag = wörtlich das Gesagte
            selIcon = s.icons.length > 0 ? 0 : -1;
            if (s.titles.length == 0) selTitle = 0;    // dann ist Index 0 gleich „behalten“
        }
        int n = s.titles.length + 1;
        if (titleR.length != n) {
            titleR = new RectF[n];
            for (int i = 0; i < n; i++) titleR[i] = new RectF();
        }
        int m = s.icons.length + 1;
        if (iconR.length != m) {
            iconR = new RectF[m];
            for (int i = 0; i < m; i++) iconR[i] = new RectF();
        }
    }

    // ----------------------------------------------------------------- Touch
    private int hit(float x, float y) {
        if (sg == null) return -1;
        if (skipR.contains(x, y)) return 200;
        if (!sg.ready) return -1;
        if (okR.contains(x, y)) return 201;
        for (int i = 0; i < titleR.length; i++) if (titleR[i].contains(x, y)) return i;
        for (int i = 0; i < iconR.length; i++) if (iconR[i].contains(x, y)) return 100 + i;
        return -1;
    }

    void down(float x, float y) {
        pressed = hit(x, y);
    }

    void move(float x, float y) {
        if (pressed >= 0 && hit(x, y) != pressed) pressed = -1;
    }

    void up(float x, float y) {
        int p = pressed;
        pressed = -1;
        if (p < 0 || hit(x, y) != p || sg == null) return;
        if (p == 200) {
            sender.pick(-1, -1, true);
        } else if (p == 201) {
            int ti = selTitle < sg.titles.length ? selTitle : -1;
            sender.pick(ti, selIcon, false);
        } else if (p >= 100) {
            selIcon = p - 100 - 1;      // Kachel 0 = Wellenform (-1), danach die Emojis
        } else {
            selTitle = p;
        }
    }

    void cancel() {
        pressed = -1;
    }

    // --------------------------------------------------------------- Zeichnen
    void draw(Canvas c, float dt) {
        if (!active()) return;
        t += dt;
        fill.setColor(Colors.BLACK);
        c.drawRect(0, 0, W, H, fill);
        boolean land = W >= H;

        text.setTextSize(24f);
        text.setColor(Colors.TEXT);
        c.drawText(sg.ready ? "Titel und Bild wählen" : "Gespeichert als " + sg.name, M, 46f, text);

        // Knöpfe unten
        float bh = 58f, by = H - M - bh, bw = land ? 220f : (W - 2 * M - 12f) / 2f;
        skipR.set(M, by, M + bw, by + bh);
        okR.set(W - M - bw, by, W - M, by + bh);
        button(c, skipR, sg.ready ? "Überspringen" : "Ohne Vorschlag", Colors.TRACK, Colors.TEXT, pressed == 200);

        if (!sg.ready) {
            // KI hört zu
            float cx = W / 2f, cy = (64f + by) / 2f - 10f;
            line.setStrokeWidth(4f);
            for (int i = 0; i < 9; i++) {
                float h = 10f + 26f * (0.5f + 0.5f * (float) Math.sin(t * 5f + i * 0.8f));
                line.setColor(Colors.alpha(cfg.accent, 0.5f + 0.5f * (float) Math.sin(t * 5f + i * 0.8f + 1f)));
                float x = cx + (i - 4) * 16f;
                c.drawLine(x, cy - h, x, cy + h, line);
            }
            textC.setTextSize(18f);
            textC.setColor(Colors.DIM);
            c.drawText("KI hört den Clip an und sucht Titel und Bild …", cx, cy + 74f, textC);
            return;
        }
        button(c, okR, "Übernehmen", cfg.accent, Colors.luma(cfg.accent) > 0.55f ? 0xFF101010 : Colors.TEXT, pressed == 201);

        // Erkannter Text
        float y = 74f;
        text.setTextSize(15f);
        text.setColor(Colors.DIM);
        String heard = sg.text.length() > 0 ? "Erkannt: „" + sg.text + "“" : "Keine Sprache erkannt – nur ein Bild wählbar";
        c.drawText(fit(heard, text, W - 2 * M), M, y, text);

        // Titel-Chips (umbrechend); letzter Chip = bisherigen Namen behalten
        y += 22f;
        section(c, "TITEL", y);
        y += 12f;
        float x = M, ch = 50f, gap = 10f;
        textC.setTextSize(18f);
        for (int i = 0; i < titleR.length; i++) {
            String s = i < sg.titles.length ? sg.titles[i] : sg.name;
            float cw = Math.min(W - 2 * M, textC.measureText(s) + 36f);
            if (x + cw > W - M + 0.5f) {
                x = M;
                y += ch + gap;
            }
            titleR[i].set(x, y, x + cw, y + ch);
            boolean on = selTitle == i;
            fill.setColor(pressed == i ? Colors.lerp(Colors.TRACK, Colors.TEXT, 0.2f) : on ? Colors.shade(cfg.accent, 0.42f) : Colors.CARD);
            c.drawRoundRect(titleR[i], 14f, 14f, fill);
            if (on) outline(c, titleR[i], 14f);
            textC.setColor(on ? Colors.TEXT : i < sg.titles.length ? Colors.TEXT : Colors.DIM);
            c.drawText(fit(s, textC, cw - 20f), titleR[i].centerX(), titleR[i].centerY() + 6f, textC);
            x += cw + gap;
        }
        y += ch + 20f;

        // Bild-Kacheln: Wellenform + Emojis
        section(c, "BILD", y);
        y += 12f;
        int n = iconR.length;
        float avail = by - 16f - y;
        int perRow = land ? n : Math.min(n, 4);
        int rowsN = (n + perRow - 1) / perRow;
        float size = Math.min((W - 2 * M - gap * (perRow - 1)) / perRow, (avail - gap * (rowsN - 1)) / rowsN);
        size = Math.max(40f, Math.min(104f, size));
        for (int i = 0; i < n; i++) {
            float ix = M + (i % perRow) * (size + gap), iy = y + (i / perRow) * (size + gap);
            iconR[i].set(ix, iy, ix + size, iy + size);
            boolean on = selIcon == i - 1;
            fill.setColor(pressed == 100 + i ? Colors.lerp(Colors.TRACK, Colors.TEXT, 0.2f) : on ? Colors.shade(cfg.accent, 0.42f) : Colors.CARD);
            c.drawRoundRect(iconR[i], 16f, 16f, fill);
            if (on) outline(c, iconR[i], 16f);
            if (i == 0) {
                drawWave(c, iconR[i]);
            } else {
                Bitmap b = sg.icons[i - 1];
                if (b != null) {
                    float pad = size * 0.14f;
                    rect.set(ix + pad, iy + pad, ix + size - pad, iy + size - pad);
                    c.drawBitmap(b, null, rect, bmp);
                }
            }
        }
    }

    private void section(Canvas c, String s, float y) {
        text.setTextSize(13f);
        text.setColor(cfg.accent);
        c.drawText(s, M, y, text);
    }

    private void outline(Canvas c, RectF r, float rad) {
        line.setStrokeWidth(2.5f);
        line.setColor(cfg.accent);
        c.drawRoundRect(r, rad, rad, line);
    }

    private void drawWave(Canvas c, RectF r) {
        float[] hs = {0.18f, 0.42f, 0.7f, 0.36f, 0.9f, 0.55f, 0.28f, 0.62f, 0.2f};
        float bw = r.width() * 0.62f / hs.length, x0 = r.left + r.width() * 0.19f, mid = r.centerY();
        line.setStrokeWidth(Math.max(2f, bw * 0.55f));
        line.setColor(Colors.CLAUDE);
        for (int i = 0; i < hs.length; i++) {
            float h = hs[i] * r.height() * 0.3f, x = x0 + (i + 0.5f) * bw;
            c.drawLine(x, mid - h, x, mid + h, line);
        }
    }

    private void button(Canvas c, RectF r, String label, int bg, int fg, boolean down) {
        fill.setColor(down ? Colors.lerp(bg, Colors.TEXT, 0.25f) : bg);
        c.drawRoundRect(r, 16f, 16f, fill);
        textC.setTextSize(18f);
        textC.setColor(fg);
        c.drawText(label, r.centerX(), r.centerY() + 6f, textC);
    }

    private static String fit(String s, Paint p, float maxW) {
        if (p.measureText(s) <= maxW) return s;
        int n = p.breakText(s, true, Math.max(0f, maxW - p.measureText("…")), null);
        return s.substring(0, Math.max(0, n)).trim() + "…";
    }
}
