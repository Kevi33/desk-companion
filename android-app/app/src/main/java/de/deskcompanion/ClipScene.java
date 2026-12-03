package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;

import java.util.ArrayList;

/**
 * Schnitt-Editor für einen Sound-Clip (bridge/companion/clips.py): öffnet sich von selbst, sobald am PC
 * „Aufnehmen“ gedrückt wurde, und liegt über allen Seiten.
 * <ul>
 * <li>Wellenform mit zwei Griffen für Anfang und Ende.</li>
 * <li>„Schneiden“: auf der Wellenform ziehen nimmt ein Stück heraus (rot); Tippen auf Rot holt es zurück.</li>
 * <li>Tippen auf die Wellenform (ohne Schneiden) spielt ab dieser Stelle am PC ab.</li>
 * <li>„Nur Stimme“: KI trennt die Stimme vom Rest (am PC), danach umschaltbar.</li>
 * <li>„Speichern“ schickt den Schnitt an die Bridge → MP3 → nächster freier Platz am Stream Deck.</li>
 * </ul>
 */
final class ClipScene {
    interface Sender {
        /** op = play | stop | save | discard | voice; edit = JSON des Schnitts (oder null). */
        void clip(String op, String editJson);
    }

    private static final float M = 22f;
    private static final int MIN_LEN_MS = 150;

    private final Sender sender;
    private Frame.Clip clip;
    private String clipId;
    private int start, end;                       // ms
    private final ArrayList<int[]> cuts = new ArrayList<int[]>();
    private boolean cutMode, useVoice;
    private boolean playing;
    private String lastVoice = "none";
    private int playPos = -1;
    private Config cfg = new Config();
    private float W = 854f, H = 480f, t;

    // Touch
    private static final int NONE = 0, H_START = 1, H_END = 2, NEW_CUT = 3, WAVE_TAP = 4, BUTTON = 5;
    private int drag = NONE;
    private float downX, downY;
    private int cutFrom = -1, cutTo = -1;
    private int pressedBtn = -1;
    private long confirmDiscardUntil;
    private String hint = "";
    private float hintT = 99f;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textC = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textR = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF(), wave = new RectF();
    // 0–4 untere Knopfreihe, 5 = „Anfang“ (linker Griff ganz nach links), 6 = „Ende“ (rechter Griff ganz nach rechts)
    private final RectF[] btn = {new RectF(), new RectF(), new RectF(), new RectF(), new RectF(), new RectF(), new RectF()};
    private float[] bars = new float[0];

    ClipScene(Sender sender) {
        this.sender = sender;
        Typeface reg = Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL);
        Typeface bold = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
        text.setTypeface(reg);
        textR.setTypeface(reg);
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

    boolean active() {
        return clip != null && clip.id != null;
    }

    /** Neuer Stand von der Bridge; ein anderer Clip setzt den Schnitt zurück. */
    void setClip(Frame.Clip c) {
        clip = c;
        if (c == null || c.id == null) {
            clipId = null;
            return;
        }
        if (!c.id.equals(clipId)) {
            clipId = c.id;
            start = 0;
            end = c.dur;
            cuts.clear();
            cutMode = false;
            useVoice = false;
            playing = false;
            playPos = -1;
            confirmDiscardUntil = 0;
            show("Griffe ziehen · Tippen spielt am PC ab");
        }
        if (!"ready".equals(c.voice)) useVoice = false;
        if ("ready".equals(c.voice) && "busy".equals(lastVoice)) {
            useVoice = true;     // gerade fertig geworden: gleich die Stimm-Version zeigen
            show("Nur Stimme fertig – Abspielen zum Anhören");
        }
        if ("error".equals(c.voice) && !"error".equals(lastVoice)) show("KI-Stimme hat nicht geklappt");
        lastVoice = c.voice;
    }

    void onLive(boolean play, int pos) {
        playing = play;
        playPos = play ? pos : -1;
    }

    private void show(String s) {
        hint = s;
        hintT = 0f;
    }

    // ------------------------------------------------------------- Geometrie
    private boolean land() {
        return W >= H;
    }

