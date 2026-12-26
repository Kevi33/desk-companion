package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.os.SystemClock;

import java.util.ArrayList;
import java.util.List;

/**
 * Genehmigungs-Pop-up (bridge/companion/approvals.py): Claude fragt um Erlaubnis, hier steht der Befehl und ein Tipp
 * antwortet. Rückfragen zeigen ihre Antworten als Knöpfe. „Am PC“ schließt das Pop-up und holt Claude nach vorn.
 * Liegt über allem. Kurz nach dem Erscheinen nimmt es noch keinen Tipp an, damit ein Finger, der gerade unterwegs
 * war, nichts genehmigt. Langer Text lässt sich ziehen.
 * Farben kommen aus der gewählten Palette: Rahmen und Punkt-Ring laufen von der zweiten Farbe zur Akzentfarbe,
 * „Genehmigen“ trägt die Akzentfarbe. „Ablehnen“ bleibt in jeder Palette dunkel mit roter Schrift.
 */
final class AskScene {
    interface Sender {
        /** what = allow | deny | later, n = gewählte Antwort (-1 = keine). @return false = Verbindung gerade weg, Antwort wird nachgereicht. */
        boolean ask(String id, String what, int n);
    }

    private static final long GUARD_MS = 700;
    private static final long RESEND_MS = 3000;   // kam die Antwort nicht an, erscheint das Pop-up wieder
    private static final long LATE_MS = 60000;    // Antwort wartet auf das Wiederverbinden
    private static final int LATER = 0, DENY = 1, ALLOW = 2, OPTION = 10;
    private static final int NONE = 0, CHECK = 1, CROSS = 2;
    private static final int RED = 0xFFFF6B5E;
    private static final float ENTER_MS = 240f;
    private static final int RING = 16;

    private final Sender sender;
    private Frame.Ask ask;
    private String shownId, doneId;
    private long shownAt, doneAt;
    private float W = 854f, H = 480f;
    private float scroll, maxScroll, downY, downScroll;
    private boolean dragging;
    private int pressed = -1;
    private List<String> lines;
    private float linesW, bodySize = 16f;

    private final RectF card = new RectF(), box = new RectF();
    private final RectF laterR = new RectF(), denyR = new RectF(), allowR = new RectF();
    private final RectF[] optR = {new RectF(), new RectF(), new RectF(), new RectF()};
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint head = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint small = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint body = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint label = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint edge = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF tmp = new RectF();
    private Config cfg = new Config();
    private int second = cfg.accent, surface, onAccent;
    private float edgeL = -1f, edgeR, edgeT, edgeB;

    AskScene(Sender sender) {
        this.sender = sender;
        head.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        head.setTextSize(25f);
        small.setTextSize(16f);
        label.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        label.setTextAlign(Paint.Align.CENTER);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
        line.setStrokeJoin(Paint.Join.ROUND);
        edge.setStyle(Paint.Style.STROKE);
        setConfig(cfg);
    }

    void setConfig(Config c) {
        cfg = c;
        // Zweite Farbe: die Palettenfarbe, die sich am stärksten von der Akzentfarbe abhebt und nicht zu dunkel ist
        second = c.accent;
        int best = 60;
        for (int d : c.dots) {
            int diff = Math.abs((d >> 16 & 0xFF) - (c.accent >> 16 & 0xFF)) + Math.abs((d >> 8 & 0xFF) - (c.accent >> 8 & 0xFF))
                    + Math.abs((d & 0xFF) - (c.accent & 0xFF));
            if (diff > best && Colors.luma(d) > 0.3f) {
                best = diff;
                second = d;
            }
        }
        surface = Colors.lerp(0xFF0E0F11, c.accent, 0.07f);
        onAccent = Colors.luma(c.accent) > 0.5f ? 0xFF101010 : 0xFFFFFFFF;
        edgeL = -1f;
    }

    void setSize(float w, float h) {
        W = w;
        H = h;
        lines = null;
    }

