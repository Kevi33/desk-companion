package de.deskcompanion;

import org.json.JSONArray;
import org.json.JSONObject;

/**
 * Gerätesicht der Konfiguration ("cfg" im Frame). Wird nur mitgeschickt, wenn
 * sich die Revision ändert, und lokal gespeichert, damit Palette & Co. auch
 * ohne Verbindung (z. B. beim Warten auf den PC) stimmen.
 */
final class Config {
    int rev = -1;
    String json = "";

    // Palette
    String paletteId = "terracotta_ice";
    String paletteName = "Terracotta & Ice";
    int[] dots = {0xFFD95B26, 0xFFA8D5F2, 0xFF4A6B82, 0xFF2C353D};
    int[] weights = {3, 4, 4, 2};
    int accent = 0xFFD95B26;

    // Animation
    float speed = 1f;
    int cols = 14, rows = 8;
    float dotSize = 0.40f;
    String idleAnim = "matrix";   // matrix | kugel | formen | wechsel
    int cycleMin = 5;             // "wechsel": Minuten pro Animation
    boolean diagonal = true;
    float density = 0.45f;
    int fps = 60;
    int morphMs = 1000;

    // LED
    boolean ledEnabled = true;
    int ledMax = 180;
    String ledActive = "progress";
    String ledIdle = "palette";
    boolean ledAlertBlink = true;

    // Nacht
    boolean nightLedOff = true;
    float nightBrightness = 0.12f;
    boolean nightMute = true;

    // Display
    float brightness = 0.85f;
    String clock = "24h";
    String orientation = "auto";   // auto (Lagesensor) | quer | hoch
    boolean pace = true;
    int sleepTimeoutS = 15;
    int linkTimeoutS = 10;
    int bootGraceS = 90;
    int dropGraceS = 90;

    // Metriken
    boolean mCpu = true, mGpu = true, mRam = true, mNet = true, mTasks = true, mClaude = true;

    // Ton
    boolean soundAlert = true, soundReset = false;
    int volume = 70;

    // Touch
    String longPress = "none";

    // Wetter-Seite
    boolean weatherOn = true, weatherAnim = true;

    // Einstellungsseite am Handy: Einträge und Werte kommen fertig von der Bridge (device_settings.py)
    JSONArray uiItems;
    JSONObject uiValues;

