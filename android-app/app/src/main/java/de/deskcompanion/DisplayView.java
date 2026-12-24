package de.deskcompanion;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.os.SystemClock;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;
import android.view.animation.AccelerateDecelerateInterpolator;

/**
 * Die einzige View der App: zeichnet per Hardware-Canvas mit bis zu 60 FPS.
 *
 * <ul>
 * <li>Aktiv-Modus ({@link ActiveScene}) und Idle: Slime-Matrix ({@link MatrixScene}),
 * Punktkugel oder Formen ({@link ShowScene}) – fest oder im Wechsel.</li>
 * <li>Morph in ~1 s: die Punkte der Ringe/Balken fliegen ins Raster (und zurück).</li>
 * <li>Warten auf den PC: gedimmte Matrix + Hinweis. Standby: Ausblenden nach Schwarz,
 * danach ruht die Render-Schleife (spart Strom, Display geht nach 15 s aus).</li>
 * <li>Touch: Kugel/Formen mit dem Finger in jede Richtung drehen (mit Schwung).</li>
 * <li>Touch: Tippen = beim Alert das wartende Programm am PC öffnen, sonst Ansicht 20 s
 * umschalten; lange drücken = Alert verwerfen bzw. konfigurierbare Aktion;
 * 3 s links oben = Android-Einstellungen (Notausgang); vom oberen Rand nach unten wischen =
 * Statusleiste/Benachrichtigungen öffnen.</li>
 * </ul>
 * Alles wird in Design-Einheiten 854 × 480 (quer) bzw. 480 × 854 (hochkant) gezeichnet
 * und auf die echte Größe skaliert; die Activity dreht mit dem Lagesensor.
 */
final class DisplayView extends View {
    interface Host {
        void onTap();

        void onLongPress();

        void onEscape();

        void onPullDown();

        /** Einstellung auf der Einstellungsseite geändert: JSON-Teilupdate für die Bridge. */
        void onSetting(String json);

        /** Schnitt-Editor: op = play | stop | save | discard | voice, edit = Schnitt als JSON oder null. */
        void onClip(String op, String editJson);

        /** Titel-/Bildauswahl nach dem Speichern: ti/ii = Index (-1 = behalten/Wellenform), skip = nichts ändern. */
        void onPick(int ti, int ii, boolean skip);

        /** Genehmigungs-Pop-up: what = allow | deny | later, n = Antwort (-1 = keine). @return false = wird nachgereicht. */
        boolean onAsk(String id, String what, int n);
    }

    private final Host host;
    final MatrixScene matrix = new MatrixScene();
    final ActiveScene active = new ActiveScene();
    final ShowScene show = new ShowScene();
    final PhoneScene phone;
    final SettingsScene settings;
    final ClipScene clipEd;
    final PickScene picker;
    final AskScene asker;
    private boolean clipSaving;
    private String pickDone;
    private String flashText;
    private float flashT = 99f;
    final WeatherScene weather = new WeatherScene();

    // Wisch-Seiten im Kreis: PC (Werte/Animation), Wetter (wenn an), dieses Handy, Einstellungen
    static final int P_MAIN = 0, P_WEATHER = 1, P_PHONE = 2, P_SETTINGS = 3;
    private int[] pages = {P_MAIN, P_WEATHER, P_PHONE, P_SETTINGS};
    private static final long PAGE_RETURN_MS = 60000;   // ohne Berührung zurück zur PC-Seite
    private int page;            // Index in pages
    private boolean autoReturn;  // läuft gerade die Rückkehr zur PC-Seite (ggf. über mehrere Seiten)
    private Frame.Weather weatherData;
    private float slide, slideTarget;   // Verschiebung der aktuellen Seite in Design-Einheiten
    private boolean paging;
    private long pageTouchedAt;
    private int lastAlertSeq = -1;
    // Idle-Animation, die gerade läuft: 0 = Matrix, sonst ShowScene.KUGEL / FORMEN
    private int idleScene;
    private int cycleIdx;
    private float cycleAcc;
    private final Paint overlay = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint caption = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();

    // Morph (0 = Aktiv, 1 = Matrix)
    private float morph = 1f;
    private boolean targetIdle = true, morphing;
    private final ValueAnimator morphAnim = ValueAnimator.ofFloat(0f, 1f);
    private float morphFrom, morphTo;
    private float[] ax = new float[0], ay = new float[0], ar = new float[0];
    private int[] acol = new int[0];

