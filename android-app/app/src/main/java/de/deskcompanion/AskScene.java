package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;

import java.util.ArrayList;
import java.util.List;

/**
 * Genehmigungs-Pop-up (bridge/companion/approvals.py): Claude fragt um Erlaubnis, hier steht der Befehl und ein Tipp
 * antwortet. Rückfragen zeigen ihre Antworten als Knöpfe. „Am PC“ schließt das Pop-up und holt Claude nach vorn.
 * Liegt über allem. Kurz nach dem Erscheinen nimmt es noch keinen Tipp an, damit ein Finger, der gerade unterwegs
 * war, nichts genehmigt. Langer Text lässt sich ziehen.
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
    private static final int GREEN = 0xFF2F8F57, RED = 0xFF8E3B34, WARN = 0xFFE0A030;

    private final Sender sender;
    private Frame.Ask ask;
    private String shownId, doneId;
    private long shownAt, doneAt;
    private float W = 854f, H = 480f;
    private float scroll, maxScroll, downY, downScroll;
    private boolean dragging;
    private int pressed = -1;
    private List<String> lines;
    private float linesW;

    private final RectF card = new RectF(), box = new RectF();
    private final RectF laterR = new RectF(), denyR = new RectF(), allowR = new RectF();
    private final RectF[] optR = {new RectF(), new RectF(), new RectF(), new RectF()};
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint head = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint small = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint body = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint label = new Paint(Paint.ANTI_ALIAS_FLAG);
    private Config cfg = new Config();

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
    }

    void setConfig(Config c) {
        cfg = c;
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
        float in = Math.min(1f, (SystemClock.uptimeMillis() - shownAt) / 180f);
        boolean land = W >= H, ready = !guarded();
        fill.setColor(Colors.alpha(Colors.BLACK, 0.72f * in));
        c.drawRect(0, 0, W, H, fill);

        // Karte: Höhe nach Inhalt, höchstens fast der ganze Schirm
        float cw = Math.min(W - 24f, 760f), pad = 22f, lh = 23f, gap = 12f;
        boolean prose = !"permission".equals(ask.kind);
        body.setTypeface(prose ? Typeface.SANS_SERIF : Typeface.MONOSPACE);
        body.setTextSize(prose ? 18f : 16f);
        float tw = cw - 2 * pad - 24f;
        if (lines == null || linesW != tw) {
            lines = wrap(ask.detail, body, tw);
            linesW = tw;
        }
        int cols = land ? 2 : 1, rows = ask.choice() ? (ask.options.length + cols - 1) / cols : 0;
        float bh = ask.choice() ? 58f : 66f;
        float buttons = ask.choice() ? rows * (bh + gap) + 46f : land ? bh : 2 * bh + gap;
        float top = 62f + (ask.note.length() > 0 ? 24f : 0f) + (ask.cut ? 24f : 0f);
        float want = lines.size() * lh + 22f;
        float boxH = Math.max(lh + 22f, Math.min(want, H - 24f - top - buttons - pad - 16f));
        float ch = top + boxH + 16f + buttons + pad;
        card.set((W - cw) / 2f, (H - ch) / 2f, (W + cw) / 2f, (H + ch) / 2f);
        fill.setColor(0xFF17181B);
        c.drawRoundRect(card, 22f, 22f, fill);
        line.setStrokeWidth(2.5f);
        line.setColor(cfg.accent);
        c.drawRoundRect(card, 22f, 22f, line);

        // Kopf: Titel links, Projekt (und Anzahl weiterer) rechts
        float x = card.left + pad, y = card.top + 40f;
        String right = ask.project + (ask.more > 0 ? (ask.project.length() > 0 ? " · " : "") + "+" + ask.more : "");
        right = fit(right, small, (cw - 2 * pad) * 0.4f);
        float rw = small.measureText(right);
        small.setColor(cfg.accent);
        c.drawText(right, card.right - pad - rw, y, small);
        head.setColor(Colors.TEXT);
        c.drawText(fit(ask.title, head, cw - 2 * pad - rw - 16f), x, y, head);
        if (ask.note.length() > 0) {
            y += 26f;
            small.setColor(Colors.DIM);
            c.drawText(fit(ask.note, small, cw - 2 * pad), x, y, small);
        }
        if (ask.cut) {
            y += 24f;
            small.setColor(WARN);
            c.drawText(fit("Gekürzt – vollständig nur am PC zu sehen", small, cw - 2 * pad), x, y, small);
        }

        // Inhalt
        box.set(x, card.top + top, card.right - pad, card.top + top + boxH);
        fill.setColor(0xFF0B0C0E);
        c.drawRoundRect(box, 12f, 12f, fill);
        maxScroll = Math.max(0f, want - boxH);
        scroll = Math.min(scroll, maxScroll);
        c.save();
        c.clipRect(box.left, box.top + 4f, box.right, box.bottom - 4f);
        body.setColor(Colors.TEXT);
        int first = Math.max(0, (int) ((scroll - 11f) / lh)), last = Math.min(lines.size(), first + (int) (boxH / lh) + 3);
        for (int i = first; i < last; i++) c.drawText(lines.get(i), box.left + 12f, box.top + 28f + i * lh - scroll, body);
        c.restore();
        if (maxScroll > 0f) {
            float bar = Math.max(24f, boxH * boxH / want), by = box.top + 4f + (boxH - 8f - bar) * scroll / maxScroll;
            line.setStrokeWidth(5f);
            line.setColor(cfg.accent);
            c.drawLine(box.right - 7f, by + 3f, box.right - 7f, by + bar - 3f, line);
        }

        // Knöpfe
        float by = box.bottom + 16f, bw = cw - 2 * pad, a = ready ? 1f : 0.35f;
        if (ask.choice()) {
            float ow = (bw - gap * (cols - 1)) / cols;
            for (int i = 0; i < ask.options.length; i++) {
                float ox = x + (i % cols) * (ow + gap), oy = by + (i / cols) * (bh + gap);
                optR[i].set(ox, oy, ox + ow, oy + bh);
                button(c, optR[i], ask.options[i], Colors.shade(cfg.accent, 0.42f), pressed == OPTION + i, a);
            }
            float ly = by + rows * (bh + gap);
            laterR.set(x, ly, x + bw, ly + 46f);
            button(c, laterR, "Am PC antworten", Colors.TRACK, pressed == LATER, a);
            return;
        }
        if (land) {
            float lw = bw * 0.22f, dw = bw * 0.32f;
            laterR.set(x, by, x + lw, by + bh);
            denyR.set(x + lw + gap, by, x + lw + gap + dw, by + bh);
            allowR.set(denyR.right + gap, by, x + bw, by + bh);
        } else {
            allowR.set(x, by, x + bw, by + bh);
            float y2 = by + bh + gap, half = (bw - gap) / 2f;
            laterR.set(x, y2, x + half, y2 + bh);
            denyR.set(x + half + gap, y2, x + bw, y2 + bh);
        }
        button(c, laterR, "Am PC", Colors.TRACK, pressed == LATER, a);
        button(c, denyR, "Ablehnen", RED, pressed == DENY, a);
        button(c, allowR, "Genehmigen", GREEN, pressed == ALLOW, a);
        // Haken links neben „Genehmigen“
        float hx = allowR.centerX() - label.measureText("Genehmigen") / 2f - 26f, hy = allowR.centerY();
        line.setStrokeWidth(4f);
        line.setColor(Colors.alpha(Colors.TEXT, a));
        c.drawLine(hx - 8f, hy, hx - 2f, hy + 7f, line);
        c.drawLine(hx - 2f, hy + 7f, hx + 10f, hy - 8f, line);
    }

    private void button(Canvas c, RectF r, String s, int bg, boolean down, float a) {
        fill.setColor(Colors.alpha(down ? Colors.lerp(bg, Colors.TEXT, 0.3f) : bg, a));
        c.drawRoundRect(r, 16f, 16f, fill);
        label.setTextSize(19f);
        label.setColor(Colors.alpha(Colors.TEXT, a));
        float w = r.width() - 24f;
        if (label.measureText(s) <= w) {
            c.drawText(s, r.centerX(), r.centerY() + 7f, label);
            return;
        }
        label.setTextSize(16f);      // lange Antwort: zwei Zeilen
        List<String> l = wrap(s, label, w);
        if (l.size() == 1) {
            c.drawText(l.get(0), r.centerX(), r.centerY() + 6f, label);
            return;
        }
        String second = l.get(1);
        if (l.size() > 2) second = fit(second + " " + l.get(2), label, w);
        c.drawText(l.get(0), r.centerX(), r.centerY() - 4f, label);
        c.drawText(second, r.centerX(), r.centerY() + 16f, label);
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
