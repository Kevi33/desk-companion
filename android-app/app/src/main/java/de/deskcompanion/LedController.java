package de.deskcompanion;

import android.os.SystemClock;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;

/**
 * Steuert die transparente RGB-LED-Leiste über {@code /sys/class/leds/{red,green,blue}/brightness}.
 *
 * Eigener Thread mit ~30 Hz, weiche Überblendungen (Gamma-korrigiert). Schreibt
 * nur bei Änderung und frischt den Wert sonst jede Sekunde auf – so gewinnt die
 * App gegen die System-Lade-LED. Ohne Schreibrechte versucht sie einmalig
 * {@code su -c chmod 666 …}; klappt auch das nicht, bleibt die Leiste aus und
 * der Status meldet "keine Rechte" (die Bridge setzt die Rechte zusätzlich per adb).
 */
final class LedController implements Runnable {
    static final String TAG = "DeskLed";

    enum Mode { OFF, ACTIVE, IDLE, WAITING }

    // ---- Eingänge (vom UI-Thread gesetzt) ----
    volatile Mode mode = Mode.OFF;
    volatile boolean enabled = true;
    volatile int maxBrightness = 180;
    volatile String activeMode = "progress";
    volatile String idleMode = "palette";
    volatile boolean alertBlink = true;
    volatile boolean alert;
    volatile boolean night, nightOff = true;
    volatile float progress = Float.NaN;   // laufender Task (NaN = keiner / unbestimmt)
    volatile boolean taskRunning;
    volatile float load;                    // 0..100 (CPU)
    volatile boolean claudeWorking;
    volatile int accent = 0xFFD95B26;
    volatile int[] palette = {0xFFD95B26, 0xFFA8D5F2, 0xFF4A6B82};
    volatile float speed = 1f;
    private volatile long testUntil;

    // ---- Zustand ----
    volatile String status = "init";
    volatile String names = "";
    volatile Boolean rootOk;
    private File fr, fg, fb;
    /** Alle RGB-Zonen der Leiste je {rot, grün, blau} (Xperia U: l-/m-/r-key = links/Mitte/rechts). */
    private File[][] zones = new File[0][];
    private int maxR = 255, maxG = 255, maxB = 255;
    private float cr, cg, cb;
    private int wr = -1, wg = -1, wb = -1;
    private long lastWrite, lastCheck;
    private boolean triedRoot;
    private volatile boolean running;
    private Thread thread;

    void start() {
        if (running) return;
        running = true;
        thread = new Thread(this, "dc-led");
        thread.setPriority(Thread.NORM_PRIORITY - 1);
        thread.start();
    }

    void stop() {
        running = false;
        if (thread != null) thread.interrupt();
    }

    void test() {
        testUntil = SystemClock.elapsedRealtime() + 4000;
    }

    @Override
    public void run() {
        detect();
        long t0 = SystemClock.elapsedRealtime();
        while (running) {
            long now = SystemClock.elapsedRealtime();
            if (now - lastCheck > 10000) {
                lastCheck = now;
                if (fr == null) detect();
                else if (!writable()) {
                    status = "keine Rechte";
                    if (!triedRoot) tryRoot();
                } else status = "ok";
            }
            float t = (now - t0) / 1000f;
            int target = target(t, now);
            float tr = gamma((target >> 16) & 0xFF), tg = gamma((target >> 8) & 0xFF), tb = gamma(target & 0xFF);
            float k = 0.18f;
            cr += (tr - cr) * k;
            cg += (tg - cg) * k;
            cb += (tb - cb) * k;
            write(Math.round(cr), Math.round(cg), Math.round(cb), now);
            try {
                Thread.sleep(33);
            } catch (InterruptedException e) {
                break;
            }
        }
        write(0, 0, 0, SystemClock.elapsedRealtime());
    }

