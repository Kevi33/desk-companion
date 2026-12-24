package de.deskcompanion;

import android.app.KeyguardManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.media.AudioManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.provider.Settings;
import android.util.Log;

import org.json.JSONObject;

/**
 * Herzstück der App (lebt im {@link App}-Objekt, unabhängig von der Activity).
 *
 * <b>Auto-Wake / Auto-Sleep</b>
 * <ul>
 * <li>USB-Strom an ({@code ACTION_POWER_CONNECTED}, PC fährt hoch) → Display sofort an
 * ({@code ACQUIRE_CAUSES_WAKEUP} + {@code FLAG_KEEP_SCREEN_ON}); bis zu {@code boot_grace_s}
 * (Standard 90 s) wird auf die Bridge gewartet ("Warte auf PC …").</li>
 * <li>Daten fließen → wach bleiben.</li>
 * <li>USB-Strom weg (ErP schaltet USB ab) oder &gt; 10 s keine Daten → {@code FLAG_KEEP_SCREEN_ON}
 * entfernen, LEDs auf 0, ausblenden; das System schaltet das TFT nach dem
 * Bildschirm-Timeout (15 s) ab.</li>
 * <li>Ausnahme: Brechen die Daten ab, nachdem sie schon flossen (USB-Aussetzer, auch mit kurz fehlendem Strom),
 * bleibt das Display bis zu {@code drop_grace_s} (Standard 90 s) mit dem letzten Stand an, abgedunkelt mit
 * "Verbindung zum PC unterbrochen …". Kommen die Daten in der Zeit zurück, geht es ohne Schwarzbild weiter.</li>
 * <li>Daten kommen zurück oder die Bridge schickt den Wake-Broadcast → wieder an.</li>
 * </ul>
 */
final class Controller implements Link.Sink, DisplayView.Host {
    static final String TAG = "DeskCtl";
    private static final long TICK_MS = 500;

    private final App app;
    private final Handler main = new Handler(Looper.getMainLooper());
    final Link link = new Link(this);
    final LedController leds = new LedController();
    final Chime chime = new Chime();
    private final SharedPreferences prefs;
    private final PowerManager pm;

    private MainActivity activity;
    private DisplayView view;

    volatile Config config;
    private volatile Frame latest;
    // Wetter kommt nur bei neuer Revision mit – deshalb hier festhalten, nicht nur im (überschreibbaren) latest
    private volatile Frame.Weather weather;
    private volatile boolean wxDirty;
    private int wxSerial;
    // Sound-Clip (Schnitt-Editor) – kommt wie das Wetter nur bei neuer Revision
    private volatile Frame.Clip clip;
    private volatile boolean clDirty;
    private volatile Frame.Suggest suggest;
    private volatile boolean sgDirty;
    private volatile Frame.Ask ask;
    private volatile boolean askDirty;
    private volatile long lastFrameAt;
    private volatile boolean applyPosted;
    private boolean everConnected;

    // Präsenz
    private boolean plugged;
    private long waitUntil;
    private boolean forcedSleep;
    private boolean awake = true;
    private String presence = "wait";
    private int lastChimeSeq = -1, lastCmdSeq = -1;
    private boolean seeded;
    private boolean lastNight;
    private int batLevel = -1, plugType;
    private float batTemp = Float.NaN;
    private long rescueShownAt;
    private PowerManager.WakeLock wakeLock;
    private KeyguardManager.KeyguardLock keyguardLock;

    Controller(App app) {
        this.app = app;
        prefs = app.getSharedPreferences("desk", Context.MODE_PRIVATE);
        pm = (PowerManager) app.getSystemService(Context.POWER_SERVICE);
        config = loadConfig();
    }

    void start() {
        chime.prepare();
        link.setKnownRev(-1);   // nach App-Start immer frische Konfiguration holen
        link.start();
        leds.start();
        applyConfigToLeds(config);
        readBattery();
        if (plugged) waitUntil = SystemClock.elapsedRealtime() + config.bootGraceS * 1000L;
        applySystemSettings(config);
        try {
            AudioManager am = (AudioManager) app.getSystemService(Context.AUDIO_SERVICE);
            am.setStreamVolume(AudioManager.STREAM_MUSIC, am.getStreamMaxVolume(AudioManager.STREAM_MUSIC), 0);
        } catch (Exception ignored) {
            // nur Komfort
        }
        main.post(tick);
        Rescue.showNotification(app);
    }

