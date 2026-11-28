package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;

import java.util.Calendar;
import java.util.TimeZone;

/**
 * Aktiv-Modus (angelehnt an Clawdmeter): Kopfzeile mit Slime-Maskottchen, Status
 * und Uhr; Punkt-Ringe für CPU/GPU/RAM, Netz-Kachel; Claude-Karten mit
 * Prozent, Balken, Pace-Marker und Reset-Countdown; Task-Fortschritt bzw.
 * Alert-Banner unten. Design-Einheiten 854 × 480 quer (Xperia U = 1:1) bzw. 480 × 854
 * hochkant – dann stehen die vier Kacheln oben und die Claude-Karten darunter.
 *
 * Alle Werte laufen über {@link Smooth} (ValueAnimator) – Zahlen und Balken
 * gleiten, statt zu springen. Pro Frame werden keine Objekte erzeugt (außer
 * gelegentlich ein neuer Text, wenn sich eine angezeigte Zahl ändert).
 */
final class ActiveScene {
    /** Design-Größe: 854 × 480 quer oder 480 × 854 hochkant (siehe {@link #setSize}). */
    float W = 854f, H = 480f;
    private static final int RING_DOTS = 40;
    private static final float M = 14f, GAP = 10f, TILE_W = 200f, TOP = 64f, BOTTOM_H = 58f, P_TILE_H = 200f;
    private static final String[] VERBS = {
            "Grübelt", "Tüftelt", "Werkelt", "Knobelt", "Brütet", "Sinniert", "Jongliert", "Puzzelt",
            "Zaubert", "Schraubt", "Köchelt", "Feilt", "Webt", "Sortiert", "Rechnet", "Schmiedet",
            "Bastelt", "Hext", "Klöppelt", "Denkt nach"};

    // ---- Paints (einmalig) ----
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textR = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textC = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final Path arrow = new Path();
    private final float[] ringCos = new float[RING_DOTS], ringSin = new float[RING_DOTS];
    // Layout: 0..3 = CPU, GPU, RAM, Netz; 4 = Claude-Spalte
    private final float[] boxX = new float[5], boxY = new float[5], boxW = new float[5], boxH = new float[5];
    private final Fit fitStatus = new Fit(), fitAlert = new Fit(), fitProject = new Fit(), fitLabel = new Fit(),
            fitDetail = new Fit();
    private final float[] spark = new float[60 * 4];
    private final double[] netHist = new double[60];
    private int netHistN;
    private long netHistAt;

    // ---- geglättete Werte ----
    final Smooth cpu = new Smooth(500), gpu = new Smooth(500), ram = new Smooth(700), down = new Smooth(500);
    final Smooth sPct = new Smooth(800), wPct = new Smooth(800), spend = new Smooth(800);
    final Smooth sPace = new Smooth(800), wPace = new Smooth(800), fable = new Smooth(800);
    final Smooth task = new Smooth(450);
    final Smooth bottom = new Smooth(380);   // 0 = keine untere Zeile, 1 = Task/Alert sichtbar

    // ---- Zustand ----
    private Frame f;
    private Config cfg = new Config();
    private float alpha = 1f;
    private float t;
    private long clockMs, clockAt;
    private final Calendar cal = Calendar.getInstance(TimeZone.getTimeZone("UTC"));
    private int lastMinute = -1;
    private String clockText = "--:--", dateText = "";
    // Wetter klein in der Kopfzeile (null = aus)
    private Frame.Weather wx;
    private WeatherIcons wxIcons;
    private int lastEs = -1;
    private float hopT = 9f;
    private int verbIdx;
    private float verbT;
    // gecachte Texte
    private int cpuShown = -1, gpuShown = -1, ramShown = -1;
    private String cpuStr = "–", gpuStr = "–", ramStr = "–", netStr = "–", upStr = "", maxStr = "";
    private String cpuSub = "", gpuSub = "", ramSub = "";
    private double netShownAt = -1;
    private String waitingText;
    private String alertHint = "";

    // Maskottchen (3 Slime-Punkte)
    private final NeckPaths mascotNeck = new NeckPaths(7f, 17f, 24);