    private void layout() {
        float top = land() ? 74f : 108f, bottom = land() ? H - 150f : H - 230f;
        wave.set(M, top, W - M, bottom);
        float pw = 128f;
        if (land()) {   // quer: mittig in der Kopfzeile
            btn[5].set(W / 2f - pw - 8f, 16f, W / 2f - 8f, 56f);
            btn[6].set(W / 2f + 8f, 16f, W / 2f + pw + 8f, 56f);
        } else {        // hochkant: eigene Zeile unter dem Titel, an den Rändern
            btn[5].set(M, 58f, M + pw, 96f);
            btn[6].set(W - M - pw, 58f, W - M, 96f);
        }
        float by = H - (land() ? 92f : 112f), bh = land() ? 64f : 84f, gap = 10f;
        float bw = (W - 2 * M - gap * 4) / 5f;
        for (int i = 0; i < 5; i++) {
            float x = M + i * (bw + gap);
            btn[i].set(x, by, x + bw, by + bh);
        }
    }

    private float xOf(int ms) {
        return wave.left + wave.width() * Math.max(0, Math.min(clip.dur, ms)) / (float) Math.max(1, clip.dur);
    }

    private int msOf(float x) {
        float f = (x - wave.left) / wave.width();
        return Math.round(Math.max(0f, Math.min(1f, f)) * clip.dur);
    }

    private boolean inCut(int ms) {
        for (int[] c : cuts) if (ms >= c[0] && ms <= c[1]) return true;
        return false;
    }

    private int keptMs() {
        int kept = end - start;
        // Schnitte innerhalb der Auswahl abziehen (überlappende zusammengefasst)
        int lastEnd = start;
        ArrayList<int[]> sorted = new ArrayList<int[]>(cuts);
        java.util.Collections.sort(sorted, new java.util.Comparator<int[]>() {
            @Override
            public int compare(int[] a, int[] b) {
                return a[0] - b[0];
            }
        });
        for (int[] c : sorted) {
            int a = Math.max(c[0], lastEnd), b = Math.min(c[1], end);
            if (b > a) {
                kept -= b - a;
                lastEnd = b;
            }
        }
        return Math.max(0, kept);
    }

    private String editJson(int from) {
        StringBuilder sb = new StringBuilder();
        sb.append("{\"start\":").append(Math.max(start, from)).append(",\"end\":").append(end)
                .append(",\"voice\":").append(useVoice).append(",\"cuts\":[");
        for (int i = 0; i < cuts.size(); i++) {
            if (i > 0) sb.append(',');
            sb.append('[').append(cuts.get(i)[0]).append(',').append(cuts.get(i)[1]).append(']');
        }
        return sb.append("]}").toString();
    }

    // ----------------------------------------------------------------- Touch
    void down(float x, float y) {
        if (!active()) return;
        layout();
        downX = x;
        downY = y;
        drag = NONE;
        pressedBtn = -1;
        for (int i = 0; i < btn.length; i++) {
            if (btn[i].contains(x, y)) {
                drag = BUTTON;
                pressedBtn = i;
                return;
            }
        }
        float grab = 34f;
        boolean inWaveY = y >= wave.top - 10f && y <= wave.bottom + 44f;
        if (inWaveY) {
            float ds = Math.abs(x - xOf(start)), de = Math.abs(x - xOf(end));
            if (Math.min(ds, de) < grab) {
                drag = ds <= de ? H_START : H_END;
                return;
            }
        }
        if (y >= wave.top && y <= wave.bottom) {
            if (cutMode) {
                drag = NEW_CUT;
                cutFrom = cutTo = msOf(x);
            } else {
                drag = WAVE_TAP;
            }
        }
    }

    void move(float x, float y) {
        if (!active()) return;
        int ms = msOf(x);
        if (drag == H_START) {
            start = Math.max(0, Math.min(end - MIN_LEN_MS, ms));
        } else if (drag == H_END) {
            end = Math.min(clip.dur, Math.max(start + MIN_LEN_MS, ms));
        } else if (drag == NEW_CUT) {
            cutTo = ms;
        } else if (drag == BUTTON && pressedBtn >= 0 && !btn[pressedBtn].contains(x, y)) {
            pressedBtn = -1;
        }
    }