    /** Zielfarbe (0xRRGGBB, bereits mit Maximalhelligkeit skaliert). */
    private int target(float t, long now) {
        if (now < testUntil) {
            int phase = (int) ((testUntil - now) / 1000) % 4;
            int[] seq = {0xFFFFFF, 0x0000FF, 0x00FF00, 0xFF0000};
            return seq[phase];
        }
        if (!enabled || mode == Mode.OFF || (night && nightOff)) return 0;
        float max = maxBrightness / 255f;
        int c;
        float lvl;
        if (alert && alertBlink) {
            float s = 0.5f + 0.5f * (float) Math.sin(t * Math.PI * 2 * 1.4);
            c = accent;
            lvl = 0.15f + 0.85f * s * s;
        } else if (mode == Mode.WAITING) {
            float s = 0.5f + 0.5f * (float) Math.sin(t * Math.PI * 2 * 0.25);
            c = accent;
            lvl = 0.05f + 0.25f * s;
        } else if (mode == Mode.ACTIVE) {
            if ("off".equals(activeMode)) return 0;
            float breathe = 0.5f + 0.5f * (float) Math.sin(t * Math.PI * 2 * 0.8);
            if ("accent".equals(activeMode)) {
                c = accent;
                lvl = claudeWorking || taskRunning ? 0.55f + 0.45f * breathe : 0.8f;
            } else if ("load".equals(activeMode) || !taskRunning) {
                // Last: grün (ruhig) -> orange -> rot (voll)
                float l = Math.max(0f, Math.min(100f, load)) / 100f;
                c = l < 0.5f ? Colors.lerp(0xFF2BE36B, 0xFFFF9A1A, l * 2f) : Colors.lerp(0xFFFF9A1A, 0xFFFF2A1A, (l - 0.5f) * 2f);
                lvl = 0.45f + 0.55f * l;
                if (claudeWorking) lvl = Math.max(lvl, 0.55f + 0.45f * breathe);
            } else if (Float.isNaN(progress)) {
                c = accent; // unbestimmter Task: pulsieren
                lvl = 0.25f + 0.75f * breathe;
            } else {
                c = Colors.progress(progress); // Orange -> Cyan -> Grün
                lvl = 0.6f + 0.4f * breathe;
            }
        } else { // IDLE
            if ("off".equals(idleMode)) return 0;
            if ("accent".equals(idleMode)) {
                c = accent;
                lvl = 0.35f + 0.1f * (float) Math.sin(t * 0.8);
            } else {
                int[] pal = palette;
                float period = 7f / Math.max(0.2f, speed);
                float pos = (t / period) % pal.length;
                int i = (int) pos;
                float f = pos - i;
                f = f * f * (3 - 2 * f);
                c = Colors.lerp(pal[i % pal.length], pal[(i + 1) % pal.length], f);
                lvl = 0.45f;
            }
        }
        int r = (int) (((c >> 16) & 0xFF) * lvl * max);
        int g = (int) (((c >> 8) & 0xFF) * lvl * max);
        int b = (int) ((c & 0xFF) * lvl * max);
        return (r << 16) | (g << 8) | b;
    }

    private static float gamma(int v) {
        float x = v / 255f;
        return (float) Math.pow(x, 2.2) * 255f;
    }

    // ------------------------------------------------------------ sysfs
    private void detect() {
        File base = new File("/sys/class/leds");
        String[] list = base.list();
        if (list == null) {
            status = "nicht gefunden";
            return;
        }
        StringBuilder sb = new StringBuilder();
        for (String n : list) {
            if (sb.length() > 0) sb.append(',');
            sb.append(n);
        }
        names = sb.toString();
        zones = findZones(base, list);
        if (zones.length == 0) {
            fr = fg = fb = null;
            status = "nicht gefunden";
            return;
        }
        fr = zones[0][0];
        fg = zones[0][1];
        fb = zones[0][2];
        maxR = readMax(fr);
        maxG = readMax(fg);
        maxB = readMax(fb);
        Log.i(TAG, "LEDs: " + zones.length + " Zone(n), erste: " + fr + ", " + fg + ", " + fb);
        if (!writable() && !triedRoot) tryRoot();
        status = writable() ? "ok" : "keine Rechte";
    }