    /** @return true, wenn damit ein neues Pop-up aufgeht. */
    boolean setAsk(Frame.Ask a) {
        ask = a;
        lines = null;
        pressed = -1;
        dragging = false;
        if (a == null) {
            shownId = null;
            return false;
        }
        if (a.id.equals(shownId)) return false;     // nur „+1 weitere“ hat sich geändert
        shownId = a.id;
        scroll = 0f;
        shownAt = SystemClock.uptimeMillis();
        return active();
    }

    boolean active() {
        if (ask == null) return false;
        return !ask.id.equals(doneId) || SystemClock.uptimeMillis() - doneAt > RESEND_MS;
    }

    // ----------------------------------------------------------------- Touch
    private boolean guarded() {
        return SystemClock.uptimeMillis() - shownAt < GUARD_MS;
    }

    private int hit(float x, float y) {
        if (laterR.contains(x, y)) return LATER;
        if (ask.choice()) {
            for (int i = 0; i < ask.options.length; i++) if (optR[i].contains(x, y)) return OPTION + i;
            return -1;
        }
        if (denyR.contains(x, y)) return DENY;
        if (allowR.contains(x, y)) return ALLOW;
        return -1;
    }

    void down(float x, float y) {
        pressed = guarded() ? -1 : hit(x, y);
        dragging = pressed < 0 && box.contains(x, y);
        downY = y;
        downScroll = scroll;
    }

    void move(float x, float y) {
        if (dragging) scroll = Math.max(0f, Math.min(maxScroll, downScroll + downY - y));
        else if (pressed >= 0 && hit(x, y) != pressed) pressed = -1;
    }

    /** @return null = nichts geschickt, sonst Text für die kurze Rückmeldung. */
    String up(float x, float y) {
        int p = pressed;
        pressed = -1;
        dragging = false;
        if (p < 0 || !active() || hit(x, y) != p) return null;
        String what = p == LATER ? "later" : p == DENY ? "deny" : "allow";
        boolean sent = sender.ask(ask.id, what, p >= OPTION ? p - OPTION : -1);
        doneId = ask.id;
        doneAt = SystemClock.uptimeMillis() + (sent ? 0 : LATE_MS);
        if (!sent) return "USB kurz weg – Antwort wird nachgereicht";
        return p == LATER ? "Weiter am PC" : p == DENY ? "Abgelehnt" : p == ALLOW ? "Genehmigt" : ask.options[p - OPTION];
    }

    void cancel() {
        pressed = -1;
        dragging = false;
    }

    // --------------------------------------------------------------- Zeichnen
    void draw(Canvas c) {
        if (!active()) return;
        long age = SystemClock.uptimeMillis() - shownAt;
        float in = Math.min(1f, age / ENTER_MS), ease = 1f - (1f - in) * (1f - in) * (1f - in);
        fill.setColor(Colors.alpha(Colors.BLACK, 0.8f * ease));
        c.drawRect(0, 0, W, H, fill);
        c.save();
        if (in < 1f) {       // Karte federt kurz von unten herein
            c.translate(0f, 36f * (1f - ease));
            c.scale(0.94f + 0.06f * ease, 0.94f + 0.06f * ease, W / 2f, H / 2f);
        }
        drawCard(c, age);
        c.restore();
    }