    void up(float x, float y) {
        if (!active()) return;
        int d = drag;
        drag = NONE;
        if (d == H_START || d == H_END) {
            show(fmt(keptMs()) + " ausgewählt");
            return;
        }
        if (d == NEW_CUT) {
            int a = Math.min(cutFrom, cutTo), b = Math.max(cutFrom, cutTo);
            if (b - a >= 60) {
                cuts.add(new int[]{a, b});
                show("Stück herausgeschnitten · Tippen auf Rot holt es zurück");
            } else {
                // Tippen auf einen roten Bereich: Schnitt zurücknehmen
                for (int i = cuts.size() - 1; i >= 0; i--) {
                    int[] c = cuts.get(i);
                    if (a >= c[0] && a <= c[1]) {
                        cuts.remove(i);
                        show("Schnitt zurückgenommen");
                        break;
                    }
                }
            }
            cutFrom = cutTo = -1;
            return;
        }
        if (d == WAVE_TAP && Math.hypot(x - downX, y - downY) < 20f) {
            int ms = msOf(x);
            if (ms >= end) ms = start;
            sender.clip("play", editJson(Math.max(start, ms)));
            return;
        }
        if (d == BUTTON && pressedBtn >= 0 && btn[pressedBtn].contains(x, y)) {
            int b = pressedBtn;
            pressedBtn = -1;
            button(b);
        }
        pressedBtn = -1;
    }

    void cancel() {
        drag = NONE;
        pressedBtn = -1;
        cutFrom = cutTo = -1;
    }

    private void button(int b) {
        switch (b) {
            case 5:   // Anfang: linker Griff ganz nach links
                start = 0;
                show("Anfang ganz links · " + fmt(keptMs()) + " ausgewählt");
                break;
            case 6:   // Ende: rechter Griff ganz nach rechts
                end = clip.dur;
                show("Ende ganz rechts · " + fmt(keptMs()) + " ausgewählt");
                break;
            case 0:   // Abspielen / Stop
                if (playing) sender.clip("stop", null);
                else sender.clip("play", editJson(start));
                break;
            case 1:   // Schneiden
                cutMode = !cutMode;
                show(cutMode ? "Auf der Wellenform ziehen = Stück herausschneiden" : "Schneiden aus");
                break;
            case 2:   // Nur Stimme
                String v = clip.voice;
                if ("ready".equals(v)) {
                    useVoice = !useVoice;
                    show(useVoice ? "Nur Stimme – Tippen auf Abspielen zum Anhören" : "Originalton");
                } else if ("busy".equals(v)) {
                    show("KI trennt die Stimme noch …");
                } else if ("off".equals(v)) {
                    show("KI-Stimme ist am PC nicht eingerichtet");
                } else {
                    sender.clip("voice", editJson(start));   // nur der gewählte Bereich (schneller)
                    show("error".equals(v) ? "Nochmal versucht – KI trennt die Stimme …"
                            : "KI trennt die Stimme im gewählten Bereich …");
                }
                break;
            case 3:   // Verwerfen (zweimal tippen)
                long now = SystemClock.uptimeMillis();
                if (now < confirmDiscardUntil) {
                    sender.clip("discard", null);
                    confirmDiscardUntil = 0;
                } else {
                    confirmDiscardUntil = now + 2500;
                    show("Nochmal tippen zum Verwerfen");
                }
                break;
            default:  // Speichern
                if (keptMs() < 100) {
                    show("Zu kurz zum Speichern");
                    break;
                }
                sender.clip("save", editJson(start));
                show("Speichere …");
                break;
        }
    }