    /**
     * Sucht RGB-Dreiergruppen "<präfix>red/green/blue". Tasten-/Lade-LEDs (pwr, button, kbd) nur, wenn es sonst
     * nichts gibt – die Lade-LED gehört dem System.
     */
    private static File[][] findZones(File base, String[] list) {
        java.util.Arrays.sort(list);
        java.util.HashSet<String> all = new java.util.HashSet<String>(java.util.Arrays.asList(list));
        java.util.ArrayList<File[]> good = new java.util.ArrayList<File[]>();
        java.util.ArrayList<File[]> other = new java.util.ArrayList<File[]>();
        for (String n : list) {
            if (!n.endsWith("red")) continue;
            String pre = n.substring(0, n.length() - 3);
            if (pre.length() > 0 && ":-_".indexOf(pre.charAt(pre.length() - 1)) < 0) continue;
            if (!all.contains(pre + "green") || !all.contains(pre + "blue")) continue;
            File[] z = {new File(new File(base, n), "brightness"), new File(new File(base, pre + "green"), "brightness"),
                    new File(new File(base, pre + "blue"), "brightness")};
            String l = pre.toLowerCase();
            boolean sys = l.contains("pwr") || l.contains("power") || l.contains("button") || l.contains("kbd")
                    || l.contains("charg");
            (sys ? other : good).add(z);
        }
        java.util.ArrayList<File[]> use = good.isEmpty() ? other : good;
        return use.toArray(new File[use.size()][]);
    }

    private static int readMax(File brightness) {
        File f = new File(brightness.getParentFile(), "max_brightness");
        FileInputStream in = null;
        try {
            in = new FileInputStream(f);
            byte[] b = new byte[16];
            int n = in.read(b);
            int v = Integer.parseInt(new String(b, 0, Math.max(0, n), "US-ASCII").trim());
            return v > 0 ? v : 255;
        } catch (Exception e) {
            return 255;
        } finally {
            if (in != null) {
                try {
                    in.close();
                } catch (IOException ignored) {
                    // egal
                }
            }
        }
    }

    private boolean writable() {
        if (fr == null) return false;
        for (File[] z : zones) {
            if (!z[0].canWrite() || !z[1].canWrite() || !z[2].canWrite()) return false;
        }
        return true;
    }

    /** Einmaliger Root-Versuch (Superuser-Dialog am Handy). Läuft im LED-Thread, blockiert nur ihn. */
    private void tryRoot() {
        triedRoot = true;
        try {
            Process p = Runtime.getRuntime().exec(new String[]{"su", "-c", "chmod 666 /sys/class/leds/*/brightness"});
            p.waitFor();
            rootOk = p.exitValue() == 0;
            Log.i(TAG, "su chmod -> " + p.exitValue());
        } catch (Exception e) {
            rootOk = Boolean.FALSE;
            Log.i(TAG, "Kein Root verfügbar: " + e.getMessage());
        }
    }

    private void write(int r, int g, int b, long now) {
        if (fr == null) return;
        boolean changed = r != wr || g != wg || b != wb;
        if (!changed && now - lastWrite < 1000) return;
        try {
            for (File[] z : zones) {
                writeOne(z[0], r * maxR / 255);
                writeOne(z[1], g * maxG / 255);
                writeOne(z[2], b * maxB / 255);
            }
            wr = r;
            wg = g;
            wb = b;
            lastWrite = now;
            if (!"ok".equals(status)) status = "ok";
        } catch (IOException e) {
            if (!"keine Rechte".equals(status)) Log.w(TAG, "LED-Schreiben fehlgeschlagen: " + e.getMessage());
            status = "keine Rechte";
            lastWrite = now;
        }
    }

    private static void writeOne(File f, int v) throws IOException {
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(Integer.toString(v).getBytes("US-ASCII"));
        } finally {
            out.close();
        }
    }
}