    private void drawCard(Canvas c, long age) {
        boolean land = W >= H;
        // Karte: Höhe nach Inhalt, höchstens fast der ganze Schirm
        float cw = Math.min(W - 28f, 770f), pad = 22f, gap = 12f, tw = cw - 2 * pad - 34f;
        boolean prose = !"permission".equals(ask.kind);
        body.setTypeface(prose ? Typeface.SANS_SERIF : Typeface.MONOSPACE);
        if (lines == null || linesW != tw) {
            bodySize = prose ? 21f : 20f;           // kurzer Text groß, langer kleiner
            body.setTextSize(bodySize);
            lines = wrap(ask.detail, body, tw);
            if (lines.size() > 4) {
                bodySize = prose ? 18f : 16f;
                body.setTextSize(bodySize);
                lines = wrap(ask.detail, body, tw);
            }
            linesW = tw;
        }
        body.setTextSize(bodySize);
        float lh = Math.round(bodySize * 1.42f);
        int cols = land ? 2 : 1, rows = ask.choice() ? (ask.options.length + cols - 1) / cols : 0;
        float bh = ask.choice() ? 60f : 68f;
        float buttons = ask.choice() ? rows * (bh + gap) + 46f : land ? bh : 2 * bh + gap;
        float top = pad + 54f + 16f + (ask.cut ? 24f : 0f);
        float want = lines.size() * lh + 26f;
        float boxH = Math.max(lh + 26f, Math.min(want, H - 28f - top - buttons - pad - 16f));
        float ch = top + boxH + 16f + buttons + pad;
        card.set((W - cw) / 2f, (H - ch) / 2f, (W + cw) / 2f, (H + ch) / 2f);
        drawFrame(c, age);

        // Kopf: Punkt-Ring mit Symbol, Titel und Beschreibung, rechts das Projekt (und wie viele noch warten)
        float x = card.left + pad, y = card.top + pad;
        drawBadge(c, x + 27f, y + 27f, age);
        String right = ask.project + (ask.more > 0 ? (ask.project.length() > 0 ? "  ·  " : "") + "+" + ask.more : "");
        float chip = 0f;
        small.setTextSize(16f);
        float room = cw - 2 * pad - 70f - head.measureText(ask.title) - 12f - 26f;      // der Titel hat Vorrang
        if (right.length() > 0 && room > 50f) {
            right = fit(right, small, Math.min(room, (cw - 2 * pad) * 0.34f));
            chip = small.measureText(right) + 26f;
            tmp.set(card.right - pad - chip, y + 1f, card.right - pad, y + 31f);
            fill.setColor(Colors.lerp(surface, cfg.accent, 0.16f));
            c.drawRoundRect(tmp, 15f, 15f, fill);
            small.setColor(Colors.lerp(cfg.accent, Colors.TEXT, 0.25f));
            c.drawText(right, tmp.left + 13f, tmp.centerY() + 5.5f, small);
        }
        float hx = x + 70f, hw = card.right - pad - hx;
        boolean note = ask.note.length() > 0;
        head.setColor(Colors.TEXT);
        c.drawText(fit(ask.title, head, hw - chip - 12f), hx, y + (note ? 23f : 36f), head);
        if (note) {
            small.setColor(Colors.DIM);
            c.drawText(fit(ask.note, small, hw), hx, y + 49f, small);
        }
        if (ask.cut) {
            small.setColor(Colors.WARN);
            c.drawText(fit("Gekürzt – vollständig nur am PC zu sehen", small, cw - 2 * pad), x, y + 54f + 24f, small);
        }

        // Inhalt
        box.set(x, card.top + top, card.right - pad, card.top + top + boxH);
        fill.setColor(0xFF050506);
        c.drawRoundRect(box, 14f, 14f, fill);
        maxScroll = Math.max(0f, want - boxH);
        scroll = Math.min(scroll, maxScroll);
        c.save();
        c.clipRect(box.left, box.top + 5f, box.right, box.bottom - 5f);
        body.setColor(Colors.TEXT);
        float base = box.top + 13f + lh * 0.72f - scroll;
        int first = Math.max(0, (int) ((scroll - 13f) / lh)), last = Math.min(lines.size(), first + (int) (boxH / lh) + 3);
        for (int i = first; i < last; i++) c.drawText(lines.get(i), box.left + 16f, base + i * lh, body);
        c.restore();
        if (maxScroll > 0f) {
            float bar = Math.max(24f, boxH * boxH / want), by = box.top + 6f + (boxH - 12f - bar) * scroll / maxScroll;
            line.setStrokeWidth(5f);
            line.setColor(cfg.accent);
            c.drawLine(box.right - 8f, by + 3f, box.right - 8f, by + bar - 3f, line);
        }

        // Knöpfe: bis zum Ende der Tippsperre blass
        float by = box.bottom + 16f, bw = cw - 2 * pad;
        float a = 0.35f + 0.65f * Math.max(0f, Math.min(1f, (age - GUARD_MS + 200f) / 200f));
        int quiet = Colors.lerp(surface, Colors.TEXT, 0.10f);
        if (ask.choice()) {
            float ow = (bw - gap * (cols - 1)) / cols;
            int n = ask.options.length;
            for (int i = 0; i < n; i++) {
                boolean wide = cols == 2 && i == n - 1 && n % 2 == 1;     // letzte einzelne Antwort über die ganze Breite
                float ox = x + (i % cols) * (ow + gap), oy = by + (i / cols) * (bh + gap);
                optR[i].set(ox, oy, wide ? x + bw : ox + ow, oy + bh);
                int tone = n == 1 ? cfg.accent : Colors.lerp(second, cfg.accent, i / (float) (n - 1));
                button(c, optR[i], ask.options[i], Colors.lerp(surface, tone, 0.24f), Colors.TEXT, tone, NONE, pressed == OPTION + i, a);
            }
            float ly = by + rows * (bh + gap);
            laterR.set(x, ly, x + bw, ly + 46f);
            button(c, laterR, "Am PC antworten", quiet, Colors.TEXT, 0, NONE, pressed == LATER, a);
            return;
        }
        if (land) {
            float lw = bw * 0.21f, dw = bw * 0.31f;
            laterR.set(x, by, x + lw, by + bh);
            denyR.set(x + lw + gap, by, x + lw + gap + dw, by + bh);
            allowR.set(denyR.right + gap, by, x + bw, by + bh);
        } else {
            allowR.set(x, by, x + bw, by + bh);
            float y2 = by + bh + gap, half = (bw - gap) / 2f;
            laterR.set(x, y2, x + half, y2 + bh);
            denyR.set(x + half + gap, y2, x + bw, y2 + bh);
        }
        button(c, laterR, "Am PC", quiet, Colors.TEXT, 0, NONE, pressed == LATER, a);
        button(c, denyR, "Ablehnen", Colors.lerp(surface, RED, 0.16f), RED, Colors.alpha(RED, 0.55f), CROSS, pressed == DENY, a);
        button(c, allowR, "Genehmigen", cfg.accent, onAccent, 0, CHECK, pressed == ALLOW, a);
    }