    // ----------------------------------------------------------------- Zeichnen
    void draw(Canvas c, float dt) {
        if (!active()) return;
        t += dt;
        hintT += dt;
        layout();
        fill.setColor(Colors.BLACK);   // deckend: die Seiten darunter nicht durchscheinen lassen
        c.drawRect(0, 0, W, H, fill);

        // Kopf
        text.setTextSize(24f);
        text.setColor(Colors.TEXT);
        c.drawText("Clip schneiden", M, 46f, text);
        textR.setTextSize(16f);
        textR.setColor(Colors.DIM);
        c.drawText(fmt(keptMs()) + " von " + fmt(clip.dur), W - M, land() ? 44f : 46f, textR);
        drawEdgeButton(c, 5, true, start > 0);
        drawEdgeButton(c, 6, false, end < clip.dur);

        // Wellenform
        rect.set(wave.left - 6f, wave.top - 6f, wave.right + 6f, wave.bottom + 6f);
        fill.setColor(Colors.CARD);
        c.drawRoundRect(rect, 14f, 14f, fill);
        int[] pk = useVoice && clip.vpeaks != null ? clip.vpeaks : clip.peaks;
        int n = pk.length;
        if (bars.length != n * 4) bars = new float[n * 4];
        float mid = wave.centerY(), half = wave.height() / 2f - 6f;
        float bw = wave.width() / Math.max(1, n);
        line.setStrokeCap(Paint.Cap.BUTT);
        line.setStrokeWidth(Math.max(1f, bw * 0.7f));
        // drei Durchgänge: außerhalb (dunkel), behalten (Akzent), herausgeschnitten (rot)
        for (int pass = 0; pass < 3; pass++) {
            int k = 0;
            for (int i = 0; i < n; i++) {
                int ms = (int) ((i + 0.5f) / n * clip.dur);
                boolean inSel = ms >= start && ms <= end;
                boolean cut = inSel && (inCut(ms) || (drag == NEW_CUT && ms >= Math.min(cutFrom, cutTo)
                        && ms <= Math.max(cutFrom, cutTo)));
                int cls = !inSel ? 0 : cut ? 2 : 1;
                if (cls != pass) continue;
                float x = wave.left + (i + 0.5f) * bw;
                float hh = Math.max(1.5f, pk[i] / 100f * half);
                bars[k++] = x;
                bars[k++] = mid - hh;
                bars[k++] = x;
                bars[k++] = mid + hh;
            }
            line.setColor(pass == 0 ? Colors.FAINT : pass == 1 ? cfg.accent : Colors.alpha(Colors.BAD, 0.85f));
            if (k > 0) c.drawLines(bars, 0, k, line);
        }
        line.setStrokeCap(Paint.Cap.ROUND);
        // rote Schnitt-Flächen
        for (int[] cc : cuts) drawCutBox(c, cc[0], cc[1]);
        if (drag == NEW_CUT && cutFrom >= 0) drawCutBox(c, Math.min(cutFrom, cutTo), Math.max(cutFrom, cutTo));
        // Abspielposition
        if (playing && playPos >= 0) {
            float px = xOf(playPos);
            line.setStrokeWidth(2.5f);
            line.setColor(Colors.TEXT);
            c.drawLine(px, wave.top - 4f, px, wave.bottom + 4f, line);
        }
        // Griffe
        drawHandle(c, start, drag == H_START);
        drawHandle(c, end, drag == H_END);

        // Knöpfe
        String voice = clip.voice;
        String vLabel = "ready".equals(voice) ? (useVoice ? "Stimme an" : "Nur Stimme")
                : "busy".equals(voice) ? "KI rechnet" : "error".equals(voice) ? "KI-Fehler" : "Nur Stimme";
        boolean discardArmed = SystemClock.uptimeMillis() < confirmDiscardUntil;
        String[] labels = {playing ? "Stop" : "Abspielen", cutMode ? "Schneiden an" : "Schneiden", vLabel,
                discardArmed ? "Sicher?" : "Verwerfen", "Speichern"};
        for (int i = 0; i < 5; i++) {
            boolean on = (i == 1 && cutMode) || (i == 2 && useVoice);
            int bg = i == 4 ? cfg.accent : on ? Colors.shade(cfg.accent, 0.45f)
                    : i == 3 && discardArmed ? Colors.shade(Colors.BAD, 0.6f) : Colors.TRACK;
            if (i == pressedBtn) bg = Colors.lerp(bg, Colors.TEXT, 0.25f);
            if (i == 2 && "off".equals(voice)) bg = Colors.CARD;
            fill.setColor(bg);
            c.drawRoundRect(btn[i], 16f, 16f, fill);
            if (i == 2 && "busy".equals(voice)) drawSpinner(c, btn[i].left + 18f, btn[i].centerY());
            textC.setTextSize(land() ? 17f : 15f);
            textC.setColor(i == 4 ? (Colors.luma(cfg.accent) > 0.55f ? 0xFF101010 : Colors.TEXT)
                    : (i == 2 && "off".equals(voice)) ? Colors.FAINT : Colors.TEXT);
            c.drawText(fit(labels[i], textC, btn[i].width() - 12f), btn[i].centerX(), btn[i].centerY() + 6f, textC);
        }

        // Hinweis
        if (hintT < 4f) {
            float a = hintT < 3.4f ? 1f : Math.max(0f, 1f - (hintT - 3.4f) / 0.6f);
            text.setTextSize(15f);
            text.setColor(Colors.alpha(Colors.DIM, a));
            float tw = text.measureText(hint);
            c.drawText(hint, (W - tw) / 2f, btn[0].top - 14f, text);
        }
    }