    static Config parse(JSONObject o) {
        Config c = new Config();
        c.json = o.toString();
        c.rev = o.optInt("rev", -1);
        JSONObject p = o.optJSONObject("palette");
        if (p != null) {
            c.paletteId = p.optString("id", c.paletteId);
            c.paletteName = p.optString("name", c.paletteName);
            JSONArray d = p.optJSONArray("dots");
            if (d != null && d.length() >= 2) {
                int[] dots = new int[d.length()];
                for (int i = 0; i < dots.length; i++) dots[i] = Colors.parse(d.optString(i), 0xFFFFFFFF);
                c.dots = dots;
                int[] w = new int[dots.length];
                JSONArray wa = p.optJSONArray("weights");
                for (int i = 0; i < w.length; i++) w[i] = wa != null && i < wa.length() ? Math.max(0, wa.optInt(i, 1)) : 1;
                c.weights = w;
            }
            c.accent = Colors.parse(p.optString("accent"), c.dots[0]);
        }
        JSONObject a = o.optJSONObject("anim");
        if (a != null) {
            c.speed = (float) clamp(a.optDouble("speed", 1), 0.2, 3);
            c.cols = (int) clamp(a.optInt("cols", 14), 4, 24);
            c.rows = (int) clamp(a.optInt("rows", 8), 3, 14);
            c.dotSize = (float) clamp(a.optDouble("dot_size", 0.4), 0.25, 0.48);
            c.idleAnim = a.optString("idle", "matrix");
            c.cycleMin = (int) clamp(a.optInt("cycle_min", 5), 1, 60);
            c.diagonal = a.optBoolean("diagonal", true);
            c.density = (float) clamp(a.optDouble("density", 0.45), 0, 1);
            c.fps = (int) clamp(a.optInt("fps", 60), 15, 60);
            c.morphMs = (int) clamp(a.optInt("morph_ms", 1000), 300, 3000);
        }
        JSONObject l = o.optJSONObject("led");
        if (l != null) {
            c.ledEnabled = l.optBoolean("enabled", true);
            c.ledMax = (int) clamp(l.optInt("max_brightness", 180), 0, 255);
            c.ledActive = l.optString("active_mode", "progress");
            c.ledIdle = l.optString("idle_mode", "palette");
            c.ledAlertBlink = l.optBoolean("alert_blink", true);
        }
        JSONObject n = o.optJSONObject("night");
        if (n != null) {
            c.nightLedOff = n.optBoolean("led_off", true);
            c.nightBrightness = (float) clamp(n.optDouble("display_brightness", 0.12), 0.02, 1);
            c.nightMute = n.optBoolean("mute", true);
        }
        JSONObject ds = o.optJSONObject("display");
        if (ds != null) {
            c.brightness = (float) clamp(ds.optDouble("brightness", 0.85), 0.05, 1);
            c.clock = ds.optString("clock", "24h");
            c.orientation = ds.optString("orientation", "auto");
            c.pace = ds.optBoolean("pace_marker", true);
            c.sleepTimeoutS = (int) clamp(ds.optInt("sleep_timeout_s", 15), 10, 600);
            c.linkTimeoutS = (int) clamp(ds.optInt("link_timeout_s", 10), 3, 120);
            c.bootGraceS = (int) clamp(ds.optInt("boot_grace_s", 90), 0, 600);
            c.dropGraceS = (int) clamp(ds.optInt("drop_grace_s", 90), 0, 600);
        }
        JSONObject m = o.optJSONObject("metrics");
        if (m != null) {
            c.mCpu = m.optBoolean("cpu", true);
            c.mGpu = m.optBoolean("gpu", true);
            c.mRam = m.optBoolean("ram", true);
            c.mNet = m.optBoolean("net", true);
            c.mTasks = m.optBoolean("tasks", true);
            c.mClaude = m.optBoolean("claude", true);
        }
        JSONObject s = o.optJSONObject("sound");
        if (s != null) {
            c.soundAlert = s.optBoolean("alert", true);
            c.soundReset = s.optBoolean("reset", false);
            c.volume = (int) clamp(s.optInt("volume", 70), 0, 100);
        }
        JSONObject t = o.optJSONObject("touch");
        if (t != null) c.longPress = t.optString("long_press", "none");
        JSONObject wx = o.optJSONObject("weather");
        if (wx != null) {
            c.weatherOn = wx.optBoolean("enabled", true);
            c.weatherAnim = wx.optBoolean("anim", true);
        } else {
            c.weatherOn = false;   // ältere Bridge ohne Wetter: keine leere Seite zeigen
        }
        JSONObject ui = o.optJSONObject("ui");
        if (ui != null) {
            c.uiItems = ui.optJSONArray("items");
            c.uiValues = ui.optJSONObject("v");
        }
        return c;
    }

    /** Palette/Raster unterscheiden sich (Matrix muss neu eingefärbt/aufgebaut werden). */
    boolean sameMatrix(Config o) {
        return o != null && o.cols == cols && o.rows == rows && Math.abs(o.dotSize - dotSize) < 1e-4;
    }

    boolean samePalette(Config o) {
        if (o == null || o.dots.length != dots.length || o.accent != accent) return false;
        for (int i = 0; i < dots.length; i++) {
            if (o.dots[i] != dots[i] || o.weights[i] != weights[i]) return false;
        }
        return true;
    }

    private static double clamp(double v, double lo, double hi) {
        if (Double.isNaN(v)) return lo;
        return Math.max(lo, Math.min(hi, v));
    }
}
