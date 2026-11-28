package de.deskcompanion;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.view.View;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;

/**
 * Wisch-Seite „Einstellungen“: alle Einstellungen, die die Bridge dafür freigibt (bridge/companion/device_settings.py).
 * Die Gruppen sind Kategorien – quer als Leiste links, hochkant als Kacheln oben –, rechts bzw. darunter stehen nur
 * die Einträge der gewählten Kategorie. Einträge mit {@code "d": [pfad, wert]} erscheinen nur, wenn die Einstellung
 * {@code pfad} gerade {@code wert} ist (z. B. Nachtzeiten nur bei eingeschaltetem Nachtmodus).
 * <ul>
 * <li>Schalter: Antippen schaltet um.</li>
 * <li>Zahlen und Uhrzeiten: „−“/„+“, gedrückt halten wiederholt.</li>
 * <li>Mehrere Möglichkeiten (Palette, Auswahl, Mehrfachauswahl): Antippen öffnet eine Auswahlliste.</li>
 * </ul>
 * Änderungen werden kurz gesammelt (0,45 s) und dann als ein {@code type:"set"} an die Bridge geschickt; bis die neue
 * Revision zurückkommt, zeigt die Zeile den neuen Wert vorläufig an.
 */
final class SettingsScene {
    interface Sender {
        void send(String json);
    }

    private static final float M = 14f, TOP = 64f, BOTTOM = 26f, ROW = 52f, HINT = 30f, CHIP = 40f, GAP = 6f;
    private static final long SEND_DELAY_MS = 450, PENDING_MS = 5000, HOLD_MS = 450, REPEAT_MS = 110;

    // ------------------------------------------------------------ Modell
    private static final class Group {
        String name, hint = "";
        final ArrayList<Row> rows = new ArrayList<Row>();
    }

    private static final class Row {
        String path, label, kind, fmt = "";
        String depPath;                   // nur sichtbar, wenn value(depPath) == depVal
        Object depVal;
        boolean visible = true;
        double min, max, step = 1;
        Object[] ov = new Object[0];      // Optionswerte (roh aus JSON: String/Integer/…)
        String[] ol = new String[0];      // Optionsnamen
        int[][] oc;                       // Palettenfarben je Option
        float y, h;                       // Inhaltskoordinaten
        boolean first, last;              // erste/letzte Zeile ihrer Karte
    }

    private static final class Pending {
        Object val;
        boolean sent;
        int rev;
        long until;
    }

    private final View host;
    private final Sender sender;
    private final ArrayList<Group> groups = new ArrayList<Group>();
    private int sel;                  // gewählte Kategorie
    private String selName = "";
    private int navDown = -1;         // beim Aufsetzen getroffene Kategorie
    private float navFlash = 1f;      // Aufleuchten nach Kategoriewechsel
    // Geometrie (layout)
    private boolean land = true;
    private float navW, navItemH, chipW, panelX, panelW, panelTop;
    private int chipCols = 1;
    private final Map<String, Pending> pending = new HashMap<String, Pending>();
    private final Map<String, Object> dirty = new HashMap<String, Object>();
    private Config cfg = new Config();
    private String itemsJson = "";
    private float W = 854f, H = 480f, contentH;

    // Scrollen
    private float scrollY, vel;
    private boolean dragging, scrolled;
    private float downX, downY, lastY;
    private long lastMoveAt;
    private float barA;

    // −/+ gedrückt halten
    private Row holdRow;
    private int holdDir;
    private boolean repeating;

    // Auswahlliste
    private String pickPath;          // offen für diese Zeile (null = zu)
    private float pickA, pickTarget;  // Ein-/Ausblenden 0..1
    private float pickScroll, pickVel;
    private boolean pickDragging;
    private boolean[] pickSel;        // Mehrfachauswahl (Arbeitskopie)
    private int pickFlash = -1;
    private float pickFlashT;
    private final RectF card = new RectF(), list = new RectF(), done = new RectF();

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textR = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textB = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private boolean enabled;