    // Präsenz
    private final Smooth standby = new Smooth(1400);   // 0 sichtbar, 1 schwarz
    private final Smooth dim = new Smooth(900);        // Matrix-Abdunklung beim Warten
    private boolean sleeping, waiting;
    private String waitText = "Warte auf PC …";

    // Schleife
    private boolean running, loopIdle;
    private long lastNanos;
    private long lastDrawAt;   // uptimeMillis des letzten onDraw (für den Wachhund)
    private int fpsTarget = 60;
    private int frames;
    private long fpsStart;
    volatile float fps;

    // Skalierung Design -> Pixel
    private float scale = 1f, offX, offY;
    private float dw = 854f, dh = 480f;

    // Daten
    private Frame frame;
    private Config cfg = new Config();
    private long peekUntil;
    private boolean peekIdle;
    private int dismissedSeq = -1, openedSeq = -1;
    private float identifyT = 99f;

    // Touch
    private float downX, downY, rippleX, rippleY, rippleT = 9f, rippleMax = 40f;
    private float lastX, lastY;
    private boolean rotating;   // Finger dreht die 3D-Form
    private long downAt;
    private boolean longFired, inCorner, fromTop, askTouch;
    private final Runnable longPress = new Runnable() {
        @Override
        public void run() {
            if (inCorner || page != 0 || slide != 0f) return;
            longFired = true;
            ripple(downX, downY, 90f);
            host.onLongPress();
        }
    };
    private final Runnable escape = new Runnable() {
        @Override
        public void run() {
            longFired = true;
            host.onEscape();
        }
    };