    /**
     * Über die Benachrichtigung zurückgeholt: kurz warten, bis die vorher vorne liegende App im Hintergrund ist,
     * dann alle Hintergrund-Apps beenden.
     */
    void rescue() {
        Log.i(TAG, "Notausgang: zurück zur App, Hintergrund-Apps schließen");
        main.postDelayed(new Runnable() {
            @Override
            public void run() {
                int n = Rescue.killBackground(app);
                Rescue.showNotification(app);
                android.widget.Toast.makeText(app, n > 0 ? n + " Hintergrund-Apps geschlossen" : "Zurück in Desk Companion",
                        android.widget.Toast.LENGTH_SHORT).show();
            }
        }, 1500);
    }

    // ------------------------------------------------------------ Activity
    void attach(MainActivity a, DisplayView v) {
        activity = a;
        view = v;
        v.setConfig(config);
        v.setWeather(weather);
        v.setClip(clip);
        v.setSuggest(suggest);
        v.setAsk(ask);
        a.applyOrientation();
        Frame f = latest;
        if (f != null) v.onFrame(f);
        evaluate(true);
    }

    void detach(MainActivity a) {
        if (activity == a) {
            activity = null;
            view = null;
        }
    }

    // ------------------------------------------------------------ Link.Sink
    @Override
    public void onFrame(Frame f, String transport) {
        lastFrameAt = SystemClock.elapsedRealtime();
        if (f.hasAsk) {
            ask = f.ask;
            askDirty = true;
        } else if (ask != null && !"push".equals(transport)) {
            ask = null;             // ohne Push käme die Antwort nicht an und das Pop-up bliebe stehen
            askDirty = true;
        }
        if (f.hasSg) {
            link.setKnownSg(f.sgRev);
            suggest = f.sg;
            sgDirty = true;
        }
        if (f.hasCl) {
            link.setKnownCl(f.clRev);
            clip = f.cl;
            clDirty = true;
        }
        if (f.hasWx) {
            link.setKnownWx(f.wxRev);
            if (f.wx != null) f.wx.serial = ++wxSerial;
            weather = f.wx;
            wxDirty = true;
        }
        if (f.cfg != null) {
            link.setKnownRev(f.cfg.rev);
            final Config c = f.cfg;
            prefs.edit().putString("cfg", c.json).apply();
            main.post(new Runnable() {
                @Override
                public void run() {
                    applyConfig(c);
                }
            });
        }
        latest = f;
        if (!applyPosted) {
            applyPosted = true;
            main.post(applyFrame);
        }
    }

    private final Runnable applyFrame = new Runnable() {
        @Override
        public void run() {
            applyPosted = false;
            Frame f = latest;
            if (f == null) return;
            if (!seeded) {
                seeded = true;
                lastChimeSeq = f.chimeSeq;
                lastCmdSeq = f.cmdSeq;
            }
            if (f.chimeSeq != lastChimeSeq) {
                lastChimeSeq = f.chimeSeq;
                if (f.chimeKind != null) ring(f.chimeKind, f.night);
            }
            if (f.cmdSeq != lastCmdSeq) {
                lastCmdSeq = f.cmdSeq;
                if (f.cmdName != null) command(f.cmdName);
            }
            if (view != null) {
                if (wxDirty) {
                    wxDirty = false;
                    view.setWeather(weather);
                }
                if (clDirty) {
                    clDirty = false;
                    view.setClip(clip);
                }
                if (sgDirty) {
                    sgDirty = false;
                    view.setSuggest(suggest);
                }
                if (askDirty) {
                    askDirty = false;
                    view.setAsk(ask);
                }
                view.onFrame(f);
            }
            if (f.night != lastNight) {
                lastNight = f.night;
                if (activity != null) activity.applyBrightness();
            }
            // Verbindung steht: Boot-/Wake-Wartezeit ist verbraucht. Reißt sie ab,
            // greift ab jetzt der 10-s-Auto-Sleep.
            waitUntil = 0;
            feedLeds(f);
            if (!everConnected) Log.i(TAG, "Erste Daten von der Bridge (" + link.transport + ")");
            everConnected = true;
            evaluate(false);
        }
    };