    SettingsScene(View host, Sender sender) {
        this.host = host;
        this.sender = sender;
        Typeface reg = Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL);
        Typeface bold = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
        text.setTypeface(reg);
        textR.setTypeface(reg);
        textR.setTextAlign(Paint.Align.RIGHT);
        textB.setTypeface(bold);
        textB.setTextAlign(Paint.Align.CENTER);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
    }

    void setConfig(Config c) {
        cfg = c;
        String j = c.uiItems != null ? c.uiItems.toString() : "";
        if (!j.equals(itemsJson)) {
            itemsJson = j;
            build(c.uiItems);
        }
    }

    void setSize(float w, float h) {
        W = w;
        H = h;
        layout();
    }

    private void build(JSONArray items) {
        groups.clear();
        if (items != null) {
            Group g = null;
            for (int i = 0; i < items.length(); i++) {
                JSONObject o = items.optJSONObject(i);
                if (o == null) continue;
                if (o.has("g")) {
                    g = new Group();
                    g.name = o.optString("g");
                    g.hint = o.optString("h", "");
                    groups.add(g);
                    continue;
                }
                if (g == null) {
                    g = new Group();
                    g.name = "Allgemein";
                    groups.add(g);
                }
                Row r = new Row();
                r.path = o.optString("p");
                r.label = o.optString("l", r.path);
                r.kind = o.optString("k", "bool");
                r.fmt = o.optString("f", "");
                r.min = o.optDouble("min", 0);
                r.max = o.optDouble("max", 100);
                r.step = o.optDouble("st", 1);
                JSONArray dep = o.optJSONArray("d");
                if (dep != null && dep.length() >= 2) {
                    r.depPath = dep.optString(0);
                    r.depVal = dep.opt(1);
                }
                JSONArray opts = o.optJSONArray("o");
                if (opts != null) {
                    int n = opts.length();
                    r.ov = new Object[n];
                    r.ol = new String[n];
                    if ("palette".equals(r.kind)) r.oc = new int[n][];
                    for (int k = 0; k < n; k++) {
                        JSONArray e = opts.optJSONArray(k);
                        r.ov[k] = e != null ? e.opt(0) : "";
                        r.ol[k] = e != null ? e.optString(1, String.valueOf(r.ov[k])) : "";
                        if (r.oc != null) {
                            JSONArray cols = e != null ? e.optJSONArray(2) : null;
                            int[] cc = new int[cols != null ? cols.length() : 0];
                            for (int q = 0; q < cc.length; q++) cc[q] = Colors.parse(cols.optString(q), 0xFFFFFFFF);
                            r.oc[k] = cc;
                        }
                    }
                }
                g.rows.add(r);
            }
        }
        // gewählte Kategorie über Neuaufbau (neue Revision) hinweg behalten
        sel = 0;
        for (int i = 0; i < groups.size(); i++) if (groups.get(i).name.equals(selName)) sel = i;
        if (!groups.isEmpty()) selName = groups.get(sel).name;
        layout();
    }

    private Group current() {
        return sel >= 0 && sel < groups.size() ? groups.get(sel) : null;
    }

    private void select(int i) {
        if (i < 0 || i >= groups.size() || i == sel) return;
        closePicker(true);
        stopHold();
        sel = i;
        selName = groups.get(i).name;
        scrollY = 0f;
        vel = 0f;
        navFlash = 0f;
        layout();
    }

    /** Geometrie und sichtbare Zeilen der gewählten Kategorie (billig, läuft jedes Bild). */
    private void layout() {
        int n = groups.size();
        land = W >= H;
        if (land) {
            navW = Math.min(176f, W * 0.21f);
            navItemH = n > 0 ? Math.min(46f, (H - TOP - BOTTOM) / n) : 46f;
            panelX = M + navW + 10f;
            panelW = W - M - panelX;
            panelTop = TOP;
        } else {
            chipCols = Math.max(1, (n + 1) / 2);
            int chipRows = n > chipCols ? 2 : 1;
            chipW = (W - 2 * M - GAP * (chipCols - 1)) / chipCols;
            panelX = M;
            panelW = W - 2 * M;
            panelTop = TOP + chipRows * CHIP + (chipRows - 1) * GAP + 14f;
        }
        float y = 0f;
        Group g = current();
        if (g != null) {
            if (g.hint.length() > 0) y += HINT;
            Row prev = null;
            for (int i = 0; i < g.rows.size(); i++) {
                Row r = g.rows.get(i);
                r.visible = r.depPath == null || same(value(r.depPath), r.depVal);
                if (!r.visible) continue;
                r.first = prev == null;
                r.last = false;
                r.y = y;
                r.h = ROW;
                y += ROW;
                prev = r;
            }
            if (prev != null) prev.last = true;
        }
        contentH = y + 10f;
        clampScroll();
    }

    private int navAt(float x, float y) {
        int n = groups.size();
        if (land) {
            if (x < M - 6f || x > M + navW + 4f || y < TOP) return -1;
            int i = (int) ((y - TOP) / navItemH);
            return i < n ? i : -1;
        }
        if (y < TOP || y > panelTop - 8f || x < M) return -1;
        int row = (int) ((y - TOP) / (CHIP + GAP)), col = (int) ((x - M) / (chipW + GAP));
        if (col >= chipCols) return -1;
        int i = row * chipCols + col;
        return i < n ? i : -1;
    }

    private float viewH() {
        return H - BOTTOM - panelTop;
    }

    private float maxScroll() {
        return Math.max(0f, contentH - viewH());
    }

    private void clampScroll() {
        float max = maxScroll();
        if (scrollY < 0f) {
            scrollY = 0f;
            vel = 0f;
        } else if (scrollY > max) {
            scrollY = max;
            vel = 0f;
        }
    }

    // ------------------------------------------------------------- Werte
    private Object value(Row r) {
        return value(r.path);
    }

    private Object value(String path) {
        Pending p = pending.get(path);
        if (p != null) {
            if (!p.sent || (cfg.rev == p.rev && SystemClock.uptimeMillis() < p.until)) return p.val;
            pending.remove(path);
        }
        return cfg.uiValues != null ? cfg.uiValues.opt(path) : null;
    }

    private boolean isPending(Row r) {
        Pending p = pending.get(r.path);
        return p != null && (!p.sent || (cfg.rev == p.rev && SystemClock.uptimeMillis() < p.until));
    }

    private void set(Row r, Object v) {
        Pending p = new Pending();
        p.val = v;
        pending.put(r.path, p);
        dirty.put(r.path, v);
        host.removeCallbacks(flush);
        host.postDelayed(flush, SEND_DELAY_MS);
    }

    private final Runnable flush = new Runnable() {
        @Override
        public void run() {
            flushNow();
        }
    };

    private void flushNow() {
        host.removeCallbacks(flush);
        if (dirty.isEmpty()) return;
        try {
            JSONObject root = new JSONObject();
            for (Map.Entry<String, Object> e : dirty.entrySet()) {
                String[] p = e.getKey().split("\\.");
                Object v = e.getValue() == null ? JSONObject.NULL : e.getValue();
                if (p.length == 1) {
                    root.put(p[0], v);
                } else {
                    JSONObject sub = root.optJSONObject(p[0]);
                    if (sub == null) {
                        sub = new JSONObject();
                        root.put(p[0], sub);
                    }
                    sub.put(p[1], v);
                }
                Pending pd = pending.get(e.getKey());
                if (pd != null) {
                    pd.sent = true;
                    pd.rev = cfg.rev;
                    pd.until = SystemClock.uptimeMillis() + PENDING_MS;
                }
            }
            dirty.clear();
            sender.send(root.toString());
        } catch (Exception ignored) {
            dirty.clear();
        }
    }

    /** Seite verlassen: Auswahl schließen, Offenes sofort senden. */
    void reset() {
        closePicker(true);
        pickA = 0f;
        pickPath = null;
        stopHold();
        flushNow();
        dragging = false;
    }

    private static boolean same(Object a, Object b) {
        return String.valueOf(a).equals(String.valueOf(b));
    }

    private static double num(Object o) {
        if (o instanceof Number) return ((Number) o).doubleValue();
        try {
            return Double.parseDouble(String.valueOf(o));
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private static boolean isInt(Row r) {
        return r.step >= 1 && r.min == Math.floor(r.min) && r.max == Math.floor(r.max);
    }

    private void stepNum(Row r, int dir) {
        if ("time".equals(r.kind)) {
            int m = minutes(String.valueOf(value(r)));
            int st = (int) Math.max(1, r.step);
            m = ((Math.round((m + dir * st) / (float) st) * st) % 1440 + 1440) % 1440;
            set(r, Fmt.two(m / 60) + ":" + Fmt.two(m % 60));
            return;
        }
        double v = num(value(r));
        double nv = Math.round((v + dir * r.step) / r.step) * r.step;
        nv = Math.max(r.min, Math.min(r.max, nv));
        if (Math.abs(nv - v) < 1e-9) return;
        set(r, isInt(r) ? (Object) Integer.valueOf((int) Math.round(nv)) : (Object) Double.valueOf(Math.round(nv * 10000.0) / 10000.0));
    }

    private static int minutes(String hhmm) {
        try {
            int c = hhmm.indexOf(':');
            return Integer.parseInt(hhmm.substring(0, c)) * 60 + Integer.parseInt(hhmm.substring(c + 1));
        } catch (Exception e) {
            return 0;
        }
    }

    private String shown(Row r) {
        Object v = value(r);
        if (v == null || v == JSONObject.NULL) return "–";
        if ("num".equals(r.kind)) return fmtNum(r, num(v));
        if ("time".equals(r.kind)) return String.valueOf(v);
        if ("subset".equals(r.kind)) {
            JSONArray a = v instanceof JSONArray ? (JSONArray) v : null;
            int n = a != null ? a.length() : 0;
            if (n == 0) return "keine";
            if (n == r.ov.length) return "alle";
            if (n == 1) return optName(r, a.opt(0));
            return n + " von " + r.ov.length;
        }
        return optName(r, v);
    }

    private String optName(Row r, Object v) {
        for (int k = 0; k < r.ov.length; k++) if (same(r.ov[k], v)) return r.ol[k];
        return String.valueOf(v);
    }

    private static String fmtNum(Row r, double v) {
        String f = r.fmt;
        if ("pct".equals(f)) return Math.round(v * 100) + " %";
        if ("pct100".equals(f)) return Math.round(v) + " %";
        String n = r.step >= 1 ? Long.toString(Math.round(v)) : r.step >= 0.1 - 1e-9 ? Fmt.d1(v) : d2(v);
        if ("x".equals(f)) return n + " ×";
        if ("min".equals(f)) return n + " min";
        if ("ms".equals(f)) return n + " ms";
        if ("s".equals(f)) return v >= 120 && r.step >= 60 ? Math.round(v / 60) + " min" : n + " s";
        if ("mbs".equals(f)) return n + " MB/s";
        return n;
    }

    private static String d2(double v) {
        long t = Math.round(v * 100.0);
        long whole = t / 100, frac = Math.abs(t % 100);
        return whole + "," + (frac < 10 ? "0" + frac : Long.toString(frac));
    }

    // ------------------------------------------------------------- Touch
    boolean overlayOpen() {
        return pickPath != null && pickTarget > 0f;
    }

    void down(float x, float y) {
        downX = x;
        downY = y;
        lastY = y;
        lastMoveAt = SystemClock.uptimeMillis();
        scrolled = false;
        dragging = false;
        repeating = false;
        if (overlayOpen()) {
            pickVel = 0f;
            pickDragging = false;
            return;
        }
        vel = 0f;
        navDown = navAt(x, y);
        Row r = navDown >= 0 ? null : rowAt(x, y);
        if (r != null && enabled && ("num".equals(r.kind) || "time".equals(r.kind))) {
            int dir = buttonAt(r, x);
            if (dir != 0) {
                holdRow = r;
                holdDir = dir;
                host.postDelayed(holdStart, HOLD_MS);
            }
        }
    }

    /** @return true, wenn die Seite die Bewegung selbst nutzt (Scrollen, Auswahlliste, −/+ halten). */
    boolean move(float x, float y) {
        long now = SystemClock.uptimeMillis();
        float dy = y - lastY;
        float dtS = Math.max(0.008f, (now - lastMoveAt) / 1000f);
        if (overlayOpen()) {
            if (!pickDragging && Math.abs(y - downY) > 10f && list.contains(downX, downY)) pickDragging = true;
            if (pickDragging) {
                pickScroll -= dy;
                pickVel = 0.6f * pickVel + 0.4f * (-dy / dtS);
                clampPick();
            }
            lastY = y;
            lastMoveAt = now;
            return true;
        }
        if (repeating) return true;
        if (!dragging && Math.abs(y - downY) > 10f && Math.abs(y - downY) > Math.abs(x - downX)) {
            dragging = true;
            scrolled = true;
            stopHold();
        }
        if (Math.hypot(x - downX, y - downY) > 14f) {
            scrolled = true;
            stopHold();
        }
        if (dragging) {
            scrollY -= dy;
            vel = 0.6f * vel + 0.4f * (-dy / dtS);
            clampScroll();
            barA = 1f;
            lastY = y;
            lastMoveAt = now;
            return true;
        }
        lastY = y;
        lastMoveAt = now;
        return false;
    }

    void up(float x, float y) {
        boolean wasRepeating = repeating;
        stopHold();
        if (overlayOpen()) {
            if (pickDragging) {
                pickDragging = false;
                if (SystemClock.uptimeMillis() - lastMoveAt > 80) pickVel = 0f;
                return;
            }
            pickerTap(x, y);
            return;
        }
        if (dragging) {
            dragging = false;
            if (SystemClock.uptimeMillis() - lastMoveAt > 80) vel = 0f;   // Finger stand still: kein Schwung
            return;
        }
        if (scrolled || wasRepeating) return;
        if (navDown >= 0) {
            if (navAt(x, y) == navDown) select(navDown);   // Kategorien gehen auch ohne Verbindung
            navDown = -1;
            return;
        }
        if (!enabled) return;
        Row r = rowAt(x, y);
        if (r == null) return;
        if ("bool".equals(r.kind)) {
            Object v = value(r);
            set(r, Boolean.valueOf(!(v instanceof Boolean && (Boolean) v)));
        } else if ("num".equals(r.kind) || "time".equals(r.kind)) {
            int dir = buttonAt(r, x);
            if (dir != 0) stepNum(r, dir);
        } else {
            openPicker(r);
        }
    }

    void cancel() {
        stopHold();
        navDown = -1;
        dragging = false;
        pickDragging = false;
    }

    private final Runnable holdStart = new Runnable() {
        @Override
        public void run() {
            if (holdRow == null) return;
            repeating = true;
            stepNum(holdRow, holdDir);
            host.postDelayed(repeat, REPEAT_MS);
        }
    };

    private final Runnable repeat = new Runnable() {
        @Override
        public void run() {
            if (holdRow == null || !repeating) return;
            stepNum(holdRow, holdDir);
            host.postDelayed(this, REPEAT_MS);
        }
    };

    private void stopHold() {
        host.removeCallbacks(holdStart);
        host.removeCallbacks(repeat);
        holdRow = null;
        repeating = false;
    }

    private Row rowAt(float x, float y) {
        Group g = current();
        if (g == null || y < panelTop || y > H - BOTTOM || x < panelX - 4f) return null;
        float cy = y - panelTop + scrollY;
        for (int i = 0; i < g.rows.size(); i++) {
            Row r = g.rows.get(i);
            if (r.visible && cy >= r.y && cy < r.y + r.h) return r;
        }
        return null;
    }

    /** −1 = Minus, +1 = Plus, 0 = daneben. */
    private int buttonAt(Row r, float x) {
        float right = panelX + panelW;
        float plusX = right - 26f, minusX = plusX - 122f;
        if (Math.abs(x - plusX) < 34f) return 1;
        if (Math.abs(x - minusX) < 34f) return -1;
        return 0;
    }

    // --------------------------------------------------------- Auswahlliste
    private Row pickRow() {
        if (pickPath == null) return null;
        for (int i = 0; i < groups.size(); i++) {
            ArrayList<Row> rows = groups.get(i).rows;
            for (int k = 0; k < rows.size(); k++) if (pickPath.equals(rows.get(k).path)) return rows.get(k);
        }
        return null;
    }

    private void openPicker(Row r) {
        pickPath = r.path;
        pickTarget = 1f;
        pickFlash = -1;
        if ("subset".equals(r.kind)) {
            pickSel = new boolean[r.ov.length];
            Object v = value(r);
            JSONArray a = v instanceof JSONArray ? (JSONArray) v : null;
            for (int k = 0; k < r.ov.length; k++) {
                if (a == null) continue;
                for (int q = 0; q < a.length(); q++) if (same(a.opt(q), r.ov[k])) pickSel[k] = true;
            }
        } else {
            pickSel = null;
        }
        layoutPicker(r);
        // gewählten Eintrag in Sicht scrollen
        int sel = selectedIndex(r);
        pickScroll = sel >= 0 ? sel * ROW - (list.height() - ROW) / 2f : 0f;
        clampPick();
        pickVel = 0f;
    }

    private void closePicker(boolean commit) {
        Row r = pickRow();
        if (commit && r != null && pickSel != null) {
            JSONArray a = new JSONArray();
            for (int k = 0; k < r.ov.length; k++) if (pickSel[k]) a.put(r.ov[k]);
            if (!same(a, value(r))) set(r, a);
        }
        pickTarget = 0f;
    }

    private int selectedIndex(Row r) {
        if (pickSel != null) return -1;
        Object v = value(r);
        for (int k = 0; k < r.ov.length; k++) if (same(r.ov[k], v)) return k;
        return -1;
    }

    private void layoutPicker(Row r) {
        int n = r.ov.length;
        float pw = Math.min(W - 48f, 470f);
        float footer = pickSel != null ? 58f : 0f;
        float maxH = H - 36f;
        float listH = Math.min(n * ROW, maxH - 58f - footer - 8f);
        float ch = 58f + listH + 8f + footer;
        float x = (W - pw) / 2f, y = (H - ch) / 2f;
        card.set(x, y, x + pw, y + ch);
        list.set(x, y + 58f, x + pw, y + 58f + listH);
        done.set(x + pw - 132f, card.bottom - 50f, x + pw - 14f, card.bottom - 12f);
    }

    private void clampPick() {
        Row r = pickRow();
        float max = r == null ? 0f : Math.max(0f, r.ov.length * ROW - list.height());
        if (pickScroll < 0f) {
            pickScroll = 0f;
            pickVel = 0f;
        } else if (pickScroll > max) {
            pickScroll = max;
            pickVel = 0f;
        }
    }

    private void pickerTap(float x, float y) {
        Row r = pickRow();
        if (r == null) return;
        if (!card.contains(x, y)) {           // daneben getippt: schließen (Mehrfachauswahl übernehmen)
            closePicker(true);
            return;
        }
        if (pickSel != null && done.contains(x, y)) {
            closePicker(true);
            return;
        }
        if (!list.contains(x, y)) return;
        int k = (int) ((y - list.top + pickScroll) / ROW);
        if (k < 0 || k >= r.ov.length) return;
        pickFlash = k;
        pickFlashT = 0f;
        if (pickSel != null) {
            pickSel[k] = !pickSel[k];
        } else {
            if (!same(r.ov[k], value(r))) set(r, r.ov[k]);
            closePicker(false);
        }
    }

    // ----------------------------------------------------------- Zeichnen
    void draw(Canvas c, float dt, boolean connected) {
        enabled = connected && cfg.uiItems != null;
        // Schwung
        if (!dragging && Math.abs(vel) > 1f) {
            scrollY += vel * dt;
            vel *= (float) Math.exp(-4.0 * dt);
            clampScroll();
            barA = 1f;
        }
        barA = Math.max(0f, barA - dt * 0.8f);
        if (pickPath != null && !pickDragging && Math.abs(pickVel) > 1f) {
            pickScroll += pickVel * dt;
            pickVel *= (float) Math.exp(-4.0 * dt);
            clampPick();
        }
        pickA += (pickTarget - pickA) * Math.min(1f, dt * 16f);
        if (pickTarget == 0f && pickA < 0.02f) {
            pickA = 0f;
            pickPath = null;
        }
        pickFlashT += dt;
        navFlash = Math.min(1f, navFlash + dt * 3f);
        layout();   // Sichtbarkeit hängt von Werten ab (auch von vorläufigen)

        // Kopf
        text.setTextSize(24f);
        text.setColor(Colors.TEXT);
        c.drawText("Einstellungen", M + 8f, 44f, text);
        textR.setTextSize(14f);
        textR.setColor(enabled ? Colors.DIM : Colors.WARN);
        String hint = !connected ? "nicht verbunden – nur mit PC änderbar"
                : cfg.uiItems == null ? "Bridge neu starten, dann geht's"
                : W >= H ? "wirkt sofort · auch im Browser" : "wirkt sofort";
        c.drawText(hint, W - M - 4f, 42f, textR);

        drawNav(c);

        // Einträge der gewählten Kategorie
        Group g = current();
        c.save();
        c.clipRect(panelX - 2f, panelTop - 2f, W, H - BOTTOM);
        c.translate(0f, panelTop - scrollY);
        float visTop = scrollY - 4f, visBot = scrollY + viewH() + 4f;
        float x = panelX, w = panelW;
        if (g != null) {
            if (g.hint.length() > 0 && visTop < HINT) {
                text.setTextSize(13f);
                text.setColor(enabled ? Colors.DIM : Colors.FAINT);
                c.drawText(fit(g.hint, text, w - 12f), x + 6f, HINT - 11f, text);
            }
            for (int i = 0; i < g.rows.size(); i++) {
                Row r = g.rows.get(i);
                if (!r.visible || r.y + r.h < visTop || r.y > visBot) continue;
                drawRow(c, r, x, w);
            }
        } else {
            text.setTextSize(15f);
            text.setColor(Colors.FAINT);
            c.drawText("Noch keine Einstellungen von der Bridge.", x + 6f, 30f, text);
        }
        c.restore();

        // Scrollbalken
        float max = maxScroll();
        if (max > 0f) {
            float vh = viewH(), bh = Math.max(30f, vh * vh / contentH);
            float by = panelTop + (vh - bh) * (scrollY / max);
            fill.setColor(Colors.alpha(Colors.DIM, 0.25f + 0.5f * barA));
            rect.set(W - 6f, by, W - 3f, by + bh);
            c.drawRoundRect(rect, 1.5f, 1.5f, fill);
        }

        if (pickPath != null && pickA > 0.01f) drawPicker(c);
    }

    /** Kategorien: quer als Leiste links, hochkant als Kacheln in zwei Reihen. */
    private void drawNav(Canvas c) {
        int n = groups.size();
        int acc = cfg.accent;
        for (int i = 0; i < n; i++) {
            Group g = groups.get(i);
            boolean on = i == sel, press = i == navDown && !scrolled;
            if (land) {
                float y = TOP + i * navItemH;
                rect.set(M, y + 2f, M + navW, y + navItemH - 2f);
                if (on || press) {
                    fill.setColor(on ? 0xFF1A1A1A : 0xFF121212);
                    c.drawRoundRect(rect, 10f, 10f, fill);
                }
                if (on) {
                    float k = 1f - navFlash;
                    if (k > 0f) {
                        fill.setColor(Colors.alpha(acc, 0.25f * k));
                        c.drawRoundRect(rect, 10f, 10f, fill);
                    }
                    fill.setColor(enabled ? acc : Colors.FAINT);
                    float bh = Math.min(18f, navItemH - 16f);
                    rect.set(M + 4f, y + navItemH / 2f - bh / 2f, M + 7.5f, y + navItemH / 2f + bh / 2f);
                    c.drawRoundRect(rect, 2f, 2f, fill);
                }
                text.setTextSize(Math.min(17f, navItemH * 0.42f));
                text.setColor(on ? Colors.TEXT : Colors.DIM);
                c.drawText(fit(g.name, text, navW - 26f), M + 18f, y + navItemH / 2f + 6f, text);
            } else {
                int row = i / chipCols, col = i % chipCols;
                float x = M + col * (chipW + GAP), y = TOP + row * (CHIP + GAP);
                rect.set(x, y, x + chipW, y + CHIP);
                fill.setColor(on ? Colors.alpha(acc, enabled ? 0.22f + 0.2f * (1f - navFlash) : 0.12f)
                        : press ? 0xFF181818 : Colors.CARD);
                c.drawRoundRect(rect, 12f, 12f, fill);
                if (on) {
                    line.setStrokeWidth(1.5f);
                    line.setColor(enabled ? acc : Colors.FAINT);
                    c.drawRoundRect(rect, 12f, 12f, line);
                }
                textB.setTextSize(14f);
                float tw = textB.measureText(g.name);
                if (tw > chipW - 12f) textB.setTextSize(Math.max(10f, 14f * (chipW - 12f) / tw));   // lieber kleiner als „…“
                textB.setColor(on ? Colors.TEXT : Colors.DIM);
                c.drawText(fit(g.name, textB, chipW - 8f), x + chipW / 2f, y + CHIP / 2f + 5f, textB);
            }
        }
        if (land) {
            line.setStrokeWidth(1f);
            line.setColor(0xFF1C1C1C);
            c.drawLine(M + navW + 5f, TOP + 4f, M + navW + 5f, H - BOTTOM - 4f, line);
        }
    }

    private void drawRow(Canvas c, Row r, float x, float w) {
        // Kartenhintergrund (Gruppe = eine Karte mit runden Ecken oben/unten)
        fill.setColor(Colors.CARD);
        float top = r.y, bot = r.y + r.h;
        rect.set(x, top, x + w, bot);
        if (r.first || r.last) {
            rect.set(x, r.first ? top : top - 14f, x + w, r.last ? bot : bot + 14f);
            c.save();
            c.clipRect(x, top, x + w, bot);
            c.drawRoundRect(rect, 14f, 14f, fill);
            c.restore();
        } else {
            c.drawRect(rect, fill);
        }
        if (!r.first) {
            line.setStrokeWidth(1f);
            line.setColor(0xFF1E1E1E);
            c.drawLine(x + 16f, top, x + w - 16f, top, line);
        }
        boolean pend = isPending(r);
        int valCol = !enabled ? Colors.FAINT : pend ? Colors.DIM : Colors.TEXT;
        float cy = top + r.h / 2f, right = x + w;
        float labelMax;
        if ("bool".equals(r.kind)) {
            Object v = value(r);
            boolean on = v instanceof Boolean && (Boolean) v;
            float sw = 50f, sh = 28f, sx = right - 16f - sw, sy = cy - sh / 2f;
            rect.set(sx, sy, sx + sw, sy + sh);
            fill.setColor(on && enabled ? Colors.alpha(cfg.accent, pend ? 0.55f : 1f) : Colors.TRACK);
            c.drawRoundRect(rect, sh / 2f, sh / 2f, fill);
            fill.setColor(enabled ? Colors.TEXT : Colors.FAINT);
            c.drawCircle(on ? sx + sw - sh / 2f : sx + sh / 2f, cy, sh / 2f - 4f, fill);
            labelMax = sx - x - 32f;
        } else if ("num".equals(r.kind) || "time".equals(r.kind)) {
            float plusX = right - 26f, minusX = plusX - 122f;
            boolean holdMinus = holdRow == r && holdDir < 0 && repeating, holdPlus = holdRow == r && holdDir > 0 && repeating;
            roundButton(c, minusX, cy, false, holdMinus);
            roundButton(c, plusX, cy, true, holdPlus);
            textB.setTextSize(16f);
            textB.setColor(valCol);
            c.drawText(fit(shown(r), textB, 80f), (minusX + plusX) / 2f, cy + 6f, textB);
            labelMax = minusX - 20f - x - 16f - 8f;
        } else {
            // Auswahl: Wert + Pfeil (Palette mit Farbpunkten)
            float chevX = right - 18f;
            line.setStrokeWidth(2.2f);
            line.setColor(enabled ? Colors.alpha(cfg.accent, 0.9f) : Colors.FAINT);
            c.drawLine(chevX - 4f, cy - 6f, chevX + 2f, cy, line);
            c.drawLine(chevX + 2f, cy, chevX - 4f, cy + 6f, line);
            textR.setTextSize(15f);
            textR.setColor(valCol);
            String s = fit(shown(r), textR, w * 0.42f);
            float tx = chevX - 14f;
            c.drawText(s, tx, cy + 5f, textR);
            float left = tx - textR.measureText(s);
            if (r.oc != null) {
                int k = indexOf(r, value(r));
                int[] cols = k >= 0 ? r.oc[k] : null;
                if (cols != null) {
                    left -= 6f;
                    for (int q = cols.length - 1; q >= 0; q--) {
                        left -= 14f;
                        fill.setColor(enabled ? cols[q] : Colors.shade(cols[q], 0.4f));
                        c.drawCircle(left + 6f, cy, 5.5f, fill);
                    }
                    left -= 4f;
                }
            }
            labelMax = left - x - 16f - 12f;
        }
        text.setTextSize(16f);
        text.setColor(enabled ? Colors.TEXT : Colors.FAINT);
        c.drawText(fit(r.label, text, Math.max(40f, labelMax)), x + 16f, cy + 6f, text);
    }

    private int indexOf(Row r, Object v) {
        for (int k = 0; k < r.ov.length; k++) if (same(r.ov[k], v)) return k;
        return -1;
    }

    private void roundButton(Canvas c, float cx, float cy, boolean plus, boolean active) {
        fill.setColor(active ? Colors.shade(cfg.accent, 0.55f) : Colors.TRACK);
        c.drawCircle(cx, cy, 17f, fill);
        line.setStrokeWidth(2.6f);
        line.setColor(enabled ? Colors.TEXT : Colors.FAINT);
        c.drawLine(cx - 7f, cy, cx + 7f, cy, line);
        if (plus) c.drawLine(cx, cy - 7f, cx, cy + 7f, line);
    }

    private void drawPicker(Canvas c) {
        Row r = pickRow();
        if (r == null) return;
        layoutPicker(r);
        float a = pickA;
        fill.setColor(Colors.alpha(0xFF000000, 0.68f * a));
        c.drawRect(0f, 0f, W, H, fill);
        c.save();
        float s = 0.94f + 0.06f * a;
        c.translate(card.centerX(), card.centerY() + (1f - a) * 24f);
        c.scale(s, s);
        c.translate(-card.centerX(), -card.centerY());
        int alpha8 = (int) (255 * Math.min(1f, a));
        boolean layer = alpha8 < 250;
        if (layer) c.saveLayerAlpha(card, alpha8, Canvas.ALL_SAVE_FLAG);
        // Karte
        fill.setColor(0xFF161616);
        c.drawRoundRect(card, 18f, 18f, fill);
        line.setStrokeWidth(1f);
        line.setColor(0xFF2A2A2A);
        c.drawRoundRect(card, 18f, 18f, line);
        text.setTextSize(19f);
        text.setColor(Colors.TEXT);
        c.drawText(fit(r.label, text, card.width() - 40f), card.left + 20f, card.top + 37f, text);
        if (pickSel != null) {
            textR.setTextSize(13f);
            textR.setColor(Colors.DIM);
            c.drawText("mehrere möglich", card.right - 20f, card.top + 36f, textR);
        }
        line.setColor(0xFF242424);
        c.drawLine(card.left, list.top - 1f, card.right, list.top - 1f, line);
        // Optionen
        c.save();
        c.clipRect(list);
        int sel = selectedIndex(r);
        for (int k = 0; k < r.ov.length; k++) {
            float ty = list.top + k * ROW - pickScroll;
            if (ty + ROW < list.top || ty > list.bottom) continue;
            float cy = ty + ROW / 2f;
            boolean on = pickSel != null ? pickSel[k] : k == sel;
            if (k == pickFlash && pickFlashT < 0.3f) {
                fill.setColor(Colors.alpha(cfg.accent, 0.22f * (1f - pickFlashT / 0.3f)));
                c.drawRect(list.left, ty, list.right, ty + ROW, fill);
            }
            float mx = list.left + 30f;
            if (pickSel != null) {
                rect.set(mx - 10f, cy - 10f, mx + 10f, cy + 10f);
                if (on) {
                    fill.setColor(cfg.accent);
                    c.drawRoundRect(rect, 5f, 5f, fill);
                    line.setStrokeWidth(2.6f);
                    line.setColor(0xFF101010);
                    c.drawLine(mx - 5f, cy, mx - 1.5f, cy + 4f, line);
                    c.drawLine(mx - 1.5f, cy + 4f, mx + 5.5f, cy - 4.5f, line);
                } else {
                    line.setStrokeWidth(2f);
                    line.setColor(Colors.FAINT);
                    c.drawRoundRect(rect, 5f, 5f, line);
                }
            } else {
                line.setStrokeWidth(2f);
                line.setColor(on ? cfg.accent : Colors.FAINT);
                c.drawCircle(mx, cy, 10f, line);
                if (on) {
                    fill.setColor(cfg.accent);
                    c.drawCircle(mx, cy, 5.5f, fill);
                }
            }
            float tx = mx + 24f;
            if (r.oc != null && r.oc[k] != null) {
                for (int q = 0; q < r.oc[k].length; q++) {
                    fill.setColor(r.oc[k][q]);
                    c.drawCircle(tx + 6f, cy, 6f, fill);
                    tx += 16f;
                }
                tx += 8f;
            }
            text.setTextSize(17f);
            text.setColor(on ? Colors.TEXT : Colors.DIM);
            c.drawText(fit(r.ol[k], text, list.right - tx - 16f), tx, cy + 6f, text);
            if (k > 0) {
                line.setStrokeWidth(1f);
                line.setColor(0xFF202020);
                c.drawLine(tx, ty, list.right - 16f, ty, line);
            }
        }
        c.restore();
        // Scroll-Hinweis, wenn die Liste länger ist
        float max = Math.max(0f, r.ov.length * ROW - list.height());
        if (max > 0f) {
            float bh = Math.max(24f, list.height() * list.height() / (r.ov.length * ROW));
            float by = list.top + (list.height() - bh) * (pickScroll / max);
            fill.setColor(Colors.alpha(Colors.DIM, 0.6f));
            rect.set(list.right - 6f, by, list.right - 3f, by + bh);
            c.drawRoundRect(rect, 1.5f, 1.5f, fill);
        }
        if (pickSel != null) {
            fill.setColor(cfg.accent);
            c.drawRoundRect(done, 19f, 19f, fill);
            textB.setTextSize(16f);
            textB.setColor(Colors.luma(cfg.accent) > 0.55f ? 0xFF101010 : Colors.TEXT);
            c.drawText("Fertig", done.centerX(), done.centerY() + 6f, textB);
        }
        if (layer) c.restore();
        c.restore();
    }

    private static String fit(String s, Paint p, float maxW) {
        if (s == null) return "";
        if (p.measureText(s) <= maxW) return s;
        int n = p.breakText(s, true, Math.max(0f, maxW - p.measureText("…")), null);
        return s.substring(0, Math.max(0, n)).trim() + "…";
    }
}
