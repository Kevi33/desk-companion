package de.deskcompanion;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Ein Datenpaket der Bridge (GET /stats bzw. Push-Zeile), fertig geparst. Unveränderlich nach parse(). */
final class Frame {
    long seq;
    long serverMs;      // t  – Epoch-ms der Bridge
    long localMs;       // lt – lokale PC-Zeit als "UTC"-Epoch (für die Uhr)
    long receivedAt;    // SystemClock.elapsedRealtime() beim Empfang
    boolean idle;
    String why = "";
    boolean night;

    float cpu = Float.NaN, ram = Float.NaN, gpu = Float.NaN;
    float ramUsed = Float.NaN, ramTotal = Float.NaN, vram = Float.NaN, cpuTemp = Float.NaN;
    int cores;
    String gpuName = "";
    double down = -1, up = -1;

    Task[] tasks = new Task[0];
    int tasksTotal;
    Claude claude;      // null = Claude-Anzeige aus
    Act act = new Act();
    Alert alert;        // null = kein Alert

    int chimeSeq;
    String chimeKind;
    int cmdSeq;
    String cmdName;

    int cfgRev = -1;
    Config cfg;         // nur bei geänderter Revision

    int wxRev = -1;     // wxr – aktuelle Wetter-Revision der Bridge
    boolean hasWx;      // wx war in diesem Frame dabei (nur bei geänderter Revision)
    Weather wx;         // null = kein Wetter (aus oder noch nicht geladen)

    int clRev = -1;     // clr – Revision des Sound-Clips (Schnitt-Editor)
    boolean hasCl;      // cl war dabei (nur bei geänderter Revision)
    Clip cl;            // Clip mit id == null = kein Clip offen
    boolean clPlay;     // clp – Wiedergabe am PC läuft
    int clPos = -1;     // clp.pos – Position im Clip (ms)
    boolean hasClp;

    int sgRev = -1;     // sgr – Revision der Titel-/Bildvorschläge
    boolean hasSg;
    boolean hasAsk;     // „ask“ war im Frame (nur per Push)
    Ask ask;            // null = keine Genehmigung offen

    /** Offene Genehmigung oder Rückfrage von Claude (bridge/companion/approvals.py). */
    static final class Ask {
        String id = "", kind = "", title = "", note = "", detail = "", project = "";
        boolean cut;            // Inhalt gekürzt
        int more;               // weitere Anfragen in der Schlange
        String[] options = new String[0];

        boolean choice() {
            return options.length > 0;
        }

        static Ask parse(JSONObject o) {
            Ask a = new Ask();
            a.id = str(o, "id");
            a.kind = str(o, "kind");
            a.title = str(o, "title");
            a.note = str(o, "note");
            a.detail = str(o, "detail");
            a.project = str(o, "project");
            a.cut = o.optBoolean("cut", false);
            a.more = Math.max(0, o.optInt("more", 0));
            JSONArray t = o.optJSONArray("options");
            if (t != null) {
                a.options = new String[Math.min(4, t.length())];
                for (int i = 0; i < a.options.length; i++) a.options[i] = t.optString(i);
            }
            return a;
        }
    }

    Suggest sg;         // id == null = keine Auswahl offen

    /** Titel-/Bildvorschläge für einen gespeicherten Sound (bridge/companion/clip_ai.py). */
    static final class Suggest {
        String id;              // Sound-ID; null = nichts offen
        String name = "", text = "";
        boolean ready;          // false = KI rechnet noch
        String[] titles = new String[0];
        android.graphics.Bitmap[] icons = new android.graphics.Bitmap[0];

        static Suggest parse(JSONObject o) {
            Suggest s = new Suggest();
            s.id = o.isNull("id") ? null : o.optString("id", null);
            s.name = o.optString("name", "");
            s.text = o.optString("text", "");
            s.ready = "ready".equals(o.optString("state"));
            JSONArray t = o.optJSONArray("titles");
            if (t != null) {
                s.titles = new String[t.length()];
                for (int i = 0; i < s.titles.length; i++) s.titles[i] = t.optString(i);
            }
            JSONArray ic = o.optJSONArray("icons");
            if (ic != null) {
                s.icons = new android.graphics.Bitmap[ic.length()];
                for (int i = 0; i < s.icons.length; i++) {
                    try {
                        byte[] png = android.util.Base64.decode(ic.optString(i), android.util.Base64.DEFAULT);
                        s.icons[i] = android.graphics.BitmapFactory.decodeByteArray(png, 0, png.length);
                    } catch (Exception e) {
                        s.icons[i] = null;
                    }
                }
            }
            return s;
        }
    }