    DisplayView(Context ctx, Host host) {
        super(ctx);
        this.host = host;
        phone = new PhoneScene(ctx.getApplicationContext());
        clipEd = new ClipScene(new ClipScene.Sender() {
            @Override
            public void clip(String op, String editJson) {
                if ("save".equals(op)) clipSaving = true;
                if ("discard".equals(op)) clipSaving = false;
                DisplayView.this.host.onClip(op, editJson);
            }
        });
        picker = new PickScene(new PickScene.Sender() {
            @Override
            public void pick(int ti, int ii, boolean skip) {
                pickDone = skip ? "Bleibt bei Wellenform" : "Titel und Bild übernommen";
                DisplayView.this.host.onPick(ti, ii, skip);
            }
        });
        asker = new AskScene(new AskScene.Sender() {
            @Override
            public boolean ask(String id, String what, int n) {
                return DisplayView.this.host.onAsk(id, what, n);
            }
        });
        settings = new SettingsScene(this, new SettingsScene.Sender() {
            @Override
            public void send(String json) {
                DisplayView.this.host.onSetting(json);
            }
        });
        setKeepScreenOn(false);
        setFocusable(true);
        caption.setTextAlign(Paint.Align.CENTER);
        caption.setTextSize(17f);
        overlay.setStyle(Paint.Style.FILL);
        morphAnim.setInterpolator(new AccelerateDecelerateInterpolator());
        morphAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator a) {
                morph = morphFrom + (morphTo - morphFrom) * a.getAnimatedFraction();
            }
        });
        morphAnim.addListener(new AnimatorListenerAdapter() {
            @Override
            public void onAnimationEnd(Animator a) {
                morph = morphTo;
                morphing = false;
            }
        });
        standby.snap(0f);
        dim.snap(1f);
    }

    // ------------------------------------------------------------- Eingänge
    void setConfig(Config c) {
        cfg = c;
        matrix.configure(c);
        show.configure(c);
        active.setConfig(c);
        phone.setConfig(c);
        settings.setConfig(c);
        clipEd.setConfig(c);
        picker.setConfig(c);
        asker.setConfig(c);
        weather.setConfig(c);
        active.setWeather(c.weatherOn ? weatherData : null);
        int[] want = c.weatherOn ? new int[]{P_MAIN, P_WEATHER, P_PHONE, P_SETTINGS} : new int[]{P_MAIN, P_PHONE, P_SETTINGS};
        if (want.length != pages.length) {
            int cur = pageId();
            pages = want;
            page = 0;
            for (int i = 0; i < pages.length; i++) if (pages[i] == cur) page = i;
            slide = slideTarget = 0f;
            paging = false;
        }
        fpsTarget = c.fps;
        if (ax.length != matrix.count()) allocAnchors();
        wake();
    }

    /** Neuer Clip-Stand: Editor öffnen (neuer Clip) bzw. schließen (gespeichert/verworfen). */
    void setClip(Frame.Clip c) {
        boolean was = clipEd.active();
        clipEd.setClip(c);
        if (was && !clipEd.active()) {
            flash(clipSaving ? "Gespeichert – liegt auf dem nächsten freien Stream-Deck-Platz" : "Clip verworfen");
            clipSaving = false;
        } else if (!was && clipEd.active()) {
            clipSaving = false;
        }
        wake();
    }

    /** Titel-/Bildvorschläge: Auswahl öffnen, aktualisieren oder schließen. */
    void setSuggest(Frame.Suggest s) {
        boolean was = picker.active();
        picker.setSuggest(s);
        if (was && !picker.active()) {
            flash(pickDone != null ? pickDone : "Auswahl geschlossen");
            pickDone = null;
        }
        wake();
    }

    /** Genehmigung/Rückfrage von Claude: Pop-up öffnen, aktualisieren oder schließen (null). */
    void setAsk(Frame.Ask a) {
        if (asker.setAsk(a)) {      // geht gerade auf: laufende Berührung darunter abbrechen
            cancelPress();
            longFired = true;
            fromTop = false;
            paging = false;
            slideTarget = 0f;
            settings.cancel();
            clipEd.cancel();
            picker.cancel();
            if (rotating) {
                rotating = false;
                show.release();
            }
        }
        wake();
    }

    private boolean askShown() {
        return connected() && asker.active();
    }

    private void flash(String s) {
        flashText = s;
        flashT = 0f;
        wake();
    }

    private void drawFlash(Canvas c, float dt) {
        if (flashText == null || flashT > 3.5f) return;
        flashT += dt;
        float a = flashT < 3f ? 1f : Math.max(0f, 1f - (flashT - 3f) / 0.5f);
        caption.setTextSize(17f);
        float tw = caption.measureText(flashText);
        float cx = dw / 2f, cy = dh - 44f;
        rect.set(cx - tw / 2f - 22f, cy - 24f, cx + tw / 2f + 22f, cy + 14f);
        overlay.setColor(Colors.alpha(0xE0202020, a));
        c.drawRoundRect(rect, 19f, 19f, overlay);
        caption.setColor(Colors.alpha(Colors.TEXT, a));
        c.drawText(flashText, cx, cy + 1f, caption);
    }

    void setWeather(Frame.Weather w) {
        weatherData = w;
        weather.setWeather(w);
        active.setWeather(cfg.weatherOn ? w : null);
        wake();
    }

    private int pageId() {
        return pages[Math.min(page, pages.length - 1)];
    }

    private int pageCount() {
        return pages.length;
    }

    void onFrame(Frame f) {
        if (f.alert != null && f.alert.seq == dismissedSeq) f.alert = null; // lokal schon verworfen
        if (f.alert != null && f.alert.seq == openedSeq) f.alert.opened = true; // lokal schon angetippt
        frame = f;
        active.onFrame(f);
        if (f.hasClp) clipEd.onLive(f.clPlay, f.clPos);
        else clipEd.onLive(false, -1);
        weather.setClock(f.localMs, f.serverMs, f.receivedAt);
        // neuer Alert: sofort zurück auf die PC-Seite, damit er nicht hinter den Wisch-Seiten verschwindet
        if (f.alert != null && f.alert.seq != lastAlertSeq) {
            lastAlertSeq = f.alert.seq;
            goHome();
        }
        wake();
    }

    private void goHome() {
        autoReturn = false;
        setPage(0);
        slide = slideTarget = 0f;
        paging = false;
    }

    private void setPage(int p) {
        if (pageId() == P_SETTINGS && pages[p] != P_SETTINGS) settings.reset();   // Auswahl schließen, Offenes senden
        page = p;
    }

    private boolean connected() {
        return frame != null && !waiting && !sleeping;
    }

    void setPresence(boolean waiting, boolean sleeping, String waitText) {
        boolean changed = waiting != this.waiting || sleeping != this.sleeping
                || (waitText != null && !waitText.equals(this.waitText));
        if (!changed) return;
        this.waiting = waiting;
        if (waitText != null) this.waitText = waitText;
        active.setWaiting(waiting ? this.waitText : null);
        dim.set(waiting ? 0.55f : 1f);
        if (sleeping != this.sleeping) {
            this.sleeping = sleeping;
            standby.set(sleeping ? 1f : 0f);
            if (sleeping) goHome();
        }
        wake();
    }

    boolean showingIdle() {
        return morph > 0.5f;
    }

    /** Lange drücken bei Alert: sofort lokal ausblenden. @return Alert-Nummer oder -1. */
    int dismissAlert() {
        if (frame == null || frame.alert == null) return -1;
        int seq = frame.alert.seq;
        dismissedSeq = seq;
        frame.alert = null;
        active.onFrame(frame);
        return seq;
    }

    /** Tippen bei Alert: sofort als "geöffnet" zeigen (ruhiges Banner). @return Alert-Nummer oder -1. */
    int openAlert() {
        if (frame == null || frame.alert == null) return -1;
        openedSeq = frame.alert.seq;
        frame.alert.opened = true;
        active.onFrame(frame);
        return openedSeq;
    }

    void peek() {
        boolean nowIdle = targetIdle;
        peekIdle = !nowIdle;
        peekUntil = SystemClock.elapsedRealtime() + 20000;
        wake();
    }

    void identify() {
        identifyT = 0f;
        wake();
    }

    private boolean effectiveIdle() {
        if (waiting || frame == null) return true;
        if (frame.alert != null) return false;
        if (SystemClock.elapsedRealtime() < peekUntil) return peekIdle;
        return frame.idle;
    }

    private void allocAnchors() {
        int n = Math.max(matrix.count(), ShowScene.N);
        ax = new float[n];
        ay = new float[n];
        ar = new float[n];
        acol = new int[n];
    }

    private void startMorph(boolean toIdle) {
        targetIdle = toIdle;
        if (ax.length < Math.max(matrix.count(), ShowScene.N)) allocAnchors();
        if (show.leaving()) {
            show.cancelLeave();
            idleScene = 0;
        }
        if (toIdle && morph <= 0.001f) setScene(wantedScene());
        if (idleScene == 0) {
            active.anchors(ax, ay, ar, acol, matrix.order, matrix.count());
        } else {
            show.step(0f);
            show.sortByX();
            active.anchors(ax, ay, ar, acol, show.xOrder, ShowScene.N);
        }
        morphFrom = morph;
        morphTo = toIdle ? 1f : 0f;
        morphAnim.cancel();
        morphing = true;
        morphAnim.setDuration(Math.max(120L, (long) (cfg.morphMs * Math.abs(morphTo - morphFrom))));
        morphAnim.start();
    }

    // --------------------------------------------------------------- Schleife
    void resume() {
        running = true;
        loopIdle = true;   // Schleife immer neu anstoßen – ein Frame während der Pause hat sie beendet
        wake();
    }

    void pause() {
        running = false;
    }

    private void wake() {
        if (running && loopIdle) {
            loopIdle = false;
            lastNanos = 0;
            lastDrawAt = SystemClock.uptimeMillis();
            invalidate();
        }
    }

    /**
     * Wachhund (vom Controller-Takt aufgerufen): Die Schleife soll laufen, aber seit über 1,5 s kam kein
     * onDraw mehr – z. B. weil ein invalidate() verpufft ist, während das Fenster kurz verdeckt oder
     * pausiert war. Dann neu anstoßen, statt für immer das letzte Bild stehen zu lassen.
     */
    void kick() {
        if (!running || loopIdle) return;
        long now = SystemClock.uptimeMillis();
        if (now - lastDrawAt < 1500) return;
        Log.w("DeskView", "Zeichenschleife stand " + (now - lastDrawAt) + " ms – neu angestoßen");
        lastDrawAt = now;
        lastNanos = 0;
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        boolean portrait = h > w;   // Handy steht auf der Schmalseite
        dw = portrait ? 480f : 854f;
        dh = portrait ? 854f : 480f;
        active.setSize(dw, dh);
        phone.setSize(dw, dh);
        settings.setSize(dw, dh);
        clipEd.setSize(dw, dh);
        picker.setSize(dw, dh);
        asker.setSize(dw, dh);
        weather.setSize(dw, dh);
        if (slide != 0f) slide = slideTarget = 0f;
        scale = Math.min(w / dw, h / dh);
        offX = (w - dw * scale) / 2f;
        offY = (h - dh * scale) / 2f;
        matrix.setSize(dw, dh);
        show.setSize(dw, dh);
        if (ax.length < Math.max(matrix.count(), ShowScene.N)) allocAnchors();
        if (morphing && idleScene == 0) active.anchors(ax, ay, ar, acol, matrix.order, matrix.count());
        else if (morphing) {
            show.step(0f);
            show.sortByX();
            active.anchors(ax, ay, ar, acol, show.xOrder, ShowScene.N);
        }
    }

    @Override
    protected void onDraw(Canvas c) {
        long now = System.nanoTime();
        lastDrawAt = SystemClock.uptimeMillis();
        float dt = lastNanos == 0 ? 1f / 60f : Math.min(0.05f, (now - lastNanos) / 1e9f);
        lastNanos = now;
        c.drawColor(Colors.BLACK);
        c.save();
        c.translate(offX, offY);
        c.scale(scale, scale);

        updatePaging(dt);
        if (page == 0 && slide == 0f) {
            drawMain(c, dt);
        } else {
            drawPageAt(c, page, slide, dt);
            if (slide < 0f) drawPageAt(c, (page + 1) % pageCount(), slide + dw, dt);
            else if (slide > 0f) drawPageAt(c, (page + pageCount() - 1) % pageCount(), slide - dw, dt);
        }
        if (page != 0 || slide != 0f) drawPageDots(c);

        if (clipEd.active()) clipEd.draw(c, dt);
        else if (picker.active()) picker.draw(c, dt);
        if (askShown()) asker.draw(c);
        drawFlash(c, dt);
        if (waiting && !sleeping) drawWaiting(c);
        drawRipple(c, dt);
        if (identifyT < 3f) drawIdentify(c, dt);
        float sb = standby.get();
        if (sb > 0.002f) {
            overlay.setColor(Colors.alpha(Colors.BLACK, sb));
            c.drawRect(0, 0, dw, dh, overlay);
            if (sb < 0.98f && sleeping) {
                caption.setColor(Colors.alpha(Colors.DIM, (1f - sb) * 0.9f));
                c.drawText("Standby", dw / 2f, dh / 2f + 6f, caption);
            }
        }
        c.restore();

        // FPS messen
        frames++;
        long ms = SystemClock.elapsedRealtime();
        if (fpsStart == 0) fpsStart = ms;
        if (ms - fpsStart >= 2000) {
            fps = frames * 1000f / (ms - fpsStart);
            phone.fps = fps;
            frames = 0;
            fpsStart = ms;
        }
        // nächster Frame
        if (!running) {
            loopIdle = true;  // pausiert: resume()/wake() startet die Schleife wieder
            return;
        }
        if (sleeping && sb >= 0.995f && !morphing) {
            loopIdle = true; // komplett schwarz: Schleife ruht bis zum nächsten wake()
            return;
        }
        int fpsNow = fpsTarget;
        if (pageId() == P_WEATHER && slide == 0f && !paging) {
            fpsNow = Math.min(fpsTarget, cfg.weatherAnim ? 30 : 5);   // Himmel braucht keine 60 FPS – schont das Handy
        }
        if (askShown()) fpsNow = Math.max(fpsNow, 30);
        if (fpsNow >= 58) {
            invalidate();
        } else {
            long spent = (System.nanoTime() - now) / 1000000L;
            postInvalidateDelayed(Math.max(1L, 1000L / fpsNow - spent));
        }
    }

    // ---------------------------------------------------------- Wisch-Seiten
    private void drawPageAt(Canvas c, int p, float off, float dt) {
        c.save();
        c.translate(off, 0f);
        c.clipRect(0f, 0f, dw, dh);
        int id = pages[p];
        if (id == P_MAIN) drawMain(c, dt);
        else if (id == P_WEATHER) weather.draw(c, dt, connected());
        else if (id == P_PHONE) phone.draw(c, dt);
        else settings.draw(c, dt, connected());
        c.restore();
    }

    /** Einrasten nach dem Loslassen (weich) und Rückkehr zur PC-Seite nach einer Minute ohne Berührung. */
    private void updatePaging(float dt) {
        if (paging) return;
        if (page != 0 && slideTarget == 0f && slide == 0f
                && (autoReturn || SystemClock.uptimeMillis() - pageTouchedAt > PAGE_RETURN_MS)) {
            autoReturn = true;
            slideTarget = page <= pageCount() / 2 ? dw : -dw;   // auf kürzestem Weg zurück zu Seite 0
        }
        if (slide == slideTarget) return;
        slide += (slideTarget - slide) * Math.min(1f, dt * 14f);
        if (Math.abs(slideTarget - slide) < 0.8f) {
            if (slideTarget <= -dw + 1f) setPage((page + 1) % pageCount());
            else if (slideTarget >= dw - 1f) setPage((page + pageCount() - 1) % pageCount());
            slide = slideTarget = 0f;
            if (page == 0) autoReturn = false;
            if (!autoReturn) pageTouchedAt = SystemClock.uptimeMillis();
        }
    }

    private void drawPageDots(Canvas c) {
        float pos = page - slide / dw;   // fließende Position fürs Mitwandern
        float cx = dw / 2f, y = dh - 13f;
        int n = pageCount();
        for (int i = 0; i < n; i++) {
            float d = Math.abs(i - pos);
            d = Math.min(d, n - d);
            float on = Math.max(0f, 1f - d);
            overlay.setColor(Colors.lerp(Colors.FAINT, cfg.accent, on));
            c.drawCircle(cx + (i - (n - 1) / 2f) * 18f, y, 3.5f + 1.5f * on, overlay);
        }
    }

    private void drawMain(Canvas c, float dt) {
        boolean wantIdle = effectiveIdle();
        if (wantIdle != targetIdle) startMorph(wantIdle);
        float m = morph;
        boolean settled = !morphing;
        boolean idleSettled = settled && m >= 0.999f;
        updateIdleScene(dt, idleSettled, settled && m <= 0.001f);
        boolean matrixShown = idleScene == 0 || show.leaving();
        matrix.step(dt, idleSettled && idleScene == 0);
        if (idleScene != 0) show.step(dt);
        float d = dim.get();
        if (idleSettled) {
            if (matrixShown && !show.leaving()) matrix.draw(c, 1f, d);
            else show.draw(c, d);
        } else if (settled && m <= 0.001f) {
            active.draw(c, 1f, dt);
        } else {
            float aa = targetIdle ? 1f - smooth(0f, 0.45f, m) : smooth(0.55f, 1f, 1f - m);
            if (aa > 0.01f) active.draw(c, aa, dt);
            if (idleScene == 0) matrix.drawMorph(c, m, ax, ay, ar, acol);
            else show.drawMorph(c, m, ax, ay, ar, acol);
        }
    }

    // ------------------------------------------------------- Idle-Animationen
    private int wantedScene() {
        String a = cfg.idleAnim;
        if ("kugel".equals(a)) return ShowScene.KUGEL;
        if ("formen".equals(a)) return ShowScene.FORMEN;
        if ("wechsel".equals(a)) return cycleIdx;
        return 0;
    }

    /** Ohne Übergang (unsichtbar, z. B. in der Aktiv-Ansicht). */
    private void setScene(int s) {
        idleScene = s;
        if (s != 0) {
            show.setMode(s);
            show.snap();
        }
    }

    /** "wechsel" weiterschalten und Wechsel sichtbar überblenden: Punkte fliegen um. */
    private void updateIdleScene(float dt, boolean idleSettled, boolean activeSettled) {
        if (show.leaveDone()) {
            show.cancelLeave();
            idleScene = 0;
        }
        if ("wechsel".equals(cfg.idleAnim) && idleSettled && !show.leaving()) {
            cycleAcc += dt;
            if (cycleAcc >= cfg.cycleMin * 60f) {
                cycleAcc = 0f;
                cycleIdx = (cycleIdx + 1) % 3;
            }
        }
        int want = wantedScene();
        if (want == idleScene || show.leaving()) return;
        if (activeSettled) {
            setScene(want);
        } else if (idleSettled) {
            if (idleScene == 0) {
                show.setMode(want);
                show.enterFrom(matrix.x, matrix.y, matrix.radius(), matrix.scales(), matrix.cur, matrix.count());
                idleScene = want;
            } else if (want == 0) {
                show.leaveTo(matrix.x, matrix.y, matrix.radius(), matrix.scales(), matrix.cur, matrix.count());
            } else {
                show.switchTo(want);
                idleScene = want;
            }
        }
    }

    private static float smooth(float e0, float e1, float x) {
        float t = (x - e0) / (e1 - e0);
        t = t < 0 ? 0 : (t > 1 ? 1 : t);
        return t * t * (3 - 2 * t);
    }

    private void drawWaiting(Canvas c) {
        float pulse = 0.5f + 0.5f * (float) Math.sin(SystemClock.elapsedRealtime() / 400.0);
        caption.setTextSize(17f);
        float tw = caption.measureText(waitText);
        float cx = dw / 2f, cy = dh - 40f;
        rect.set(cx - tw / 2f - 34f, cy - 22f, cx + tw / 2f + 18f, cy + 16f);
        overlay.setColor(0xD8000000);
        c.drawRoundRect(rect, 19f, 19f, overlay);
        overlay.setColor(Colors.alpha(cfg.accent, 0.4f + 0.6f * pulse));
        c.drawCircle(cx - tw / 2f - 16f, cy - 3f, 5f, overlay);
        caption.setColor(Colors.TEXT);
        c.drawText(waitText, cx + 8f, cy + 3f, caption);
    }

    private void drawIdentify(Canvas c, float dt) {
        identifyT += dt;
        float a = identifyT < 2.4f ? 1f : Math.max(0f, 1f - (identifyT - 2.4f) / 0.6f);
        overlay.setColor(Colors.alpha(cfg.accent, a * (0.6f + 0.4f * (float) Math.abs(Math.sin(identifyT * 6)))));
        rect.set(8f, 8f, dw - 8f, dh - 8f);
        overlay.setStyle(Paint.Style.STROKE);
        overlay.setStrokeWidth(10f);
        c.drawRoundRect(rect, 18f, 18f, overlay);
        overlay.setStyle(Paint.Style.FILL);
        caption.setTextSize(30f);
        float tw = caption.measureText("Desk Companion");
        rect.set(dw / 2f - tw / 2f - 28f, dh / 2f - 42f, dw / 2f + tw / 2f + 28f, dh / 2f + 22f);
        overlay.setColor(Colors.alpha(0xEE000000, a));
        c.drawRoundRect(rect, 18f, 18f, overlay);
        caption.setColor(Colors.alpha(Colors.TEXT, a));
        c.drawText("Desk Companion", dw / 2f, dh / 2f, caption);
        caption.setTextSize(17f);
    }

    private void ripple(float x, float y, float max) {
        rippleX = x;
        rippleY = y;
        rippleT = 0f;
        rippleMax = max;
        wake();
    }

    private void drawRipple(Canvas c, float dt) {
        if (rippleT > 0.45f) return;
        rippleT += dt;
        float u = Math.min(1f, rippleT / 0.45f);
        overlay.setStyle(Paint.Style.STROKE);
        overlay.setStrokeWidth(3f);
        overlay.setColor(Colors.alpha(cfg.accent, 1f - u));
        c.drawCircle(rippleX, rippleY, 10f + rippleMax * u, overlay);
        overlay.setStyle(Paint.Style.FILL);
    }

    // ------------------------------------------------------------------ Touch
    @Override
    public boolean onTouchEvent(MotionEvent e) {
        float x = (e.getX() - offX) / scale, y = (e.getY() - offY) / scale;
        // Genehmigungs-Pop-up liegt über allem. Eine dort begonnene Berührung gehört ihm bis zum Loslassen, auch wenn es
        // zwischendurch schließt – sonst hielte die Seite darunter den Rest für ein Wischen.
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) askTouch = askShown();
        if (askTouch || askShown()) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    asker.down(x, y);
                    break;
                case MotionEvent.ACTION_MOVE:
                    asker.move(x, y);
                    break;
                case MotionEvent.ACTION_UP:
                    String done = asker.up(x, y);
                    if (done != null) flash(done);
                    break;
                case MotionEvent.ACTION_CANCEL:
                    asker.cancel();
                    break;
                default:
                    break;
            }
            pageTouchedAt = SystemClock.uptimeMillis();
            wake();
            return true;
        }
        if (clipEd.active()) {   // Schnitt-Editor liegt über allem und bekommt jede Berührung
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    clipEd.down(x, y);
                    break;
                case MotionEvent.ACTION_MOVE:
                    clipEd.move(x, y);
                    break;
                case MotionEvent.ACTION_UP:
                    clipEd.up(x, y);
                    break;
                case MotionEvent.ACTION_CANCEL:
                    clipEd.cancel();
                    break;
                default:
                    break;
            }
            pageTouchedAt = SystemClock.uptimeMillis();
            wake();
            return true;
        }
        if (picker.active()) {   // Titel-/Bildauswahl liegt ebenfalls über allem
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    picker.down(x, y);
                    break;
                case MotionEvent.ACTION_MOVE:
                    picker.move(x, y);
                    break;
                case MotionEvent.ACTION_UP:
                    picker.up(x, y);
                    break;
                case MotionEvent.ACTION_CANCEL:
                    picker.cancel();
                    break;
                default:
                    break;
            }
            pageTouchedAt = SystemClock.uptimeMillis();
            wake();
            return true;
        }
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = x;
                downY = y;
                lastX = x;
                lastY = y;
                rotating = false;
                paging = false;
                if (slide != 0f && !paging) {   // Einrasten läuft noch: sofort abschließen
                    if (slideTarget <= -dw + 1f) setPage((page + 1) % pageCount());
                    else if (slideTarget >= dw - 1f) setPage((page + pageCount() - 1) % pageCount());
                    slide = slideTarget = 0f;
                }
                downAt = SystemClock.uptimeMillis();
                pageTouchedAt = downAt;
                longFired = false;
                inCorner = x < 110f && y < 110f;
                fromTop = e.getY() < 40f * getResources().getDisplayMetrics().density;   // echter oberer Rand
                postDelayed(longPress, 750);
                if (inCorner) postDelayed(escape, 3000);
                autoReturn = false;
                if (pageId() == P_SETTINGS && slide == 0f) settings.down(x, y);
                return true;
            case MotionEvent.ACTION_MOVE:
                if (fromTop) {
                    if (y - downY > 50f) {
                        fromTop = false;
                        cancelPress();
                        longFired = true;            // kein Tippen beim Loslassen
                        host.onPullDown();
                    }
                    return true;
                }
                if (pageId() == P_SETTINGS && slide == 0f && !paging && settings.move(x, y)) {
                    cancelPress();           // Einstellungen scrollen / Auswahlliste / −/+ halten
                    wake();
                    return true;
                }
                if (!rotating && !paging && !canRotate() && Math.abs(x - downX) > 22f
                        && Math.abs(x - downX) > Math.abs(y - downY) * 1.4f) {
                    paging = true;           // waagerecht gewischt: Seite wechseln
                    cancelPress();
                    if (pageId() == P_SETTINGS) settings.cancel();
                }
                if (paging) {
                    slide = slideTarget = Math.max(-dw, Math.min(dw, x - downX));
                    wake();
                    return true;
                }
                if (!rotating && canRotate() && Math.hypot(x - downX, y - downY) > 14f) {
                    rotating = true;
                    cancelPress();
                }
                if (rotating) {
                    show.drag(x - lastX, y - lastY, e.getEventTime());
                    lastX = x;
                    lastY = y;
                    wake();
                    return true;
                }
                if (Math.hypot(x - downX, y - downY) > 40f) cancelPress();
                return true;
            case MotionEvent.ACTION_UP:
                cancelPress();
                if (paging) {
                    paging = false;
                    float dx = x - downX;
                    boolean fling = Math.abs(dx) > 50f && SystemClock.uptimeMillis() - downAt < 280;
                    slideTarget = dx < -dw * 0.2f || (fling && dx < 0) ? -dw
                            : dx > dw * 0.2f || (fling && dx > 0) ? dw : 0f;
                    wake();
                    return true;
                }
                if (rotating) {
                    rotating = false;
                    show.release();
                    return true;
                }
                if (pageId() == P_SETTINGS && slide == 0f) {
                    settings.up(x, y);       // Tippen, Scroll-Ende, −/+ loslassen, Auswahlliste
                    if (Math.hypot(x - downX, y - downY) < 14f) ripple(x, y, 30f);
                    return true;
                }
                if (!longFired && SystemClock.uptimeMillis() - downAt < 600 && Math.hypot(x - downX, y - downY) < 40f) {
                    ripple(x, y, 40f);
                    if (slide == 0f && page == 0) host.onTap();
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
                cancelPress();
                settings.cancel();
                if (paging) {
                    paging = false;
                    slideTarget = 0f;
                    wake();
                }
                if (rotating) {
                    rotating = false;
                    show.release();
                }
                return true;
            default:
                return true;
        }
    }

    /** Kugel/Formen stehen im Idle: mit dem Finger drehen statt tippen. */
    private boolean canRotate() {
        return page == 0 && slide == 0f && idleScene != 0 && !morphing && morph >= 0.999f && !show.leaving();
    }

    private void cancelPress() {
        removeCallbacks(longPress);
        removeCallbacks(escape);
    }
}