    /** Karte mit Farbverlauf-Rahmen und ruhig atmendem Schein. */
    private void drawFrame(Canvas c, long age) {
        if (edgeL != card.left || edgeR != card.right || edgeT != card.top || edgeB != card.bottom) {
            edgeL = card.left;
            edgeR = card.right;
            edgeT = card.top;
            edgeB = card.bottom;
            edge.setShader(new LinearGradient(edgeL, edgeT, edgeR, edgeB, second, cfg.accent, Shader.TileMode.CLAMP));
        }
        float breath = 0.5f + 0.5f * (float) Math.sin(age / 1000f * 2.4f);
        for (int i = 3; i >= 1; i--) {
            float g = i * 2.5f;
            tmp.set(card.left - g, card.top - g, card.right + g, card.bottom + g);
            edge.setStrokeWidth(4f);
            edge.setAlpha((int) ((22 + 34 * breath) * (4 - i) / 3f));
            c.drawRoundRect(tmp, 24f + g, 24f + g, edge);
        }
        fill.setColor(surface);
        c.drawRoundRect(card, 24f, 24f, fill);
        edge.setStrokeWidth(2.5f);
        edge.setAlpha(255);
        c.drawRoundRect(card, 24f, 24f, edge);
    }

    /** Punkt-Ring wie bei CPU und GPU, ein heller Schweif läuft herum; innen das Symbol der Anfrage. */
    private void drawBadge(Canvas c, float cx, float cy, long age) {
        float pos = age / 1000f * 0.55f % 1f * RING;
        for (int i = 0; i < RING; i++) {
            double w = Math.PI * 2 * i / RING - Math.PI / 2;
            float behind = (pos - i + RING) % RING, glow = Math.max(0f, 1f - behind / (RING * 0.7f));
            int tone = Colors.lerp(second, cfg.accent, Math.abs(i * 2f / RING - 1f));
            fill.setColor(Colors.lerp(Colors.lerp(surface, tone, 0.28f), tone, glow));
            c.drawCircle(cx + 24f * (float) Math.cos(w), cy + 24f * (float) Math.sin(w), 2.6f + 0.9f * glow, fill);
        }
        line.setColor(Colors.TEXT);
        line.setStrokeWidth(3.2f);
        if ("permission".equals(ask.kind)) {        // Eingabezeichen >_
            c.drawLine(cx - 9f, cy - 7f, cx - 2f, cy, line);
            c.drawLine(cx - 2f, cy, cx - 9f, cy + 7f, line);
            c.drawLine(cx + 2f, cy + 8f, cx + 10f, cy + 8f, line);
        } else if ("plan".equals(ask.kind)) {       // Liste
            for (int i = -1; i <= 1; i++) c.drawLine(cx - 9f, cy + i * 7f, cx + (i == 1 ? 3f : 9f), cy + i * 7f, line);
        } else {
            label.setTextSize(27f);
            label.setColor(Colors.TEXT);
            c.drawText("?", cx, cy + 9.5f, label);
        }
    }