    ActiveScene() {
        for (int i = 0; i < RING_DOTS; i++) {
            double a = -Math.PI / 2 + i * 2 * Math.PI / RING_DOTS;
            ringCos[i] = (float) Math.cos(a);
            ringSin[i] = (float) Math.sin(a);
        }
        Typeface reg = Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL);
        Typeface bold = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
        text.setTypeface(reg);
        textR.setTypeface(reg);
        textR.setTextAlign(Paint.Align.RIGHT);
        textC.setTypeface(bold);
        textC.setTextAlign(Paint.Align.CENTER);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
        arrow.moveTo(-5f, -3f);
        arrow.lineTo(5f, -3f);
        arrow.lineTo(0f, 4f);
        arrow.close();
        cal.setTimeInMillis(0);
    }

    void setConfig(Config c) {
        cfg = c;
    }

    void setWaiting(String s) {
        waitingText = s;
    }

    void setSize(float w, float h) {
        W = w;
        H = h;
    }

    /** Neuer Frame (UI-Thread): Zielwerte setzen. */
    void onFrame(Frame fr) {
        f = fr;
        clockMs = fr.localMs;
        clockAt = fr.receivedAt;
        cpu.set(fr.cpu);
        gpu.set(fr.gpu);
        ram.set(fr.ram);
        down.set(fr.down < 0 ? Float.NaN : (float) fr.down);
        Frame.Claude c = fr.claude;
        sPct.set(c != null && c.s != null ? c.s.pct : Float.NaN);
        wPct.set(c != null && c.w != null ? c.w.pct : Float.NaN);
        sPace.set(c != null && c.s != null ? c.s.pace : Float.NaN);
        wPace.set(c != null && c.w != null ? c.w.pace : Float.NaN);
        fable.set(c != null && c.fable >= 0 ? c.fable : Float.NaN);
        spend.set(c != null && c.spendPct >= 0 ? c.spendPct : Float.NaN);
        Frame.Task tk = fr.primaryTask();
        task.set(tk == null ? Float.NaN : (Float.isNaN(tk.progress) ? 0f : tk.progress));
        boolean showBottom = fr.alert != null || (cfg.mTasks && tk != null);
        bottom.set(showBottom ? 1f : 0f);
        if (lastEs >= 0 && fr.act.es != lastEs && ("p".equals(fr.act.e) || "b".equals(fr.act.e))) hopT = 0f;
        lastEs = fr.act.es;
        // Netz-Historie (1 Wert/s) für die Mini-Balken
        if (fr.down >= 0 && fr.receivedAt - netHistAt >= 1000) {
            netHistAt = fr.receivedAt;
            System.arraycopy(netHist, 1, netHist, 0, netHist.length - 1);
            netHist[netHist.length - 1] = fr.down;
            netHistN = Math.min(netHist.length, netHistN + 1);
        }
        updateTexts(fr);
        alertHint = "";
        if (fr.alert != null) {
            String h = fr.alert.hint.length() > 0 ? fr.alert.hint : (fr.alert.opened ? "geöffnet" : "Tippen = öffnen");
            if (fr.alert.opened && h.startsWith("Tippen")) h = "geöffnet";
            alertHint = fr.alert.more > 0 ? "+" + fr.alert.more + " · " + h : h;
        }
    }

    private void updateTexts(Frame fr) {
        int c = Float.isNaN(fr.cpu) ? -1 : Math.round(fr.cpu);
        if (c != cpuShown) {
            cpuShown = c;
            cpuStr = c < 0 ? "–" : Fmt.i(c);
        }
        int g = Float.isNaN(fr.gpu) ? -1 : Math.round(fr.gpu);
        if (g != gpuShown) {
            gpuShown = g;
            gpuStr = g < 0 ? "–" : Fmt.i(g);
        }
        int r = Float.isNaN(fr.ram) ? -1 : Math.round(fr.ram);
        if (r != ramShown) {
            ramShown = r;
            ramStr = r < 0 ? "–" : Fmt.i(r);
        }
        if (fr.receivedAt - netShownAt >= 900) {
            netShownAt = fr.receivedAt;
            netStr = Fmt.rate(fr.down);
            upStr = Fmt.rate(fr.up);
            double max = 0;
            for (int i = netHist.length - netHistN; i < netHist.length; i++) max = Math.max(max, netHist[i]);
            maxStr = netHistN > 1 ? "max " + Fmt.rate(max) : "";
            cpuSub = fr.cores > 0 ? fr.cores + " Threads" + (Float.isNaN(fr.cpuTemp) ? "" : " · " + Math.round(fr.cpuTemp) + " °C") : "";
            gpuSub = Float.isNaN(fr.vram) ? (Float.isNaN(fr.gpu) ? "n. v." : "") : Fmt.d1(fr.vram) + " GB";
            ramSub = Float.isNaN(fr.ramUsed) ? "" : Fmt.d1(fr.ramUsed) + " / " + Math.round(fr.ramTotal) + " GB";
        }
    }

    // ================================================================ Zeichnen
    void draw(Canvas c, float a, float dt) {
        alpha = a;
        t += dt;
        hopT += dt;
        verbT += dt;
        if (verbT > 3.6f) {
            verbT = 0f;
            verbIdx = (verbIdx + 1 + (int) (t * 7) % 3) % VERBS.length;
        }
        drawHeader(c);
        float b = bottom.get();
        layout(b);
        ringTile(c, boxX[0], boxY[0], boxW[0], boxH[0], "CPU", cpuSub, cfg.mCpu ? cpu : null, cpuStr, color(0));
        ringTile(c, boxX[1], boxY[1], boxW[1], boxH[1], "GPU", gpuSub, cfg.mGpu ? gpu : null, gpuStr, color(1));
        ringTile(c, boxX[2], boxY[2], boxW[2], boxH[2], "RAM", ramSub, cfg.mRam ? ram : null, ramStr, color(2));
        netTile(c, boxX[3], boxY[3], boxW[3], boxH[3]);
        claudeColumn(c, boxX[4], boxY[4], boxW[4], boxH[4]);
        if (b > 0.02f) drawBottom(c, M, H - M - BOTTOM_H * b, W - 2 * M, BOTTOM_H, b);
    }

    /**
     * Kachel-Rechtecke: quer 2 × 2 Kacheln links und die Claude-Spalte rechts,
     * hochkant 2 × 2 Kacheln oben und die Claude-Karten darunter über die volle Breite.
     */
    private void layout(float b) {
        float gridBottom = H - M - b * (BOTTOM_H + GAP);
        if (W >= H) {
            float rowH = (gridBottom - TOP - GAP) / 2f;
            float x1 = M + TILE_W + GAP, xc = M + 2 * (TILE_W + GAP), y1 = TOP + rowH + GAP;
            box(0, M, TOP, TILE_W, rowH);
            box(1, x1, TOP, TILE_W, rowH);
            box(2, M, y1, TILE_W, rowH);
            box(3, x1, y1, TILE_W, rowH);
            box(4, xc, TOP, W - M - xc, gridBottom - TOP);
        } else {
            float w2 = (W - 2 * M - GAP) / 2f, x1 = M + w2 + GAP;
            float y1 = TOP + P_TILE_H + GAP, yc = y1 + P_TILE_H + GAP;
            box(0, M, TOP, w2, P_TILE_H);
            box(1, x1, TOP, w2, P_TILE_H);
            box(2, M, y1, w2, P_TILE_H);
            box(3, x1, y1, w2, P_TILE_H);
            box(4, M, yc, W - 2 * M, gridBottom - yc);
        }
    }

    private void box(int i, float x, float y, float w, float h) {
        boxX[i] = x;
        boxY[i] = y;
        boxW[i] = w;
        boxH[i] = h;
    }

    /** Kürzt Text mit "…" auf eine Breite und merkt sich das Ergebnis (keine Objekte pro Frame). */
    private static final class Fit {
        private String in, pre, out;
        private float width = -1f, size;

        String get(String s, Paint p, float maxW) {
            return get("", s, p, maxW);
        }

        String get(String prefix, String s, Paint p, float maxW) {
            if (s.equals(in) && prefix.equals(pre) && Math.abs(maxW - width) < 0.5f && p.getTextSize() == size) {
                return out;
            }
            in = s;
            pre = prefix;
            width = maxW;
            size = p.getTextSize();
            String full = prefix + s;
            if (p.measureText(full) <= maxW) return out = full;
            float ell = p.measureText("…");
            int n = maxW > ell ? p.breakText(full, true, maxW - ell, null) : 0;
            return out = n <= prefix.length() ? "" : full.substring(0, n).trim() + "…";
        }
    }

    private int color(int i) {
        int[] d = cfg.dots;
        // dunkle Palettenfarben (Hintergrundpunkte) für Ringe überspringen
        int found = 0;
        for (int k = 0; k < d.length * 2; k++) {
            int col = d[k % d.length];
            if (Colors.luma(col) > 0.22f || k >= d.length) {
                if (found == i) return col;
                found++;
            }
        }
        return d[i % d.length];
    }

    /** Globale Ausblendung (Morph). Auf Schwarz = Abdunkeln: deckend, keine Überlagerungs-Säume. */
    private int a(int col) {
        return alpha >= 1f ? col : Colors.shade(col, alpha);
    }

    private void card(Canvas c, float x, float y, float w, float h) {
        rect.set(x, y, x + w, y + h);
        fill.setColor(a(Colors.CARD));
        c.drawRoundRect(rect, 14f, 14f, fill);
    }

    // ------------------------------------------------------------ Kopfzeile
    void setWeather(Frame.Weather w) {
        wx = w;
        if (w != null && wxIcons == null) wxIcons = new WeatherIcons();
    }

    private void drawHeader(Canvas c) {
        drawMascot(c, 22f, 34f);
        // Uhr + Datum (PC-Zeit) – entfällt, wenn ohnehin die große Uhr steht
        updateClock();
        float right = W - M;
        if (!"off".equals(cfg.clock) && !bigClockShown()) {
            textR.setTextSize(30f);
            textR.setColor(a(Colors.TEXT));
            c.drawText(clockText, W - M - 4f, 45f, textR);
            float cw = textR.measureText(clockText);
            textR.setTextSize(15f);
            textR.setColor(a(Colors.DIM));
            c.drawText(dateText, W - M - 16f - cw, 43f, textR);
            right = W - M - 16f - cw - textR.measureText(dateText) - 14f;
        }
        // Wetter: Symbol + Temperatur links neben Datum/Uhr
        Frame.Weather w = wx;
        if (w != null && !Float.isNaN(w.t) && wxIcons != null) {
            String tv = Math.round(w.t) + "°";
            textR.setTextSize(19f);
            textR.setColor(a(Colors.TEXT));
            float x = right - 4f;
            c.drawText(tv, x, 42f, textR);
            float tw = textR.measureText(tv);
            wxIcons.draw(c, x - tw - 16f, 35f, 11f, w.code, w.day, alpha);
            right = x - tw - 34f;
        }
        // Status mit Spinner (hochkant gekürzt, damit er nicht in die Uhr läuft)
        boolean alertOn = f != null && f.alert != null;
        boolean working = f != null && f.act.working;
        int col = alertOn || working ? cfg.accent : Colors.DIM;
        drawSpinner(c, 86f, 34f, col, working ? 2.2f + f.act.a : 0.6f);
        text.setTextSize(17f);
        text.setColor(a(alertOn ? Colors.TEXT : (working ? cfg.accent : Colors.DIM)));
        c.drawText(fitStatus.get(statusText(), text, right - 100f), 100f, 40f, text);
    }

    private boolean bigClockShown() {
        return !cfg.mClaude || f == null || f.claude == null || !f.claude.ok;
    }

    private String statusText() {
        if (waitingText != null) return waitingText;
        if (f == null) return "Verbinde …";
        if (f.alert != null) return f.alert.text + (f.alert.project.length() > 0 ? " · " + f.alert.project : "");
        if (f.act.working) return VERBS[verbIdx] + " …" + (f.act.project.length() > 0 ? "  " + f.act.project : "");
        if (f.hasRunningTask()) return "Task läuft";
        if ("cpu".equals(f.why)) return "Hohe CPU-Last";
        if ("gpu".equals(f.why)) return "GPU arbeitet";
        if ("net".equals(f.why)) return "Download läuft";
        if (f.claude != null && f.claude.stale) return "Claude-Daten veraltet";
        return "Verbunden";
    }

    private void updateClock() {
        long now = clockMs + (android.os.SystemClock.elapsedRealtime() - clockAt);
        if (clockMs == 0) return;
        cal.setTimeInMillis(now);
        int minute = cal.get(Calendar.HOUR_OF_DAY) * 60 + cal.get(Calendar.MINUTE);
        if (minute == lastMinute) return;
        lastMinute = minute;
        int h = cal.get(Calendar.HOUR_OF_DAY), m = cal.get(Calendar.MINUTE);
        if ("12h".equals(cfg.clock)) {
            int h12 = h % 12 == 0 ? 12 : h % 12;
            clockText = h12 + ":" + Fmt.two(m) + (h < 12 ? " AM" : " PM");
        } else {
            clockText = Fmt.two(h) + ":" + Fmt.two(m);
        }
        dateText = Fmt.WEEKDAYS[cal.get(Calendar.DAY_OF_WEEK) - 1] + " " + cal.get(Calendar.DAY_OF_MONTH) + "."
                + (cal.get(Calendar.MONTH) + 1) + ".";
    }

    private void drawSpinner(Canvas c, float cx, float cy, int col, float speed) {
        line.setStrokeWidth(2.2f);
        float rot = t * speed;
        for (int i = 0; i < 6; i++) {
            double ang = rot + i * Math.PI / 3;
            float pulse = 0.45f + 0.55f * (0.5f + 0.5f * (float) Math.sin(t * 3f + i));
            float r0 = 2.5f, r1 = 7.5f;
            line.setColor(a(Colors.alpha(col, pulse)));
            float cs = (float) Math.cos(ang), sn = (float) Math.sin(ang);
            c.drawLine(cx + cs * r0, cy + sn * r0, cx + cs * r1, cy + sn * r1, line);
        }
    }

    /** Drei Slime-Punkte: atmen je nach Claude-Aktivität, hüpfen bei neuem Prompt. */
    private void drawMascot(Canvas c, float x, float y) {
        int act = f != null ? f.act.a : 0;
        boolean alertOn = f != null && f.alert != null;
        float w = alertOn ? 6f : 1.2f + act * 1.1f;
        float hop = hopT < 0.55f ? (float) Math.sin(hopT / 0.55f * Math.PI) * 9f : 0f;
        float s01 = 0.55f + 0.4f * (float) Math.sin(t * w);
        float s12 = 0.55f + 0.4f * (float) Math.sin(t * w + 2.1f);
        int c0 = alertOn ? cfg.accent : cfg.dots[0];
        int c1 = alertOn ? cfg.accent : cfg.dots[Math.min(1, cfg.dots.length - 1)];
        float yy = y - hop;
        fill.setColor(a(c0));
        neck(c, x, yy, s01);
        fill.setColor(a(c1));
        neck(c, x + 17f, yy, s12);
        fill.setColor(a(c0));
        c.drawCircle(x, yy, 7f, fill);
        c.drawCircle(x + 17f, yy, 7f, fill);
        fill.setColor(a(c1));
        c.drawCircle(x + 34f, yy, 7f, fill);
    }

    private void neck(Canvas c, float x, float y, float v) {
        Path p = mascotNeck.get(v);
        if (p == null) return;
        c.save();
        c.translate(x, y);
        c.drawPath(p, fill);
        c.restore();
    }

    // ------------------------------------------------------------ Kacheln
    private void ringTile(Canvas c, float x, float y, float w, float h, String label, String sub, Smooth val,
                          String valText, int col) {
        card(c, x, y, w, h);
        text.setTextSize(14f);
        text.setColor(a(Colors.DIM));
        c.drawText(label, x + 14f, y + 25f, text);
        textR.setTextSize(12f);
        textR.setColor(a(Colors.FAINT));
        c.drawText(val == null ? "aus" : sub, x + w - 14f, y + 25f, textR);
        float cx = x + w / 2f, cy = y + 18f + (h - 18f) / 2f;
        float rr = Math.min(w, h - 40f) / 2f - 6f;
        if (rr < 20f) rr = 20f;
        boolean has = val != null && val.valid();
        float v = has ? Math.max(0f, Math.min(100f, val.get())) : 0f;
        float lit = v / 100f * RING_DOTS;
        int full = (int) lit;
        float frac = lit - full;
        float dotR = Math.max(2f, rr * 0.075f);
        boolean hot = has && v >= 90f;
        float pulse = hot ? 0.75f + 0.25f * (float) Math.sin(t * 6f) : 1f;
        for (int i = 0; i < RING_DOTS; i++) {
            int dc;
            float r = dotR;
            if (i < full) {
                dc = Colors.alpha(col, pulse);
                if (i == full - 1 && frac < 0.05f) r = dotR * 1.35f;
            } else if (i == full && has) {
                dc = Colors.lerp(Colors.TRACK, col, frac);
                r = dotR * (1f + 0.35f * frac);
            } else {
                dc = Colors.TRACK;
            }
            fill.setColor(a(dc));
            float px = cx + ringCos[i] * rr, py = cy + ringSin[i] * rr;
            if (r == dotR) {
                c.drawCircle(px, py, dotR, fill);
            } else {
                c.save();
                c.translate(px, py);
                c.scale(r / dotR, r / dotR);
                c.drawCircle(0, 0, dotR, fill);
                c.restore();
            }
        }
        // Wert
        float size = Math.max(22f, rr * 0.62f);
        textC.setTextSize(size);
        textC.setColor(a(has ? Colors.TEXT : Colors.FAINT));
        String s = has ? valText : "–";
        float tw = textC.measureText(s);
        c.drawText(s, cx - (has ? size * 0.16f : 0f), cy + size * 0.36f, textC);
        if (has) {
            text.setTextSize(size * 0.42f);
            text.setColor(a(Colors.DIM));
            c.drawText("%", cx - size * 0.16f + tw / 2f + 2f, cy + size * 0.36f, text);
        }
    }

    private void netTile(Canvas c, float x, float y, float w, float h) {
        card(c, x, y, w, h);
        text.setTextSize(14f);
        text.setColor(a(Colors.DIM));
        c.drawText("NETZ", x + 14f, y + 25f, text);
        textR.setTextSize(12f);
        textR.setColor(a(Colors.FAINT));
        c.drawText(cfg.mNet ? maxStr : "aus", x + w - 14f, y + 25f, textR);
        if (!cfg.mNet) return;
        int col = color(2);
        // Download groß
        fill.setColor(a(col));
        c.save();
        c.translate(x + 22f, y + 56f);
        c.drawPath(arrow, fill);
        c.restore();
        text.setTextSize(Math.min(30f, h * 0.17f));
        text.setColor(a(Colors.TEXT));
        c.drawText(netStr, x + 34f, y + 66f, text);
        // Upload klein
        text.setTextSize(13f);
        text.setColor(a(Colors.DIM));
        c.save();
        c.translate(x + 22f, y + 86f);
        c.rotate(180f);
        c.scale(0.8f, 0.8f);
        fill.setColor(a(Colors.DIM));
        c.drawPath(arrow, fill);
        c.restore();
        c.drawText(upStr, x + 34f, y + 91f, text);
        // Mini-Balken der letzten 60 s
        float bx = x + 14f, bw = w - 28f, by = y + h - 14f, bh = Math.max(14f, h - 118f);
        double max = 1;
        for (int i = 0; i < netHist.length; i++) max = Math.max(max, netHist[i]);
        int k = 0;
        float step = bw / netHist.length;
        for (int i = 0; i < netHist.length; i++) {
            float hh = (float) (netHist[i] / max) * bh;
            if (hh < 1f) hh = 1f;
            float px = bx + i * step + step / 2f;
            spark[k++] = px;
            spark[k++] = by;
            spark[k++] = px;
            spark[k++] = by - hh;
        }
        line.setStrokeWidth(Math.max(1.5f, step * 0.6f));
        line.setStrokeCap(Paint.Cap.BUTT);
        line.setColor(a(Colors.alpha(col, 0.8f)));
        c.drawLines(spark, 0, k, line);
        line.setStrokeCap(Paint.Cap.ROUND);
    }

    // ------------------------------------------------------------ Claude
    private void claudeColumn(Canvas c, float x, float y, float w, float h) {
        Frame.Claude cl = f != null ? f.claude : null;
        if (!cfg.mClaude || cl == null) {
            bigClock(c, x, y, w, h, null);
            return;
        }
        if (!cl.ok) {
            // Ohne Claude-Daten: große Uhr statt leerer Karte, Hinweis klein darunter
            bigClock(c, x, y, w, h, "Claude: " + stateTitle(cl.state));
            return;
        }
        float a0 = alpha;
        if (cl.stale) alpha = a0 * 0.5f;
        float gap = GAP, half = (h - gap) / 2f;
        if ("ent".equals(cl.acct)) {
            limitCard(c, x, y, w, h, "Ausgaben", spend, null, null, -1, "Reset " + cl.spendReset, false);
        } else if ("week".equals(cl.acct)) {
            limitCard(c, x, y, w, h, "Woche", wPct, wPace, fable, cl.w != null ? cl.w.resetMin : -1, null, true);
        } else {
            if (cl.s != null) {
                limitCard(c, x, y, w, half, "Sitzung", sPct, sPace, null, cl.s.resetMin, null, true);
            } else {
                card(c, x, y, w, half);
                pill(c, x + w - 18f, y + 22f, "Sitzung");
                text.setTextSize(40f);
                text.setColor(a(Colors.FAINT));
                c.drawText("–", x + 18f, y + 62f, text);
                text.setTextSize(15f);
                text.setColor(a(Colors.DIM));
                c.drawText("Kein aktives 5-h-Fenster", x + 18f, y + half - 22f, text);
            }
            limitCard(c, x, y + half + gap, w, half, "Woche", wPct, wPace, fable,
                    cl.w != null ? cl.w.resetMin : -1, null, true);
        }
        if (cl.stale) {
            alpha = a0;
            textR.setTextSize(12f);
            textR.setColor(a(Colors.WARN));
            c.drawText("veraltet", x + w - 18f, y + h - 10f, textR);
        }
    }

    private void limitCard(Canvas c, float x, float y, float w, float h, String title, Smooth pct, Smooth pace,
                           Smooth fab, int resetMin, String resetText, boolean usePace) {
        card(c, x, y, w, h);
        boolean has = pct.valid();
        float v = has ? pct.get() : 0f;
        float big = Math.min(46f, h * 0.3f);
        text.setTextSize(big);
        text.setColor(a(Colors.TEXT));
        String num = has ? Fmt.i(Math.round(v)) : "–";
        c.drawText(num, x + 18f, y + 14f + big, text);
        float nw = text.measureText(num);
        text.setTextSize(big * 0.5f);
        text.setColor(a(Colors.DIM));
        c.drawText("%", x + 21f + nw, y + 14f + big, text);
        pill(c, x + w - 18f, y + 20f, title);
        // Balken
        float bx = x + 18f, bw = w - 36f, bh = 12f;
        float by = y + h - 50f;
        rect.set(bx, by, bx + bw, by + bh);
        fill.setColor(a(Colors.TRACK));
        c.drawRoundRect(rect, 6f, 6f, fill);
        boolean paceOn = usePace && cfg.pace && pace != null && pace.valid();
        float pv = paceOn ? pace.get() : Float.NaN;
        int col = barColor(v, pv);
        float fw = bw * Math.min(100f, v) / 100f;
        if (has && fw > 0.5f) {
            // Balken immer in Claude-Orange, erst am Limit rot; die Ampelfarbe bleibt beim Text "im Plan"/"voraus"
            fill.setColor(a(v >= 100f ? Colors.BAD : Colors.CLAUDE));
            bar(c, bx, by, fw, bh);
        }
        if (fab != null && fab.valid() && fab.get() > 0.5f && fw > bh) {
            float stripW = Math.min(fw, bw * Math.min(100f, fab.get()) / 100f * 0.5f);
            if (stripW > 2f) {
                fill.setColor(a(Colors.FABLE));
                bar(c, bx, by, stripW, bh);
            }
        }
        if (paceOn) {
            float px = bx + bw * Math.min(100f, pv) / 100f;
            fill.setColor(a(Colors.alpha(Colors.TEXT, 0.85f)));
            c.drawRect(px - 1f, by - 4f, px + 1f, by + bh + 4f, fill);
        }
        text.setTextSize(15f);
        text.setColor(a(Colors.DIM));
        c.drawText(resetText != null ? resetText : "Reset in " + Fmt.reset(resetMin), bx, y + h - 16f, text);
        if (paceOn && has) {
            String verdict = v >= 100f ? "am Limit" : (v > pv + 1f ? "voraus" : "im Plan");
            textR.setTextSize(14f);
            textR.setColor(a(col));
            c.drawText(verdict, x + w - 18f, y + h - 16f, textR);
        }
    }

    private int barColor(float pct, float pace) {
        if (pct >= 100f) return Colors.BAD;
        if (!Float.isNaN(pace)) return pct > pace + 1f ? Colors.WARN : Colors.GOOD;
        return pct >= 80f ? Colors.BAD : (pct >= 50f ? Colors.WARN : Colors.GOOD);
    }

    /** Abgerundeter Balken aus Rechteck + zwei Kreisen (kein Shape-Cache-Durchsatz beim Animieren). */
    private void bar(Canvas c, float x, float y, float w, float h) {
        float r = h / 2f;
        if (w <= h) {
            float s = w / h;
            c.save();
            c.translate(x + w / 2f, y + r);
            c.scale(s, 1f);
            c.drawCircle(0, 0, r, fill);
            c.restore();
            return;
        }
        c.drawRect(x + r, y, x + w - r, y + h, fill);
        c.drawCircle(x + r, y + r, r, fill);
        c.drawCircle(x + w - r, y + r, r, fill);
    }

    private void pill(Canvas c, float right, float top, String s) {
        text.setTextSize(14f);
        float tw = text.measureText(s);
        rect.set(right - tw - 24f, top, right, top + 26f);
        fill.setColor(a(0xFF262626));
        c.drawRoundRect(rect, 13f, 13f, fill);
        text.setColor(a(Colors.TEXT));
        c.drawText(s, right - tw - 12f, top + 18f, text);
    }

    private void bigClock(Canvas c, float x, float y, float w, float h, String footer) {
        card(c, x, y, w, h);
        updateClock();
        float size = Math.min(96f, h * 0.36f);
        float cy = y + h / 2f - (footer != null ? 10f : 0f);
        textC.setTextSize(size);
        textC.setColor(a(Colors.TEXT));
        c.drawText(clockText, x + w / 2f, cy + size * 0.3f, textC);
        textC.setTextSize(18f);
        textC.setColor(a(Colors.DIM));
        c.drawText(dateText, x + w / 2f, cy + size * 0.3f + 40f, textC);
        if (footer != null) {
            text.setTextSize(14f);
            text.setColor(a(Colors.FAINT));
            c.drawText(footer, x + 18f, y + h - 16f, text);
        }
    }

    private static String stateTitle(String s) {
        if ("no_token".equals(s) || "no_login".equals(s)) return "Nicht angemeldet";
        if ("expired".equals(s)) return "Anmeldung abgelaufen";
        if ("throttled".equals(s)) return "Pausiert (Limit der Abfragen)";
        if ("offline".equals(s)) return "Keine Verbindung";
        if ("waiting".equals(s)) return "Warte auf erste Abfrage";
        if ("disabled".equals(s)) return "Deaktiviert";
        return "Keine Daten";
    }

    // ------------------------------------------------------------ untere Zeile
    private void drawBottom(Canvas c, float x, float y, float w, float h, float vis) {
        float a0 = alpha;
        alpha = a0 * Math.min(1f, vis * 1.4f);
        if (f != null && f.alert != null) {
            // angetippt: ruhig und gedämpft, bis die Bridge den Alert als erledigt meldet
            boolean opened = f.alert.opened;
            float pulse = opened ? 0.45f : 0.82f + 0.18f * (float) Math.sin(t * 5f);
            rect.set(x, y, x + w, y + h);
            fill.setColor(a(Colors.alpha(cfg.accent, pulse)));
            c.drawRoundRect(rect, 14f, 14f, fill);
            int fg = !opened && Colors.luma(cfg.accent) > 0.6f ? 0xFF111111 : 0xFFFFFFFF;
            Typeface tf = text.getTypeface();
            text.setTypeface(textC.getTypeface());
            textR.setTextSize(13f);
            textR.setColor(a(Colors.alpha(fg, 0.7f)));
            c.drawText(alertHint, x + w - 18f, y + 35f, textR);
            float room = w - 18f - textR.measureText(alertHint) - 14f;
            text.setTextSize(22f);
            text.setColor(a(fg));
            String at = fitAlert.get(f.alert.text, text, room - 20f);
            c.drawText(at, x + 20f, y + 37f, text);
            float tw = text.measureText(at);
            text.setTypeface(tf);
            if (f.alert.project.length() > 0) {
                text.setTextSize(16f);
                text.setColor(a(Colors.alpha(fg, 0.8f)));
                String pj = fitProject.get("· ", f.alert.project, text, room - 30f - tw);
                if (pj.length() > 0) c.drawText(pj, x + 30f + tw, y + 36f, text);
            }
        } else {
            Frame.Task tk = f != null ? f.primaryTask() : null;
            if (tk != null) drawTask(c, x, y, w, h, tk);
        }
        alpha = a0;
    }

    private void drawTask(Canvas c, float x, float y, float w, float h, Frame.Task tk) {
        card(c, x, y, w, h);
        boolean indet = Float.isNaN(tk.progress) && "running".equals(tk.state);
        float p = task.valid() ? task.get() : 0f;
        int col = "error".equals(tk.state) ? Colors.BAD : (indet ? cfg.accent : Colors.progress(p));
        // rechts Prozent und Restzeit, links Name und Detail (gekürzt, falls zu lang)
        textR.setTextSize(20f);
        textR.setColor(a(Colors.TEXT));
        String pt = indet ? "läuft" : Fmt.i(Math.round(p)) + " %";
        c.drawText(pt, x + w - 16f, y + 25f, textR);
        float right = x + w - 28f - textR.measureText(pt);
        if (tk.eta >= 0 && !indet) {
            textR.setTextSize(13f);
            textR.setColor(a(Colors.DIM));
            String eta = "noch " + Fmt.eta(tk.eta);
            c.drawText(eta, right, y + 24f, textR);
            right -= textR.measureText(eta) + 12f;
        }
        text.setTextSize(16f);
        text.setColor(a(Colors.TEXT));
        String label = fitLabel.get(tk.label.length() > 0 ? tk.label : tk.id, text, right - x - 16f);
        c.drawText(label, x + 16f, y + 23f, text);
        float lw = text.measureText(label);
        String detail = "error".equals(tk.state) ? "Fehler" : ("done".equals(tk.state) ? "fertig" : tk.detail);
        float room = right - x - 28f - lw;
        if (detail.length() > 0 && room > 30f) {
            text.setTextSize(13f);
            text.setColor(a(Colors.DIM));
            c.drawText(fitDetail.get(detail, text, room), x + 28f + lw, y + 23f, text);
        }
        if (f.tasksTotal > 1) {
            textR.setTextSize(13f);
            textR.setColor(a(Colors.FAINT));
            c.drawText("+" + (f.tasksTotal - 1), x + w - 16f, y + h - 6f, textR);
        }
        float bx = x + 16f, bw = w - 32f - (f.tasksTotal > 1 ? 22f : 0f), by = y + 36f, bh = 9f;
        rect.set(bx, by, bx + bw, by + bh);
        fill.setColor(a(Colors.TRACK));
        c.drawRoundRect(rect, 4.5f, 4.5f, fill);
        fill.setColor(a(col));
        if (indet) {
            float seg = bw * 0.24f;
            float u = (float) (0.5 + 0.5 * Math.sin(t * 2.2));
            bar(c, bx + (bw - seg) * u, by, seg, bh);
        } else if (p > 0.2f) {
            bar(c, bx, by, bw * Math.min(100f, p) / 100f, bh);
        }
    }

    // ------------------------------------------------------------ Morph-Anker
    /**
     * Liefert n Startpunkte für den Morph in die Matrix: die Punkte der Ringe,
     * Stützstellen auf den Balken und die Netz-Balken – mit ihren aktuellen Farben.
     * Die Zuordnung erfolgt von links nach rechts, damit die Punkte "abfließen".
     */
    void anchors(float[] ax, float[] ay, float[] ar, int[] acol, int[] order, int n) {
        layout(bottom.get());
        int cap = RING_DOTS * 3 + 24 + 24 + 12;
        float[] px = new float[cap], py = new float[cap], pr = new float[cap];
        int[] pc = new int[cap];
        int k = 0;
        Smooth[] vals = {cpu, gpu, ram};
        for (int r = 0; r < 3; r++) {
            float cx = boxX[r] + boxW[r] / 2f, cy = boxY[r] + 18f + (boxH[r] - 18f) / 2f;
            float rr = Math.max(20f, Math.min(boxW[r], boxH[r] - 40f) / 2f - 6f);
            float v = vals[r].valid() ? vals[r].get() : 0f;
            int lit = (int) (v / 100f * RING_DOTS);
            for (int i = 0; i < RING_DOTS; i++) {
                px[k] = cx + ringCos[i] * rr;
                py[k] = cy + ringSin[i] * rr;
                pr[k] = Math.max(2f, rr * 0.075f);
                pc[k++] = i < lit ? color(r) : Colors.TRACK;
            }
        }
        float xc = boxX[4], wc = boxW[4], half = (boxH[4] - GAP) / 2f;
        float[] barY = {boxY[4] + half - 44f, boxY[4] + half + GAP + half - 44f};
        Smooth[] bars = {sPct, wPct};
        for (int bi = 0; bi < 2; bi++) {
            float v = bars[bi].valid() ? bars[bi].get() : 0f;
            for (int i = 0; i < 12; i++) {
                float fx = (i + 0.5f) / 12f;
                px[k] = xc + 18f + (wc - 36f) * fx;
                py[k] = barY[bi];
                pr[k] = 6f;
                pc[k++] = fx * 100f <= v ? barColor(v, Float.NaN) : Colors.TRACK;
            }
        }
        float nx = boxX[3], ny = boxY[3], nw = boxW[3], nh = boxH[3];
        for (int i = 0; i < 24; i++) {
            px[k] = nx + 14f + (nw - 28f) * (i + 0.5f) / 24f;
            py[k] = ny + nh - 20f;
            pr[k] = 2.5f;
            pc[k++] = color(2);
        }
        for (int i = 0; i < 12; i++) {
            px[k] = nx + 34f + i * 9f;
            py[k] = ny + 58f;
            pr[k] = 3f;
            pc[k++] = Colors.TEXT;
        }
        // nach x sortierte Reihenfolge der Anker (einfaches Insertion-Sort, einmal pro Morph)
        int[] ord = new int[k];
        for (int i = 0; i < k; i++) ord[i] = i;
        for (int i = 1; i < k; i++) {
            int v = ord[i];
            int j = i - 1;
            while (j >= 0 && px[ord[j]] > px[v]) {
                ord[j + 1] = ord[j];
                j--;
            }
            ord[j + 1] = v;
        }
        // r-ter Matrix-Punkt (nach x sortiert) bekommt den r-ten Anker (nach x sortiert)
        for (int r = 0; r < n; r++) {
            int dst = order[r];
            int src = ord[Math.min(k - 1, (int) ((float) r / n * k))];
            ax[dst] = px[src];
            ay[dst] = py[src];
            ar[dst] = pr[src];
            acol[dst] = pc[src];
        }
    }
}