    /** Sound-Clip zum Schneiden (bridge/companion/clips.py). */
    static final class Clip {
        String id;              // null = kein Clip
        int dur;                // ms
        int[] peaks = new int[0];
        int[] vpeaks;           // Wellenform „nur Stimme“ (wenn fertig)
        String voice = "none";  // none | busy | ready | off

        static Clip parse(JSONObject o) {
            Clip c = new Clip();
            c.id = o.isNull("id") ? null : o.optString("id", null);
            c.dur = o.optInt("dur", 0);
            c.peaks = ints(o.optJSONArray("peaks"));
            JSONArray v = o.optJSONArray("vpeaks");
            c.vpeaks = v != null ? ints(v) : null;
            c.voice = o.optString("voice", "none");
            return c;
        }

        private static int[] ints(JSONArray a) {
            if (a == null) return new int[0];
            int[] out = new int[a.length()];
            for (int i = 0; i < out.length; i++) out[i] = a.optInt(i);
            return out;
        }
    }

    /** Wetter von Open-Meteo, aufbereitet von bridge/companion/weather.py. */
    static final class Weather {
        String place = "", text = "", sr = "", ss = "", wdir = "";
        float t = Float.NaN, feel = Float.NaN, hi = Float.NaN, lo = Float.NaN;
        float wind = Float.NaN, uv = Float.NaN, precip = Float.NaN;
        int code = -1, hum = -1, cloud = -1, srm = -1, ssm = -1, wdeg = -1;
        boolean day = true;
        long at;            // Epoch-ms des Abrufs
        // Stunden ab jetzt
        String[] hLabel = new String[0];
        float[] hTemp = new float[0];
        int[] hCode = new int[0], hPop = new int[0];
        boolean[] hDay = new boolean[0];
        // Tage ab heute
        String[] dLabel = new String[0];
        float[] dMax = new float[0], dMin = new float[0];
        int[] dCode = new int[0], dPop = new int[0];
        /** Zähler, damit die Szene erkennt, dass neue Daten da sind (Pfade/Verläufe neu bauen). */
        int serial;

        static Weather parse(JSONObject o) {
            Weather w = new Weather();
            w.place = str(o, "place");
            w.text = str(o, "text");
            w.sr = str(o, "sr");
            w.ss = str(o, "ss");
            w.wdir = str(o, "wdir");
            w.t = num(o, "t");
            w.feel = num(o, "feel");
            w.hi = num(o, "hi");
            w.lo = num(o, "lo");
            w.wind = num(o, "wind");
            w.uv = num(o, "uv");
            w.precip = num(o, "pr");
            w.code = o.isNull("code") ? -1 : o.optInt("code", -1);
            w.hum = o.isNull("hum") ? -1 : o.optInt("hum", -1);
            w.cloud = o.isNull("cc") ? -1 : o.optInt("cc", -1);
            w.srm = o.isNull("srm") ? -1 : o.optInt("srm", -1);
            w.ssm = o.isNull("ssm") ? -1 : o.optInt("ssm", -1);
            w.wdeg = o.isNull("wdeg") ? -1 : o.optInt("wdeg", -1);
            w.day = o.optInt("day", 1) != 0;
            w.at = o.optLong("at", 0);
            JSONArray hs = o.optJSONArray("hours");
            if (hs != null) {
                int n = hs.length();
                w.hLabel = new String[n];
                w.hTemp = new float[n];
                w.hCode = new int[n];
                w.hPop = new int[n];
                w.hDay = new boolean[n];
                for (int i = 0; i < n; i++) {
                    JSONArray h = hs.optJSONArray(i);
                    if (h == null) h = new JSONArray();
                    w.hLabel[i] = h.optString(0, "");
                    w.hTemp[i] = h.isNull(1) ? Float.NaN : (float) h.optDouble(1, Double.NaN);
                    w.hCode[i] = h.isNull(2) ? -1 : h.optInt(2, -1);
                    w.hPop[i] = h.isNull(3) ? -1 : h.optInt(3, -1);
                    w.hDay[i] = h.optInt(4, 1) != 0;
                }
            }
            JSONArray ds = o.optJSONArray("days");
            if (ds != null) {
                int n = ds.length();
                w.dLabel = new String[n];
                w.dMax = new float[n];
                w.dMin = new float[n];
                w.dCode = new int[n];
                w.dPop = new int[n];
                for (int i = 0; i < n; i++) {
                    JSONArray d = ds.optJSONArray(i);
                    if (d == null) d = new JSONArray();
                    w.dLabel[i] = d.optString(0, "");
                    w.dMax[i] = d.isNull(1) ? Float.NaN : (float) d.optDouble(1, Double.NaN);
                    w.dMin[i] = d.isNull(2) ? Float.NaN : (float) d.optDouble(2, Double.NaN);
                    w.dCode[i] = d.isNull(3) ? -1 : d.optInt(3, -1);
                    w.dPop[i] = d.isNull(4) ? -1 : d.optInt(4, -1);
                }
            }
            return w;
        }
    }

