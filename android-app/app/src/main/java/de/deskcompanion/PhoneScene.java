package de.deskcompanion;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Environment;
import android.os.StatFs;
import android.os.SystemClock;

import java.io.BufferedReader;
import java.io.FileReader;

/**
 * Wisch-Seite „Dieses Handy“: Werte des Xperia selbst – Akku, CPU, RAM, Speicher, Temperatur,
 * Laufzeit und Verbindung zur Bridge. Liest nur Dateien, die ohne Root lesbar sind
 * ({@code /proc/stat}, {@code /proc/meminfo}, cpufreq) und den Akku-Broadcast; höchstens einmal pro Sekunde
 * und nur, solange die Seite sichtbar ist.
 */
final class PhoneScene {
    private static final int RING_DOTS = 40;
    private static final float M = 14f, GAP = 10f, TOP = 64f, BOTTOM = 30f;

    private final Context ctx;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textR = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textC = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final float[] ringCos = new float[RING_DOTS], ringSin = new float[RING_DOTS];
    private Config cfg = new Config();
    private float W = 854f, H = 480f, t;

    // Messwerte (NaN = unbekannt)
    private long sampledAt, diskAt;
    private boolean charging;
    private float bat = Float.NaN, batTemp = Float.NaN, cpu = Float.NaN, ram = Float.NaN, disk = Float.NaN;
    private final Smooth batS = new Smooth(500), cpuS = new Smooth(500), ramS = new Smooth(500), diskS = new Smooth(500);
    private String batSub = "", cpuSub = "", ramSub = "", diskSub = "", tempStr = "–", voltStr = "";
    private long prevBusy = -1, prevTotal = -1;
    private final String[] infoKey = {"Laufzeit", "Verbindung", "App", "System"};
    private final String[] infoVal = {"", "", "", ""};

    // von außen (Controller/View)
    volatile String transport = "";
    volatile long lastFrameAt;
    volatile float fps;

    PhoneScene(Context ctx) {
        this.ctx = ctx;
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
        infoVal[3] = "Android " + Build.VERSION.RELEASE + " · " + Build.MODEL;
        infoVal[2] = BuildConfig.VERSION_NAME;
    }

    void setConfig(Config c) {
        cfg = c;
    }

    void setSize(float w, float h) {
        W = w;
        H = h;
    }

    // ------------------------------------------------------------- Messen
    private void sample() {
        long now = SystemClock.elapsedRealtime();
        if (now - sampledAt < 1000) return;
        boolean first = sampledAt == 0;
        sampledAt = now;
        readBattery();
        readCpu();
        readRam();
        if (now - diskAt >= 30000 || diskAt == 0) {
            diskAt = now;
            readDisk();
        }
        long up = now / 1000;
        infoVal[0] = up >= 86400 ? (up / 86400) + " d " + (up % 86400) / 3600 + " h"
                : (up / 3600) + " h " + (up % 3600) / 60 + " min";
        long age = lastFrameAt > 0 ? (now - lastFrameAt) / 1000 : -1;
        String tr = "push".equals(transport) ? "USB (Push)" : "poll".equals(transport) ? "USB (Abfrage)" : "–";
        infoVal[1] = age < 0 ? "keine Daten" : age <= 2 ? tr + " · live" : tr + " · vor " + age + " s";
        infoVal[2] = BuildConfig.VERSION_NAME + " · " + Math.round(fps) + " FPS";
        if (first) {
            batS.snap(bat);
            cpuS.snap(cpu);
            ramS.snap(ram);
            diskS.snap(disk);
        } else {
            batS.set(bat);
            cpuS.set(cpu);
            ramS.set(ram);
            diskS.set(disk);
        }
    }