    /** @param rim Farbe des Rands (0 = keiner). */
    private void button(Canvas c, RectF r, String s, int bg, int fg, int rim, int icon, boolean down, float a) {
        tmp.set(r);
        if (down) tmp.inset(3f, 3f);
        fill.setColor(Colors.lerp(surface, down ? Colors.lerp(bg, Colors.TEXT, 0.25f) : bg, a));
        c.drawRoundRect(tmp, 17f, 17f, fill);
        if (rim != 0) {
            tmp.inset(1f, 1f);
            line.setStrokeWidth(2f);
            line.setColor(Colors.alpha(rim, a));
            c.drawRoundRect(tmp, 16f, 16f, line);
        }
        fg = Colors.alpha(fg, a);
        label.setTextSize(20f);
        label.setColor(fg);
        float w = r.width() - 28f, tw = label.measureText(s), cy = r.centerY();
        if (icon != NONE) {
            c.drawText(s, r.centerX() + 15f, cy + 7f, label);
            float ix = r.centerX() - tw / 2f - 9f;
            line.setStrokeWidth(4f);
            line.setColor(fg);
            if (icon == CHECK) {
                c.drawLine(ix - 9f, cy + 1f, ix - 3f, cy + 7f, line);
                c.drawLine(ix - 3f, cy + 7f, ix + 9f, cy - 7f, line);
            } else {
                c.drawLine(ix - 6f, cy - 6f, ix + 6f, cy + 6f, line);
                c.drawLine(ix + 6f, cy - 6f, ix - 6f, cy + 6f, line);
            }
            return;
        }
        if (tw <= w) {
            c.drawText(s, r.centerX(), cy + 7f, label);
            return;
        }
        label.setTextSize(16f);      // lange Antwort: zwei Zeilen
        List<String> l = wrap(s, label, w);
        if (l.size() == 1) {
            c.drawText(l.get(0), r.centerX(), cy + 6f, label);
            return;
        }
        String two = l.get(1);
        if (l.size() > 2) two = fit(two + " " + l.get(2), label, w);
        c.drawText(l.get(0), r.centerX(), cy - 4f, label);
        c.drawText(two, r.centerX(), cy + 16f, label);
    }

    /** Zeilenumbruch an Leerzeichen, sonst mitten im Wort; es fällt nichts weg. */
    private static List<String> wrap(String s, Paint p, float maxW) {
        List<String> out = new ArrayList<String>();
        for (String para : s.split("\n", -1)) {
            int i = 0, n = para.length();
            if (n == 0) out.add("");
            while (i < n) {
                int k = Math.max(1, p.breakText(para, i, n, true, maxW, null)), end = i + k;
                if (end < n) {
                    int sp = para.lastIndexOf(' ', end);
                    if (sp > i + k / 2) end = sp + 1;
                }
                out.add(para.substring(i, end));
                i = end;
            }
        }
        return out;
    }

    private static String fit(String s, Paint p, float maxW) {
        if (p.measureText(s) <= maxW) return s;
        int n = p.breakText(s, true, Math.max(0f, maxW - p.measureText("…")), null);
        return s.substring(0, Math.max(0, n)).trim() + "…";
    }
}