    static final class Task {
        String id = "", label = "", state = "running", detail = "";
        float progress = Float.NaN;   // NaN = unbestimmt
        int eta = -1;
    }

    static final class Win {
        int pct;
        int resetMin = -1;
        float pace = Float.NaN;
    }

    static final class Claude {
        String state = "", msg = "", acct = "pro", status = "allowed", label = "";
        boolean ok, stale;
        Win s, w;
        int fable = -1;
        int spendPct = -1;
        String spendReset = "";
    }

    static final class Act {
        int a, n, es;
        boolean working, hooks;
        String e = "", project = "";
    }

    static final class Alert {
        int seq;
        String kind = "", text = "", project = "";
        /** Hinweis rechts im Banner (von der Bridge, z. B. "Tippen = öffnen"). */
        String hint = "";
        /** Schon angetippt: das Programm am PC wurde nach vorn geholt, der Alert wartet aufs Erledigen. */
        boolean opened;
        /** Weitere offene Alerts/Mitteilungen dahinter. */
        int more;
    }

    static Frame parse(String json, long receivedAt) throws JSONException {
        JSONObject o = new JSONObject(json);
        Frame f = new Frame();
        f.receivedAt = receivedAt;
        f.seq = o.optLong("seq");
        f.serverMs = o.optLong("t");
        f.localMs = o.optLong("lt", f.serverMs);
        f.idle = o.optBoolean("idle", false);
        f.why = o.optString("why", "");
        f.night = o.optBoolean("night", false);

        JSONObject m = o.optJSONObject("m");
        if (m != null) {
            f.cpu = num(m, "cpu");
            f.ram = num(m, "ram");
            f.gpu = num(m, "gpu");
            f.ramUsed = num(m, "ram_used");
            f.ramTotal = num(m, "ram_total");
            f.vram = num(m, "vram");
            f.cpuTemp = num(m, "cpu_temp");
            f.cores = m.optInt("cores", 0);
            f.gpuName = str(m, "gpu_name");
            f.down = m.isNull("down") ? -1 : m.optDouble("down", -1);
            f.up = m.isNull("up") ? -1 : m.optDouble("up", -1);
        }

        JSONArray ts = o.optJSONArray("tasks");
        if (ts != null) {
            f.tasks = new Task[ts.length()];
            for (int i = 0; i < ts.length(); i++) {
                JSONObject t = ts.getJSONObject(i);
                Task k = new Task();
                k.id = str(t, "id");
                k.label = str(t, "label");
                k.state = t.optString("state", "running");
                k.detail = str(t, "detail");
                k.progress = num(t, "progress");
                k.eta = t.isNull("eta") ? -1 : t.optInt("eta", -1);
                f.tasks[i] = k;
            }
        }
        f.tasksTotal = o.optInt("tasks_total", f.tasks.length);

        JSONObject c = o.optJSONObject("claude");
        if (c != null) {
            Claude k = new Claude();
            k.state = str(c, "state");
            k.msg = str(c, "msg");
            k.ok = c.optBoolean("ok", false);
            k.stale = c.optBoolean("stale", false);
            k.acct = c.optString("acct", "pro");
            k.status = c.optString("status", "allowed");
            k.label = str(c, "label");
            k.s = win(c.optJSONObject("s"));
            k.w = win(c.optJSONObject("w"));
            k.fable = c.isNull("fable") ? -1 : c.optInt("fable", -1);
            JSONObject sp = c.optJSONObject("spend");
            if (sp != null) {
                k.spendPct = sp.optInt("pct", -1);
                k.spendReset = str(sp, "reset");
            }
            f.claude = k;
        }

        JSONObject a = o.optJSONObject("act");
        if (a != null) {
            f.act.a = a.optInt("a", 0);
            f.act.n = a.optInt("n", 0);
            f.act.es = a.optInt("es", 0);
            f.act.working = a.optBoolean("working", false);
            f.act.hooks = a.optBoolean("hooks", false);
            f.act.e = str(a, "e");
            f.act.project = str(a, "project");
        }

        JSONObject al = o.optJSONObject("alert");
        if (al != null) {
            Alert k = new Alert();
            k.seq = al.optInt("seq");
            k.kind = str(al, "kind");
            k.text = str(al, "text");
            k.project = str(al, "project");
            k.hint = str(al, "hint");
            k.opened = al.optBoolean("opened", false);
            k.more = Math.max(0, al.optInt("more", 0));
            f.alert = k;
        }

        JSONObject ch = o.optJSONObject("chime");
        if (ch != null) {
            f.chimeSeq = ch.optInt("seq");
            f.chimeKind = str(ch, "kind");
        }
        JSONObject cmd = o.optJSONObject("cmd");
        if (cmd != null) {
            f.cmdSeq = cmd.optInt("seq");
            f.cmdName = str(cmd, "name");
        }
        f.cfgRev = o.optInt("cfg_rev", -1);
        JSONObject cfg = o.optJSONObject("cfg");
        if (cfg != null) f.cfg = Config.parse(cfg);
        f.wxRev = o.optInt("wxr", -1);
        if (o.has("wx")) {
            f.hasWx = true;
            JSONObject wx = o.optJSONObject("wx");
            if (wx != null) f.wx = Weather.parse(wx);
        }
        f.clRev = o.optInt("clr", -1);
        if (o.has("cl")) {
            f.hasCl = true;
            JSONObject cl = o.optJSONObject("cl");
            if (cl != null) f.cl = Clip.parse(cl);
        }
        f.sgRev = o.optInt("sgr", -1);
        if (o.has("sg")) {
            f.hasSg = true;
            JSONObject sg = o.optJSONObject("sg");
            if (sg != null) f.sg = Suggest.parse(sg);
        }
        if (o.has("ask")) {
            f.hasAsk = true;
            JSONObject ask = o.optJSONObject("ask");
            if (ask != null) f.ask = Ask.parse(ask);
        }
        JSONObject clp = o.optJSONObject("clp");
        if (clp != null) {
            f.hasClp = true;
            f.clPlay = clp.optBoolean("play", false);
            f.clPos = clp.optInt("pos", -1);
        }
        return f;
    }

    boolean hasRunningTask() {
        for (Task t : tasks) if ("running".equals(t.state)) return true;
        return false;
    }

    /** Wichtigster Task: der zuerst gelistete (laufende stehen vorn). */
    Task primaryTask() {
        return tasks.length > 0 ? tasks[0] : null;
    }

    private static Win win(JSONObject o) {
        if (o == null) return null;
        Win w = new Win();
        w.pct = o.optInt("pct", 0);
        w.resetMin = o.isNull("reset_min") ? -1 : o.optInt("reset_min", -1);
        w.pace = num(o, "pace");
        return w;
    }

    private static float num(JSONObject o, String k) {
        if (!o.has(k) || o.isNull(k)) return Float.NaN;
        return (float) o.optDouble(k, Double.NaN);
    }

    private static String str(JSONObject o, String k) {
        if (!o.has(k) || o.isNull(k)) return "";
        return o.optString(k, "");
    }
}