    @Override
    public String statusJson() {
        try {
            JSONObject o = new JSONObject();
            o.put("id", Build.SERIAL != null ? Build.SERIAL : "phone");
            o.put("app", BuildConfig.VERSION_NAME);
            o.put("model", Build.MODEL);
            o.put("android", Build.VERSION.RELEASE);
            if (batLevel >= 0) o.put("bat", batLevel);
            if (!Float.isNaN(batTemp)) o.put("temp", Math.round(batTemp * 10) / 10.0);
            o.put("plug", plugType == BatteryManager.BATTERY_PLUGGED_USB ? "usb"
                    : plugType == BatteryManager.BATTERY_PLUGGED_AC ? "ac" : (plugged ? "ja" : "nein"));
            o.put("led", leds.status);
            o.put("leds", leds.names.length() > 80 ? leds.names.substring(0, 80) : leds.names);
            if (leds.rootOk != null) o.put("root", leds.rootOk.booleanValue());
            DisplayView v = view;
            if (v != null) {
                o.put("fps", Math.round(v.fps));
                o.put("w", v.getWidth());
                o.put("h", v.getHeight());
            }
            o.put("screen", pm.isScreenOn());
            o.put("mode", presence);
            o.put("transport", link.transport);
            o.put("rev", config.rev);
            return o.toString();
        } catch (Exception e) {
            return "{}";
        }
    }

    // ----------------------------------------------------------- Konfiguration
    private Config loadConfig() {
        String s = prefs.getString("cfg", null);
        if (s != null) {
            try {
                Config c = Config.parse(new JSONObject(s));
                c.rev = -1;
                return c;
            } catch (Exception e) {
                Log.w(TAG, "Gespeicherte Konfiguration defekt: " + e);
            }
        }
        return new Config();
    }

    private void applyConfig(Config c) {
        Config old = config;
        config = c;
        if (view != null) view.setConfig(c);
        applyConfigToLeds(c);
        if (old == null || old.sleepTimeoutS != c.sleepTimeoutS) applySystemSettings(c);
        if (activity != null) {
            activity.applyBrightness();
            activity.applyOrientation();
        }
        Log.i(TAG, "Konfiguration rev " + c.rev + " übernommen (" + c.paletteName + ")");
    }

    String orientation() {
        return config.orientation;
    }

    private void applyConfigToLeds(Config c) {
        leds.enabled = c.ledEnabled;
        leds.maxBrightness = c.ledMax;
        leds.activeMode = c.ledActive;
        leds.idleMode = c.ledIdle;
        leds.alertBlink = c.ledAlertBlink;
        leds.nightOff = c.nightLedOff;
        leds.accent = c.accent;
        leds.speed = c.speed;
        int count = 0;
        for (int d : c.dots) if (Colors.luma(d) > 0.18f) count++;
        int[] pal = new int[Math.max(1, count)];
        int k = 0;
        for (int d : c.dots) if (Colors.luma(d) > 0.18f && k < pal.length) pal[k++] = d;
        if (k == 0) pal[0] = c.accent;
        leds.palette = pal;
    }

    /** Bildschirm-Timeout (Auto-Sleep nach 15 s) und "Beim Laden wach bleiben" aus. */
    private void applySystemSettings(Config c) {
        try {
            Settings.System.putInt(app.getContentResolver(), Settings.System.SCREEN_OFF_TIMEOUT, c.sleepTimeoutS * 1000);
            //noinspection deprecation – auf Android 4.0 noch in Settings.System
            Settings.System.putInt(app.getContentResolver(), Settings.System.STAY_ON_WHILE_PLUGGED_IN, 0);
        } catch (Exception e) {
            Log.w(TAG, "Systemeinstellungen nicht änderbar: " + e.getMessage());
        }
    }

    /** Displayhelligkeit 0..1 (nachts gedimmt). */
    float displayBrightness() {
        Frame f = latest;
        Config c = config;
        return f != null && f.night ? c.nightBrightness : c.brightness;
    }