    private void readBattery() {
        Intent b = ctx.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (b == null) return;
        int level = b.getIntExtra(BatteryManager.EXTRA_LEVEL, -1), scale = b.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
        bat = level >= 0 && scale > 0 ? level * 100f / scale : Float.NaN;
        int temp = b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Integer.MIN_VALUE);
        batTemp = temp == Integer.MIN_VALUE ? Float.NaN : temp / 10f;
        tempStr = Float.isNaN(batTemp) ? "–" : Fmt.d1(batTemp) + " °C";
        int mv = b.getIntExtra(BatteryManager.EXTRA_VOLTAGE, -1);
        voltStr = mv > 0 ? "Akku · " + String.format(java.util.Locale.GERMANY, "%.2f V", mv / 1000.0) : "Akku";
        int st = b.getIntExtra(BatteryManager.EXTRA_STATUS, 0), pl = b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0);
        charging = st == BatteryManager.BATTERY_STATUS_CHARGING;
        String src = pl == BatteryManager.BATTERY_PLUGGED_USB ? "USB" : pl == BatteryManager.BATTERY_PLUGGED_AC ? "Netzteil" : "";
        batSub = st == BatteryManager.BATTERY_STATUS_FULL ? "voll" + (src.length() > 0 ? " · " + src : "")
                : st == BatteryManager.BATTERY_STATUS_CHARGING ? "lädt · " + src
                : pl != 0 ? "angesteckt · " + src : "Akkubetrieb";
    }

    private void readCpu() {
        String l = firstLine("/proc/stat");
        if (l != null && l.startsWith("cpu ")) {
            String[] p = l.trim().split("\\s+");
            long total = 0, idle = 0;
            for (int i = 1; i < p.length; i++) {
                long v = parse(p[i]);
                total += v;
                if (i == 4 || i == 5) idle += v;   // idle + iowait
            }
            long busy = total - idle;
            if (prevTotal >= 0 && total > prevTotal) {
                cpu = Math.max(0f, Math.min(100f, (busy - prevBusy) * 100f / (total - prevTotal)));
            }
            prevBusy = busy;
            prevTotal = total;
        }
        StringBuilder sb = new StringBuilder();
        int cores = 0;
        for (int i = 0; i < 4; i++) {
            String f = firstLine("/sys/devices/system/cpu/cpu" + i + "/cpufreq/scaling_cur_freq");
            if (f == null) continue;
            long khz = parse(f.trim());
            if (khz <= 0) continue;
            if (cores++ > 0) sb.append(" / ");
            sb.append(khz / 1000);
        }
        cpuSub = cores > 0 ? sb.append(" MHz").toString() : "";
    }

    private void readRam() {
        long total = -1, free = 0;
        BufferedReader r = null;
        try {
            r = new BufferedReader(new FileReader("/proc/meminfo"), 2048);
            String l;
            while ((l = r.readLine()) != null) {
                if (l.startsWith("MemTotal:")) total = kb(l);
                else if (l.startsWith("MemFree:") || l.startsWith("Buffers:") || l.startsWith("Cached:")) free += kb(l);
            }
        } catch (Exception ignored) {
            // nicht lesbar
        } finally {
            close(r);
        }
        if (total > 0) {
            long used = Math.max(0, total - free);
            ram = used * 100f / total;
            ramSub = used / 1024 + " / " + total / 1024 + " MB";
        }
    }

    private void readDisk() {
        try {
            StatFs s = new StatFs(Environment.getDataDirectory().getPath());
            long bs = s.getBlockSize(), total = (long) s.getBlockCount() * bs, avail = (long) s.getAvailableBlocks() * bs;
            if (total > 0) {
                disk = (total - avail) * 100f / total;
                diskSub = Fmt.d1((total - avail) / 1073741824.0) + " / " + Fmt.d1(total / 1073741824.0) + " GB";
            }
        } catch (Exception ignored) {
            // egal
        }
    }

    // ------------------------------------------------------------ Zeichnen
    void draw(Canvas c, float dt) {
        t += dt;
        sample();
        text.setTextSize(24f);
        text.setColor(Colors.TEXT);
        c.drawText("Dieses Handy", M + 8f, 44f, text);
        textR.setTextSize(15f);
        textR.setColor(Colors.DIM);
        c.drawText("Xperia U · " + Build.MODEL, W - M - 4f, 42f, textR);

        float x0 = M, y0 = TOP, w = W - 2 * M, h = H - TOP - BOTTOM;
        boolean land = W >= H;
        int cols = land ? 3 : 2, rows = land ? 2 : 3;
        float tw = (w - GAP * (cols - 1)) / cols, th = (h - GAP * (rows - 1)) / rows;
        for (int i = 0; i < 6; i++) {
            float x = x0 + (i % cols) * (tw + GAP), y = y0 + (i / cols) * (th + GAP);
            switch (i) {
                case 0:
                    ringTile(c, x, y, tw, th, "AKKU", batSub, batS, batColor(), charging);
                    break;
                case 1:
                    ringTile(c, x, y, tw, th, "CPU", cpuSub, cpuS, color(1), false);
                    break;
                case 2:
                    ringTile(c, x, y, tw, th, "RAM", ramSub, ramS, color(2), false);
                    break;
                case 3:
                    ringTile(c, x, y, tw, th, "SPEICHER", diskSub, diskS, color(0), false);
                    break;
                case 4:
                    tempTile(c, x, y, tw, th);
                    break;
                default:
                    infoTile(c, x, y, tw, th);
                    break;
            }
        }
    }

    private int batColor() {
        if (Float.isNaN(bat)) return Colors.DIM;
        return bat < 15f ? Colors.BAD : bat < 30f ? Colors.WARN : Colors.BATTERY;
    }

    private int color(int i) {
        int[] d = cfg.dots;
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

    private void card(Canvas c, float x, float y, float w, float h) {
        rect.set(x, y, x + w, y + h);
        fill.setColor(Colors.CARD);
        c.drawRoundRect(rect, 14f, 14f, fill);
    }

    /** @param charging Lade-Animation: ein heller Schimmer läuft über den gefüllten Teil des Rings. */
    private void ringTile(Canvas c, float x, float y, float w, float h, String label, String sub, Smooth val, int col,
                          boolean charging) {
        card(c, x, y, w, h);
        text.setTextSize(14f);
        text.setColor(Colors.DIM);
        c.drawText(label, x + 14f, y + 25f, text);
        textR.setTextSize(12f);
        textR.setColor(Colors.FAINT);
        c.drawText(sub, x + w - 14f, y + 25f, textR);
        float cx = x + w / 2f, cy = y + 18f + (h - 18f) / 2f;
        float rr = Math.max(20f, Math.min(w, h - 40f) / 2f - 6f);
        boolean has = val.valid();
        float v = has ? Math.max(0f, Math.min(100f, val.get())) : 0f;
        float lit = v / 100f * RING_DOTS;
        int full = (int) lit;
        float frac = lit - full;
        float dotR = Math.max(2f, rr * 0.075f);
        // Schimmer-Position: wandert in 1,6 s vom Anfang bis zum Füllstand, dann kurze Pause
        float span = Math.max(1f, lit), head = -99f;
        if (charging && has) {
            float ph = (t % 2.2f) / 1.6f;
            if (ph <= 1f) head = ph * (span + 4f) - 2f;
        }
        for (int i = 0; i < RING_DOTS; i++) {
            int dc = i < full ? col : (i == full && has ? Colors.lerp(Colors.TRACK, col, frac) : Colors.TRACK);
            float d = Math.abs(i - head), r = dotR;
            if (d < 3f && i <= full) {
                float k = 1f - d / 3f;
                dc = Colors.lerp(dc, 0xFFFFFFFF, 0.55f * k);
                r = dotR * (1f + 0.35f * k);
            }
            fill.setColor(dc);
            c.drawCircle(cx + ringCos[i] * rr, cy + ringSin[i] * rr, r, fill);
        }
        float size = Math.max(22f, rr * 0.62f);
        textC.setTextSize(size);
        textC.setColor(has ? Colors.TEXT : Colors.FAINT);
        String s = has ? Fmt.i(Math.round(v)) : "–";
        float tw = textC.measureText(s);
        c.drawText(s, cx - (has ? size * 0.16f : 0f), cy + size * 0.36f, textC);
        if (has) {
            text.setTextSize(size * 0.42f);
            text.setColor(Colors.DIM);
            c.drawText("%", cx - size * 0.16f + tw / 2f + 2f, cy + size * 0.36f, text);
        }
    }

    private void tempTile(Canvas c, float x, float y, float w, float h) {
        card(c, x, y, w, h);
        text.setTextSize(14f);
        text.setColor(Colors.DIM);
        c.drawText("TEMPERATUR", x + 14f, y + 25f, text);
        float size = Math.min(54f, Math.min(w * 0.24f, h * 0.3f));
        textC.setTextSize(size);
        int col = Float.isNaN(batTemp) ? Colors.FAINT : batTemp >= 45f ? Colors.BAD : batTemp >= 40f ? Colors.WARN : Colors.TEXT;
        textC.setColor(col);
        float cy = y + h / 2f + size * 0.3f;
        c.drawText(tempStr, x + w / 2f, cy, textC);
        text.setTextSize(13f);
        text.setColor(Colors.FAINT);
        float vw = text.measureText(voltStr);
        c.drawText(voltStr, x + (w - vw) / 2f, Math.min(y + h - 16f, cy + 30f), text);
    }

    private void infoTile(Canvas c, float x, float y, float w, float h) {
        card(c, x, y, w, h);
        text.setTextSize(14f);
        text.setColor(Colors.DIM);
        c.drawText("SYSTEM", x + 14f, y + 25f, text);
        float rowH = Math.min(34f, (h - 44f) / infoKey.length);
        float yy = y + 44f + rowH * 0.5f;
        for (int i = 0; i < infoKey.length; i++) {
            text.setTextSize(12f);
            text.setColor(Colors.FAINT);
            c.drawText(infoKey[i], x + 14f, yy, text);
            textR.setTextSize(Math.min(15f, w * 0.06f));
            textR.setColor(Colors.TEXT);
            String v = infoVal[i];
            float maxW = w - 28f - text.measureText(infoKey[i]) - 10f;
            if (textR.measureText(v) > maxW) {
                int n = textR.breakText(v, true, Math.max(0f, maxW - textR.measureText("…")), null);
                v = v.substring(0, Math.max(0, n)).trim() + "…";
            }
            c.drawText(v, x + w - 14f, yy, textR);
            yy += rowH;
        }
    }

    // ------------------------------------------------------------- Helfer
    private static String firstLine(String path) {
        BufferedReader r = null;
        try {
            r = new BufferedReader(new FileReader(path), 512);
            return r.readLine();
        } catch (Exception e) {
            return null;
        } finally {
            close(r);
        }
    }

    private static long kb(String line) {
        String[] p = line.trim().split("\\s+");
        return p.length >= 2 ? parse(p[1]) : 0;
    }

    private static long parse(String s) {
        try {
            return Long.parseLong(s);
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private static void close(BufferedReader r) {
        if (r == null) return;
        try {
            r.close();
        } catch (Exception ignored) {
            // egal
        }
    }
}