    /** „⇤ Anfang“ / „Ende ⇥“: Strich am Rand + Pfeil dorthin; hervorgehoben, wenn der Griff nicht schon dort ist. */
    private void drawEdgeButton(Canvas c, int i, boolean left, boolean useful) {
        RectF r = btn[i];
        int bg = i == pressedBtn ? Colors.lerp(Colors.TRACK, Colors.TEXT, 0.25f) : Colors.TRACK;
        fill.setColor(bg);
        c.drawRoundRect(r, 14f, 14f, fill);
        int col = useful ? Colors.TEXT : Colors.FAINT;
        float cy = r.centerY(), ix = left ? r.left + 18f : r.right - 18f, dir = left ? -1f : 1f;
        line.setStrokeWidth(2.6f);
        line.setColor(useful ? cfg.accent : Colors.FAINT);
        c.drawLine(ix, cy - 9f, ix, cy + 9f, line);                       // Rand
        c.drawLine(ix - dir * 14f, cy, ix - dir * 3f, cy, line);         // Pfeil zum Rand
        c.drawLine(ix - dir * 3f, cy, ix - dir * 8f, cy - 5f, line);
        c.drawLine(ix - dir * 3f, cy, ix - dir * 8f, cy + 5f, line);
        textC.setTextSize(15f);
        textC.setColor(col);
        c.drawText(left ? "Anfang" : "Ende", r.centerX() + (left ? 10f : -10f), cy + 5f, textC);
    }

    private void drawCutBox(Canvas c, int a, int b) {
        float x0 = xOf(Math.max(start, a)), x1 = xOf(Math.min(end, b));
        if (x1 <= x0) return;
        rect.set(x0, wave.top, x1, wave.bottom);
        fill.setColor(Colors.alpha(Colors.BAD, 0.18f));
        c.drawRect(rect, fill);
        line.setStrokeWidth(1.5f);
        line.setColor(Colors.alpha(Colors.BAD, 0.7f));
        c.drawLine(x0, wave.top, x0, wave.bottom, line);
        c.drawLine(x1, wave.top, x1, wave.bottom, line);
    }

    private void drawHandle(Canvas c, int ms, boolean active) {
        float x = xOf(ms);
        line.setStrokeWidth(active ? 3.5f : 2.5f);
        line.setColor(Colors.TEXT);
        c.drawLine(x, wave.top - 6f, x, wave.bottom + 10f, line);
        fill.setColor(active ? cfg.accent : Colors.TEXT);
        c.drawCircle(x, wave.bottom + 24f, active ? 15f : 12f, fill);
        textC.setTextSize(13f);
        textC.setColor(Colors.DIM);
        float lx = Math.max(wave.left + 18f, Math.min(wave.right - 18f, x));
        c.drawText(fmt(ms), lx, wave.bottom + 56f, textC);
    }

    private void drawSpinner(Canvas c, float cx, float cy) {
        line.setStrokeWidth(2.2f);
        for (int i = 0; i < 6; i++) {
            double ang = t * 4f + i * Math.PI / 3;
            line.setColor(Colors.alpha(Colors.TEXT, 0.3f + 0.7f * (i / 6f)));
            float cs = (float) Math.cos(ang), sn = (float) Math.sin(ang);
            c.drawLine(cx + cs * 3f, cy + sn * 3f, cx + cs * 7f, cy + sn * 7f, line);
        }
    }

    private static String fmt(int ms) {
        return Fmt.d1(ms / 1000.0) + " s";
    }

    private static String fit(String s, Paint p, float maxW) {
        if (p.measureText(s) <= maxW) return s;
        int n = p.breakText(s, true, Math.max(0f, maxW - p.measureText("…")), null);
        return s.substring(0, Math.max(0, n)).trim() + "…";
    }
}