    // --------------------------------------------------------------- Präsenz
    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            readBattery();
            evaluate(false);
            Frame f = latest;
            if (f != null) feedLeds(f);
            if (view != null) {
                view.kick();
                view.phone.transport = link.transport;
                view.phone.lastFrameAt = lastFrameAt;
            }
            // Notausgang-Benachrichtigung alle 30 s neu setzen: das System räumt sie sonst gelegentlich weg
            // (z. B. nach dem Beenden der Hintergrund-Apps). notify() mit gleicher ID ist still und billig.
            long now = SystemClock.elapsedRealtime();
            if (now - rescueShownAt > 30000) {
                rescueShownAt = now;
                Rescue.showNotification(app);
            }
            main.postDelayed(this, TICK_MS);
        }
    };

    /** Entscheidet: wach (Daten oder Warten auf PC) oder schlafen. */
    private void evaluate(boolean force) {
        long now = SystemClock.elapsedRealtime();
        Config c = config;
        boolean linkAlive = lastFrameAt > 0 && now - lastFrameAt < c.linkTimeoutS * 1000L;
        boolean bootWait = !linkAlive && now < waitUntil && plugged;
        // USB-Aussetzer: Daten flossen bis eben – den letzten Stand noch eine Weile zeigen, auch ohne Strom
        boolean dropWait = !linkAlive && everConnected && lastFrameAt > 0
                && now - lastFrameAt < (c.linkTimeoutS + c.dropGraceS) * 1000L;
        boolean waiting = bootWait || dropWait;
        boolean wantAwake = !forcedSleep && (linkAlive || waiting);
        String p = forcedSleep ? "sleep" : linkAlive ? (latest != null && latest.idle ? "idle" : "active")
                : waiting ? "wait" : "sleep";
        presence = p;
        if (view != null) {
            String wt = everConnected ? "Verbindung zum PC unterbrochen …" : "Warte auf PC …";
            view.setPresence(waiting, !wantAwake, wt);
        }
        if (wantAwake != awake || force) {
            boolean wasAwake = awake;
            awake = wantAwake;
            if (activity != null) activity.setKeepScreenOn(wantAwake);
            if (wantAwake && !wasAwake) {
                Log.i(TAG, "Auto-Wake (" + p + ")");
                wakeScreen();
            } else if (!wantAwake && wasAwake) {
                Log.i(TAG, "Auto-Sleep: Keep-Screen-On aus, LEDs aus");
            }
        }
        if (!wantAwake) leds.mode = LedController.Mode.OFF;
        else if (waiting) leds.mode = LedController.Mode.WAITING;
    }

    private void feedLeds(Frame f) {
        if (!awake) {
            leds.mode = LedController.Mode.OFF;
            return;
        }
        boolean idleShown = view != null ? view.showingIdle() : f.idle;
        if (presence.equals("wait")) leds.mode = LedController.Mode.WAITING;
        else leds.mode = idleShown ? LedController.Mode.IDLE : LedController.Mode.ACTIVE;
        Frame.Task t = f.primaryTask();
        leds.taskRunning = t != null && "running".equals(t.state);
        leds.progress = t != null ? t.progress : Float.NaN;
        leds.load = Float.isNaN(f.cpu) ? 0f : f.cpu;
        leds.claudeWorking = f.act.working;
        leds.alert = ask != null || f.alert != null && !f.alert.opened;   // angetippt: nicht mehr blinken
        leds.night = f.night;
    }

    void onPower(boolean connected) {
        readBattery();
        plugged = connected;
        if (connected) {
            forcedSleep = false;
            waitUntil = SystemClock.elapsedRealtime() + config.bootGraceS * 1000L;
            Log.i(TAG, "USB-Strom an – Display an, warte auf die Bridge");
            wakeScreen();
            bringToFront();
        } else {
            Log.i(TAG, "USB-Strom weg – Auto-Sleep");
            waitUntil = 0;
        }
        evaluate(true);
    }

    void wakeRequested() {
        forcedSleep = false;
        waitUntil = Math.max(waitUntil, SystemClock.elapsedRealtime() + 30000L);
        wakeScreen();
        bringToFront();
        evaluate(true);
    }

    void sleepRequested() {
        forcedSleep = true;
        evaluate(true);
    }

    private void wakeScreen() {
        try {
            if (wakeLock == null) {
                //noinspection deprecation – SCREEN_BRIGHT_WAKE_LOCK ist auf API 15 der Weg zum Einschalten
                wakeLock = pm.newWakeLock(PowerManager.SCREEN_BRIGHT_WAKE_LOCK
                        | PowerManager.ACQUIRE_CAUSES_WAKEUP | PowerManager.ON_AFTER_RELEASE, "desk:wake");
                wakeLock.setReferenceCounted(false);
            }
            wakeLock.acquire(4000);
        } catch (Exception e) {
            Log.w(TAG, "WakeLock: " + e);
        }
        disableKeyguard();
    }

    @SuppressWarnings("deprecation")
    void disableKeyguard() {
        try {
            if (keyguardLock == null) {
                KeyguardManager km = (KeyguardManager) app.getSystemService(Context.KEYGUARD_SERVICE);
                keyguardLock = km.newKeyguardLock("desk-companion");
            }
            keyguardLock.disableKeyguard();
        } catch (Exception e) {
            Log.w(TAG, "Keyguard: " + e.getMessage());
        }
    }

    private void bringToFront() {
        if (activity != null) return;
        Intent i = new Intent(app, MainActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
        try {
            app.startActivity(i);
        } catch (Exception e) {
            Log.w(TAG, "Activity-Start: " + e);
        }
    }

    private void readBattery() {
        Intent b = app.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (b == null) return;
        plugType = b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0);
        plugged = plugType != 0;
        int level = b.getIntExtra(BatteryManager.EXTRA_LEVEL, -1), scale = b.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
        batLevel = level >= 0 && scale > 0 ? level * 100 / scale : -1;
        int temp = b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Integer.MIN_VALUE);
        batTemp = temp == Integer.MIN_VALUE ? Float.NaN : temp / 10f;
    }

    // ------------------------------------------------------- Befehle & Töne
    private void ring(String kind, boolean night) {
        Config c = config;
        if (night && c.nightMute) return;
        if ("alert".equals(kind) && !c.soundAlert) return;
        if ("reset".equals(kind) && !c.soundReset) return;
        chime.play(kind, c.volume);
    }

    private void command(String name) {
        Log.i(TAG, "Befehl: " + name);
        if ("wake".equals(name)) wakeRequested();
        else if ("sleep".equals(name)) sleepRequested();
        else if ("led_test".equals(name)) leds.test();
        else if ("identify".equals(name)) {
            leds.test();
            if (view != null) view.identify();
            wakeRequested();
        } else if ("open_settings".equals(name)) onEscape();
        else if ("reload".equals(name) && activity != null) activity.recreate();
    }

    // ------------------------------------------------------- DisplayView.Host
    @Override
    public void onTap() {
        if (view == null) return;
        int seq = view.openAlert();
        if (seq >= 0) {
            // Bridge holt das wartende Programm am PC nach vorn; erledigt wird automatisch
            link.sendAction("focus", seq);
            leds.alert = false;
        } else {
            view.peek();
        }
    }

    @Override
    public void onLongPress() {
        int seq = view != null ? view.dismissAlert() : -1;
        if (seq >= 0) {
            link.sendAction("dismiss", seq);
            leds.alert = false;
        } else {
            link.sendAction("long_press");
        }
    }

    @Override
    public void onEscape() {
        Intent i = new Intent(Settings.ACTION_SETTINGS);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            app.startActivity(i);
        } catch (Exception e) {
            Log.w(TAG, "Einstellungen: " + e);
        }
    }

    /** Vom oberen Rand gewischt: Benachrichtigungsleiste aufklappen (die App selbst läuft im Vollbild). */
    @Override
    public void onPullDown() {
        Log.i(TAG, "Statusleiste öffnen");
        Rescue.showNotification(app);   // sicherstellen, dass der Notausgang in der Leiste steht
        rescueShownAt = SystemClock.elapsedRealtime();
        if (activity != null) activity.pullDownStatusBar();
    }

    /** Schnitt-Editor: Abspielen/Stop/Speichern/Verwerfen/KI-Stimme an die Bridge. */
    @Override
    public void onClip(String op, String editJson) {
        Log.i(TAG, "Clip: " + op);
        link.sendClip(op, editJson);
    }

    /** Titel-/Bildauswahl für einen gespeicherten Sound. */
    @Override
    public void onPick(int ti, int ii, boolean skip) {
        Log.i(TAG, skip ? "Vorschläge übersprungen" : "Auswahl: Titel " + ti + ", Bild " + ii);
        link.sendPick(ti, ii, skip);
    }

    /** Genehmigungs-Pop-up beantwortet. */
    @Override
    public boolean onAsk(String id, String what, int n) {
        Log.i(TAG, "Genehmigung: " + what);
        return link.sendAsk(id, what, n);
    }

    /** Einstellungsseite: Teilupdate an die Bridge (prüft und speichert wie das Web-UI). */
    @Override
    public void onSetting(String json) {
        Log.i(TAG, "Einstellung: " + json);
        link.sendSet(json);
    }
}
