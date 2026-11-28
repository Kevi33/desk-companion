package de.deskcompanion;

import android.graphics.Bitmap;
import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.LightingColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;

import java.io.File;
import java.util.Random;

/**
 * Wisch-Seite „Wetter“: animierter Himmel passend zum aktuellen Wetter und zur Tageszeit, darüber Temperatur,
 * Stundenverlauf, 7 Tage und Sonnenstand.
 *
 * <p>Der Himmel ist eine Mischung weicher Regler (Bewölkung, Regen, Schnee, Nebel, Gewitter, Nacht, Dämmerung), die
 * dem Wettercode in einigen Sekunden folgen – ein Wetterwechsel blendet also über statt zu springen. Sonne und Mond
 * stehen dort, wo sie gerade wirklich stehen (zwischen Auf- und Untergang), der Mond in seiner echten Phase.</p>
 *
 * <p>Schonend fürs Xperia U (Hardware-Canvas, API 15): keine Allokation pro Bild, Wolken und Nebel sind einmal weich
 * gerechnete Bitmaps, Regen/Schnee werden gesammelt mit drawLines/drawPoints gezeichnet, kein clipPath.</p>
 */
final class WeatherScene {
    // Regler (Index in cur/tgt)
    private static final int CLOUD = 0, DARK = 1, RAIN = 2, SNOW = 3, FOG = 4, SUN = 5, STORM = 6, HAIL = 7,
            SLANT = 8, NIGHT = 9, DUSK = 10, N_P = 11;
    private static final int MAX_RAIN = 170, MAX_SNOW = 150, N_STARS = 90, N_CLOUDS = 9, N_SPLASH = 36, MAX_HAIL = 40;

    private Frame.Weather wx;
    private int builtSerial = -1;
    private Config cfg = new Config();
    private float W = 854f, H = 480f, t, lastW, lastH;
    private long clockMs, serverMs, clockAt;
    private boolean connected;

    private final float[] cur = new float[N_P], tgt = new float[N_P];
    private boolean snapped;
    private float windDir = 1f, windKmh;

    private final Random rnd = new Random(7);
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint sky = new Paint();
    private final Paint bmp = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint glow = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint rainFar = new Paint(Paint.ANTI_ALIAS_FLAG), rainNear = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint flake = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint tBig = new Paint(Paint.ANTI_ALIAS_FLAG), tx = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint txR = new Paint(Paint.ANTI_ALIAS_FLAG), txC = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint txB = new Paint(Paint.ANTI_ALIAS_FLAG), shadowTx = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF(), card1 = new RectF(), card2 = new RectF(), card3 = new RectF();
    private final WeatherIcons icons = new WeatherIcons();

    // Himmel
    private final int[] skyCols = new int[3];
    private final int[] skyLast = {1, 1, 1};
    private RadialGradient sunGlow, moonGlow, scrim;
    private float scrimW, scrimH;
    private float sunGlowR, moonGlowR;
    private final Path rays = new Path(), moonLit = new Path();
    private float raysR = -1f, moonPhase = -1f;

    // Wolken / Nebel (weiche Bitmaps)
    private Bitmap[] cloudBmp;
    private Bitmap fogBmp;
    private final float[] cX = new float[N_CLOUDS], cY = new float[N_CLOUDS], cS = new float[N_CLOUDS];
    private final float[] cV = new float[N_CLOUDS];
    private final int[] cB = new int[N_CLOUDS];
    private int tintMul = -1, veilCol = -1;
    private float veilH;
    private final Paint veilPaint = new Paint();

    // Teilchen
    private final float[] rX = new float[MAX_RAIN], rY = new float[MAX_RAIN], rZ = new float[MAX_RAIN], rF = new float[MAX_RAIN];
    private final float[] linesFar = new float[MAX_RAIN * 4], linesNear = new float[MAX_RAIN * 4];
    private final float[] sX = new float[MAX_SNOW], sY = new float[MAX_SNOW], sR = new float[MAX_SNOW], sP = new float[MAX_SNOW];
    private final float[] ptsS = new float[MAX_SNOW * 2], ptsM = new float[MAX_SNOW * 2], ptsL = new float[MAX_SNOW * 2];
    private final float[] spX = new float[N_SPLASH], spY = new float[N_SPLASH], spT = new float[N_SPLASH];
    private int spNext;
    private final float[] hX = new float[MAX_HAIL], hY = new float[MAX_HAIL], hV = new float[MAX_HAIL];
    private final float[] stX = new float[N_STARS], stY = new float[N_STARS], stR = new float[N_STARS], stP = new float[N_STARS];
    private float shootT = 99f, shootNext = 8f, shootX, shootY, shootA;

    // Gewitter
    private final float[] bolt = new float[64 * 4];
    private int boltN;
    private float boltT = 99f, boltNext = 3f;

    // Vordergrund (Cache für Stundenkurve und Temperaturbalken)
    private final Path hourCurve = new Path();
    private final float[] hourPx = new float[24], hourPy = new float[24];
    private int hourCols;
    private LinearGradient rangeShader;
    private float weekMin, weekMax;

    WeatherScene() {
        Typeface reg = Typeface.create(Typeface.SANS_SERIF, Typeface.NORMAL);
        Typeface bold = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD);
        Typeface thin = reg;
        try {   // Roboto Light, falls das System sie hat (ab Android 4.1); sonst normal
            File f = new File("/system/fonts/Roboto-Light.ttf");
            if (f.exists()) thin = Typeface.createFromFile(f);
        } catch (Exception ignored) {
            // egal
        }
        tBig.setTypeface(thin);
        tBig.setColor(Colors.TEXT);
        tBig.setShadowLayer(8f, 0f, 2f, 0x66000000);
        shadowTx.setTypeface(reg);
        shadowTx.setShadowLayer(5f, 0f, 1f, 0x88000000);
        tx.setTypeface(reg);
        txR.setTypeface(reg);
        txR.setTextAlign(Paint.Align.RIGHT);
        txC.setTypeface(reg);
        txC.setTextAlign(Paint.Align.CENTER);
        txB.setTypeface(bold);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
        rainFar.setStyle(Paint.Style.STROKE);
        rainFar.setStrokeCap(Paint.Cap.ROUND);
        rainNear.setStyle(Paint.Style.STROKE);
        rainNear.setStrokeCap(Paint.Cap.ROUND);
        flake.setStyle(Paint.Style.STROKE);
        flake.setStrokeCap(Paint.Cap.ROUND);
        for (int i = 0; i < N_STARS; i++) {
            stX[i] = rnd.nextFloat();
            stY[i] = rnd.nextFloat() * rnd.nextFloat();     // oben dichter
            stR[i] = 0.6f + rnd.nextFloat() * rnd.nextFloat() * 1.6f;
            stP[i] = rnd.nextFloat() * 6.28f;
        }
        for (int i = 0; i < MAX_RAIN; i++) {
            rZ[i] = rnd.nextFloat();
            rX[i] = rnd.nextFloat();
            rY[i] = -rnd.nextFloat();
            rF[i] = 0.86f + rnd.nextFloat() * 0.14f;
        }
        for (int i = 0; i < MAX_SNOW; i++) {
            sX[i] = rnd.nextFloat();
            sY[i] = rnd.nextFloat();
            sR[i] = 1.2f + rnd.nextFloat() * rnd.nextFloat() * 2.8f;
            sP[i] = rnd.nextFloat() * 6.28f;
        }
        for (int i = 0; i < MAX_HAIL; i++) {
            hX[i] = rnd.nextFloat();
            hY[i] = -rnd.nextFloat();
            hV[i] = 0.8f + rnd.nextFloat() * 0.4f;
        }
        for (int i = 0; i < N_SPLASH; i++) spT[i] = 9f;
        for (int i = 0; i < N_CLOUDS; i++) {
            // gleichmäßig verteilt, damit auch wenige Wolken nicht aufeinander kleben
            cX[i] = ((i * 0.37f) % 1f);
            cY[i] = 0.02f + ((i * 0.61f) % 1f) * 0.36f;
            cS[i] = 0.55f + ((i * 0.53f) % 1f) * 0.75f;
            cV[i] = 0.55f + ((i * 0.29f) % 1f) * 0.8f;
            cB[i] = i % 3;
        }
        tgt[SUN] = cur[SUN] = 1f;
    }

    void setConfig(Config c) {
        cfg = c;
    }

    void setSize(float w, float h) {
        W = w;
        H = h;
    }

    void setWeather(Frame.Weather w) {
        wx = w;
    }

    /** PC-Zeit: Ortszeit für Tag/Nacht, Sonnen- und Mondstand; Epoch für das Alter der Daten (Handy-Uhr geht ohne Netz oft falsch). */
    void setClock(long localMs, long serverMs, long receivedAt) {
        clockMs = localMs;
        this.serverMs = serverMs;
        clockAt = receivedAt;
    }

    // ============================================================== Ablauf
    void draw(Canvas c, float dtReal, boolean connected) {
        this.connected = connected;
        float dt = cfg.weatherAnim ? dtReal : 0f;
        t += dt;
        if (W != lastW || H != lastH) {
            lastW = W;
            lastH = H;
            builtSerial = -1;   // Layout neu
        }
        ensureBitmaps();
        targets();
        float k = snapped ? Math.min(1f, dtReal * 0.6f) : 1f;   // ~3 s Überblendung
        snapped = true;
        for (int i = 0; i < N_P; i++) cur[i] += (tgt[i] - cur[i]) * k;

        drawSky(c);
        drawStars(c, dt);
        drawSunMoon(c, dt);
        drawClouds(c, dt);
        drawFog(c, dt);
        drawRain(c, dt);
        drawHail(c, dt);
        drawSnow(c, dt);
        drawStorm(c, dt);
        drawForeground(c);
    }

    private int localMinute() {
        if (clockMs == 0) return -1;
        long now = clockMs + (android.os.SystemClock.elapsedRealtime() - clockAt);
        return (int) ((now / 60000L) % 1440L);
    }

    /** Zielwerte aus Wettercode, Wind und Uhrzeit. */
    private void targets() {
        float cloud = 0.2f, dark = 0f, rain = 0f, snow = 0f, fog = 0f, sun = 1f, storm = 0f, hail = 0f;
        Frame.Weather w = wx;
        int code = w != null ? w.code : -1;
        switch (code) {
            case 0: cloud = 0f; break;
            case 1: cloud = 0.22f; break;
            case 2: cloud = 0.5f; sun = 0.9f; break;
            case 3: cloud = 1f; dark = 0.3f; sun = 0f; break;
            case 45: case 48: fog = 1f; cloud = 0.45f; dark = 0.15f; sun = 0.25f; break;
            case 51: rain = 0.16f; break;
            case 53: rain = 0.24f; break;
            case 55: case 56: case 57: rain = 0.32f; break;
            case 61: rain = 0.45f; break;
            case 63: rain = 0.7f; break;
            case 65: rain = 1f; break;
            case 66: rain = 0.5f; hail = 0.2f; break;
            case 67: rain = 0.85f; hail = 0.3f; break;
            case 80: rain = 0.45f; cloud = 0.75f; sun = 0.35f; break;
            case 81: rain = 0.7f; cloud = 0.9f; sun = 0.1f; break;
            case 82: rain = 1f; dark = 0.7f; break;
            case 71: snow = 0.35f; break;
            case 73: snow = 0.65f; break;
            case 75: snow = 1f; break;
            case 77: snow = 0.3f; break;
            case 85: snow = 0.55f; break;
            case 86: snow = 0.9f; break;
            case 95: rain = 0.75f; storm = 1f; break;
            case 96: case 99: rain = 0.8f; storm = 1f; hail = 0.7f; break;
            default: break;
        }
        if (rain > 0f || snow > 0f || storm > 0f) {
            if (code < 80 || code > 81) {
                cloud = 1f;
                sun = 0f;
            }
            dark = Math.max(dark, 0.25f + 0.45f * rain + 0.25f * storm - 0.25f * snow);
        }
        if (w != null && code >= 0 && code <= 3 && w.cloud >= 0) cloud = (cloud + w.cloud / 100f) / 2f;

        windKmh = w != null && !Float.isNaN(w.wind) ? w.wind : 8f;
        if (w != null && w.wdeg >= 0) {
            float east = (float) -Math.sin(Math.toRadians(w.wdeg));   // Wind aus Westen weht nach rechts
            windDir = Math.abs(east) < 0.2f ? (windDir >= 0 ? 1f : -1f) : Math.signum(east);
        }
        float slant = Math.min(0.5f, windKmh / 70f) * windDir;

        // Tag/Nacht und Dämmerung aus der PC-Zeit und Sonnenauf-/-untergang
        int m = localMinute();
        float night, dusk = 0f;
        if (w != null && w.srm >= 0 && w.ssm > w.srm && m >= 0) {
            float day = smooth(w.srm - 25, w.srm + 20, m) * (1f - smooth(w.ssm - 20, w.ssm + 25, m));
            night = 1f - day;
            dusk = Math.max(bump(m - w.srm, 55f), bump(m - w.ssm, 55f));
        } else if (w != null) {
            night = w.day ? 0f : 1f;
        } else {
            night = m < 0 ? 0f : (m < 7 * 60 || m >= 19 * 60 ? 1f : 0f);
        }
        dusk *= 1f - 0.75f * cloud;

        tgt[CLOUD] = cloud;
        tgt[DARK] = dark;
        tgt[RAIN] = rain;
        tgt[SNOW] = snow;
        tgt[FOG] = fog;
        tgt[SUN] = sun;
        tgt[STORM] = storm;
        tgt[HAIL] = hail;
        tgt[SLANT] = slant;
        tgt[NIGHT] = night;
        tgt[DUSK] = dusk;
    }

    // ============================================================== Himmel
    private void drawSky(Canvas c) {
        float cloud = cur[CLOUD], night = cur[NIGHT], dusk = cur[DUSK];
        int dT = 0xFF2C7BD3, dB = 0xFF8DC9F3;                      // klarer Tag
        int nT = 0xFF060B22, nB = 0xFF1D2A5C;                      // klare Nacht
        dT = Colors.lerp(dT, 0xFF5D7086, cloud * 0.85f);           // bedeckt
        dB = Colors.lerp(dB, 0xFFA2B1C1, cloud * 0.85f);
        nT = Colors.lerp(nT, 0xFF12161E, cloud * 0.85f);
        nB = Colors.lerp(nB, 0xFF2A303B, cloud * 0.85f);
        float fog = cur[FOG] * 0.8f, snow = cur[SNOW] * 0.75f, rain = cur[RAIN] * 0.8f, storm = cur[STORM] * 0.9f;
        dT = Colors.lerp(dT, 0xFF95A1AD, fog);
        dB = Colors.lerp(dB, 0xFFCBD2D9, fog);
        nT = Colors.lerp(nT, 0xFF1B1F27, fog);
        nB = Colors.lerp(nB, 0xFF393F48, fog);
        dT = Colors.lerp(dT, 0xFF7E93AB, snow);
        dB = Colors.lerp(dB, 0xFFD2DBE5, snow);
        nT = Colors.lerp(nT, 0xFF161E2C, snow);
        nB = Colors.lerp(nB, 0xFF3B485E, snow);
        dT = Colors.lerp(dT, 0xFF374555, rain);
        dB = Colors.lerp(dB, 0xFF6A7A8B, rain);
        nT = Colors.lerp(nT, 0xFF0B0F16, rain);
        nB = Colors.lerp(nB, 0xFF212935, rain);
        dT = Colors.lerp(dT, 0xFF1D222D, storm);
        dB = Colors.lerp(dB, 0xFF414958, storm);
        nT = Colors.lerp(nT, 0xFF07090D, storm);
        nB = Colors.lerp(nB, 0xFF181C24, storm);
        int top = Colors.lerp(dT, nT, night), bot = Colors.lerp(dB, nB, night);
        int mid = Colors.lerp(top, bot, 0.55f);
        if (dusk > 0.01f) {
            top = Colors.lerp(top, 0xFF3C4A8E, dusk * 0.55f);
            mid = Colors.lerp(mid, 0xFFD9768A, dusk * 0.45f);
            bot = Colors.lerp(bot, 0xFFF39A55, dusk * 0.75f);
        }
        skyCols[0] = top;
        skyCols[1] = mid;
        skyCols[2] = bot;
        if (skyCols[0] != skyLast[0] || skyCols[1] != skyLast[1] || skyCols[2] != skyLast[2] || sky.getShader() == null) {
            System.arraycopy(skyCols, 0, skyLast, 0, 3);
            sky.setShader(new LinearGradient(0f, 0f, 0f, H, skyCols, null, Shader.TileMode.CLAMP));
        }
        c.drawRect(0f, 0f, W, H, sky);
    }

    private void drawStars(Canvas c, float dt) {
        float vis = cur[NIGHT] * (1f - cur[CLOUD] * 0.92f) * (1f - cur[FOG]) * (1f - cur[DUSK] * 0.6f);
        if (vis < 0.02f) return;
        float hh = H * (W > H ? 0.75f : 0.5f);
        for (int i = 0; i < N_STARS; i++) {
            float tw = 0.55f + 0.45f * (float) Math.sin(t * (0.8f + (i % 5) * 0.35f) + stP[i]);
            fill.setColor(Colors.alpha(0xFFF3F6FF, vis * tw * (0.45f + stR[i] * 0.3f)));
            c.drawCircle(stX[i] * W, stY[i] * hh, stR[i], fill);
        }
        // Sternschnuppe ab und zu
        shootNext -= dt;
        if (shootNext <= 0f && vis > 0.5f) {
            shootNext = 10f + rnd.nextFloat() * 18f;
            shootT = 0f;
            shootX = W * (0.25f + rnd.nextFloat() * 0.6f);
            shootY = hh * (0.05f + rnd.nextFloat() * 0.35f);
            shootA = (float) Math.toRadians(150 + rnd.nextFloat() * 30);
        }
        if (shootT < 0.9f) {
            shootT += dt;
            float u = shootT / 0.9f, len = 90f;
            float hx = shootX + (float) Math.cos(shootA) * 260f * u, hy = shootY + (float) Math.sin(shootA) * 260f * u;
            float a = vis * (u < 0.2f ? u / 0.2f : 1f - (u - 0.2f) / 0.8f);
            line.setStrokeWidth(1.6f);
            for (int s = 0; s < 6; s++) {
                float f0 = s / 6f, f1 = (s + 1) / 6f;
                line.setColor(Colors.alpha(0xFFFFFFFF, a * (1f - f0)));
                c.drawLine(hx - (float) Math.cos(shootA) * len * f0, hy - (float) Math.sin(shootA) * len * f0,
                        hx - (float) Math.cos(shootA) * len * f1, hy - (float) Math.sin(shootA) * len * f1, line);
            }
        }
    }

    private void drawSunMoon(Canvas c, float dt) {
        Frame.Weather w = wx;
        int m = localMinute();
        boolean land = W >= H;
        float night = cur[NIGHT];
        float sunVis = cur[SUN] * (1f - night) * (1f - cur[CLOUD] * 0.75f) * (1f - cur[FOG] * 0.5f);
        float moonVis = night * (1f - cur[CLOUD] * 0.8f) * (1f - cur[FOG] * 0.6f);
        float sr = w != null && w.srm >= 0 ? w.srm : 7 * 60, ss = w != null && w.ssm > sr ? w.ssm : 19 * 60;
        if (sunVis > 0.01f) {
            float f = m < 0 ? 0.55f : clamp01((m - sr) / (ss - sr));
            float x = land ? W * (0.40f + 0.52f * f) : W * (0.12f + 0.76f * f);
            float y = land ? H * (0.50f - 0.40f * (float) Math.sin(Math.PI * f)) : H * (0.30f - 0.21f * (float) Math.sin(Math.PI * f));
            drawSun(c, x, y, sunVis);
        }
        if (moonVis > 0.01f) {
            float len = (sr + 1440f - ss) % 1440f;
            float f = m < 0 ? 0.4f : clamp01(((m - ss + 1440f) % 1440f) / Math.max(60f, len));
            float x = land ? W * (0.42f + 0.50f * f) : W * (0.14f + 0.74f * f);
            float y = land ? H * (0.42f - 0.30f * (float) Math.sin(Math.PI * f)) : H * (0.26f - 0.16f * (float) Math.sin(Math.PI * f));
            drawMoon(c, x, y, moonVis);
        }
    }

    private void drawSun(Canvas c, float x, float y, float vis) {
        float R = Math.max(W, H) * 0.34f;
        if (sunGlow == null || sunGlowR != R) {
            sunGlowR = R;
            sunGlow = new RadialGradient(0f, 0f, R, new int[]{0xAAFFF4CC, 0x44FFE7A3, 0x14FFE0A0, 0x00FFE0A0},
                    new float[]{0f, 0.18f, 0.5f, 1f}, Shader.TileMode.CLAMP);
        }
        float rr = 26f;
        if (raysR != R) {
            raysR = R;
            rays.reset();
            for (int i = 0; i < 12; i++) {
                double a = i * Math.PI / 6, da = 0.07;
                float l = R * (i % 2 == 0 ? 0.62f : 0.42f);
                rays.moveTo((float) Math.cos(a - da) * rr * 1.6f, (float) Math.sin(a - da) * rr * 1.6f);
                rays.lineTo((float) Math.cos(a) * l, (float) Math.sin(a) * l);
                rays.lineTo((float) Math.cos(a + da) * rr * 1.6f, (float) Math.sin(a + da) * rr * 1.6f);
                rays.close();
            }
        }
        c.save();
        c.translate(x, y);
        glow.setShader(sunGlow);
        glow.setAlpha((int) (255 * vis));
        c.drawRect(-R, -R, R, R, glow);
        c.rotate(t * 3f);
        fill.setColor(Colors.alpha(0xFFFFF6D6, 0.09f * vis * (1f + 0.25f * (float) Math.sin(t * 0.7f))));
        c.drawPath(rays, fill);
        c.restore();
        int core = Colors.lerp(0xFFFFF8E1, 0xFFFFC07A, cur[DUSK]);
        fill.setColor(Colors.alpha(core, 0.35f * vis));
        c.drawCircle(x, y, rr * 1.45f, fill);
        fill.setColor(Colors.alpha(core, vis));
        c.drawCircle(x, y, rr, fill);
    }

    private void drawMoon(Canvas c, float x, float y, float vis) {
        float R = Math.max(W, H) * 0.2f, r = 21f;
        if (moonGlow == null || moonGlowR != R) {
            moonGlowR = R;
            moonGlow = new RadialGradient(0f, 0f, R, new int[]{0x55DDE6FF, 0x18C8D4FF, 0x00C8D4FF},
                    new float[]{0f, 0.25f, 1f}, Shader.TileMode.CLAMP);
        }
        // Mondphase aus dem Datum (synodischer Monat ab Neumond 6.1.2000 18:14 UTC)
        long now = clockMs != 0 ? clockMs : System.currentTimeMillis();
        double days = (now - 947182440000L) / 86400000.0;
        float phase = (float) ((days / 29.530588853) % 1.0);
        if (Math.abs(phase - moonPhase) > 0.005f) {
            moonPhase = phase;
            WeatherIcons.moonPath(moonLit, phase, r);
        }
        c.save();
        c.translate(x, y);
        glow.setShader(moonGlow);
        glow.setAlpha((int) (255 * vis * Math.max(0.25f, 1f - Math.abs(phase - 0.5f) * 1.5f)));
        c.drawRect(-R, -R, R, R, glow);
        fill.setColor(Colors.alpha(0xFFB8C2D8, 0.16f * vis));   // Erdschein
        c.drawCircle(0f, 0f, r, fill);
        fill.setColor(Colors.alpha(0xFFF4F1E4, vis));
        c.rotate(-20f);
        c.drawPath(moonLit, fill);
        c.restore();
    }

    // ============================================================== Wolken / Nebel
    private void ensureBitmaps() {
        if (cloudBmp != null) return;
        cloudBmp = new Bitmap[3];
        Random r = new Random(11);
        for (int b = 0; b < 3; b++) {
            int bw = 360, bh = 180;
            Bitmap bm = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
            Canvas cc = new Canvas(bm);
            Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            p.setMaskFilter(new BlurMaskFilter(9f, BlurMaskFilter.Blur.NORMAL));
            int n = 6 + b * 2;
            float[] px = new float[n], py = new float[n], pr = new float[n];
            for (int i = 0; i < n; i++) {
                float u = (i + 0.5f) / n;
                px[i] = bw * (0.16f + 0.68f * u) + (r.nextFloat() - 0.5f) * 22f;
                float hump = (float) Math.sin(Math.PI * u);
                pr[i] = bh * (0.16f + 0.2f * hump + r.nextFloat() * 0.07f);
                py[i] = bh * 0.66f - pr[i] * (0.35f + 0.5f * hump) + (r.nextFloat() - 0.5f) * 8f;
            }
            p.setColor(0xFFC9D2DC);                       // Schattenseite unten
            for (int i = 0; i < n; i++) cc.drawCircle(px[i], py[i] + 7f, pr[i], p);
            cc.drawRect(bw * 0.17f, bh * 0.52f, bw * 0.83f, bh * 0.74f, p);
            p.setColor(0xFFFFFFFF);                       // beleuchtet oben
            for (int i = 0; i < n; i++) cc.drawCircle(px[i], py[i] - 2f, pr[i] * 0.9f, p);
            cloudBmp[b] = bm;
        }
        fogBmp = Bitmap.createBitmap(512, 110, Bitmap.Config.ARGB_8888);
        Canvas fc = new Canvas(fogBmp);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setMaskFilter(new BlurMaskFilter(24f, BlurMaskFilter.Blur.NORMAL));
        p.setColor(0xFFFFFFFF);
        fc.drawOval(new RectF(40f, 32f, 472f, 78f), p);
        fc.drawOval(new RectF(120f, 22f, 330f, 70f), p);
    }

    private void drawClouds(Canvas c, float dt) {
        float cloud = cur[CLOUD];
        if (cloud < 0.01f) return;
        // Tönung: weiß -> grau (Regen/Gewitter) -> dunkel (Nacht), warm in der Dämmerung
        int mul = Colors.lerp(0xFFFFFFFF, 0xFF7F8896, Math.min(1f, cur[DARK]));
        mul = Colors.lerp(mul, 0xFF353C4B, cur[NIGHT] * 0.9f);
        mul = Colors.lerp(mul, 0xFFFFC8A8, cur[DUSK] * 0.6f);
        mul &= 0x00FCFCFC;   // auf 4er-Schritte runden: neuer Filter nur bei sichtbarer Änderung
        if (mul != tintMul) {
            tintMul = mul;
            bmp.setColorFilter(new LightingColorFilter(mul, 0));
        }
        float speed = (7f + windKmh * 0.45f) * windDir;
        float kAll = cloud * (N_CLOUDS + 0.5f);
        float maxY = W >= H ? H * 0.42f : H * 0.34f;
        for (int i = 0; i < N_CLOUDS; i++) {
            float a = clamp01(kAll - i);
            float sc = cS[i] * (W >= H ? 1f : 0.85f) * (1f + 0.35f * cloud);
            float bw = 360f * sc, bh = 180f * sc;
            cX[i] += speed * cV[i] * dt / (W + bw);
            if (cX[i] > 1f) cX[i] -= 1f;
            if (cX[i] < 0f) cX[i] += 1f;
            if (a <= 0.01f) continue;
            float x = cX[i] * (W + bw) - bw, y = cY[i] * maxY - bh * 0.25f;
            float near = i % 3 == 0 ? 1f : 0.78f;
            bmp.setAlpha((int) (255 * a * near * (0.75f + 0.25f * cloud)));
            rect.set(x, y, x + bw, y + bh);
            c.drawBitmap(cloudBmp[cB[i]], null, rect, bmp);
        }
        // Bei dichter Bewölkung oben ein geschlossener Schleier, der nach unten ausläuft
        float veil = cloud * cloud * 0.3f;
        if (veil > 0.02f) {
            int vc = Colors.lerp(0xFFD9DFE6, 0xFF5A6270, Math.min(1f, cur[DARK] + cur[NIGHT] * 0.8f)) & 0x00F8F8F8;
            if (vc != veilCol || veilH != maxY) {
                veilCol = vc;
                veilH = maxY;
                veilPaint.setShader(new LinearGradient(0f, 0f, 0f, maxY, 0xFF000000 | vc, vc, Shader.TileMode.CLAMP));
            }
            veilPaint.setAlpha((int) (255 * veil));
            c.drawRect(0f, 0f, W, maxY, veilPaint);
        }
    }

    private void drawFog(Canvas c, float dt) {
        float fog = cur[FOG];
        if (fog < 0.01f) return;
        int fc = Colors.lerp(0xFFFFFFFF, 0xFF6A7280, cur[NIGHT]);
        fill.setColor(Colors.alpha(fc, fog * 0.22f));
        c.drawRect(0f, 0f, W, H, fill);
        bmp.setColorFilter(null);
        tintMul = -1;
        for (int i = 0; i < 5; i++) {
            float y = H * (0.22f + i * 0.17f);
            float bw = W * (1.1f + 0.25f * (i % 2)), bh = 110f * (1.2f + 0.3f * (i % 3));
            float x = ((t * (9f + i * 4f) * (i % 2 == 0 ? 1 : -1) / (W + bw)) % 1f + 1f) % 1f * (W + bw) - bw;
            bmp.setAlpha((int) (255 * fog * (0.28f + 0.08f * i) * (1f - cur[NIGHT] * 0.4f)));
            rect.set(x, y - bh / 2f, x + bw, y + bh / 2f);
            c.drawBitmap(fogBmp, null, rect, bmp);
            rect.offset(bw, 0f);
            if (rect.left < W) c.drawBitmap(fogBmp, null, rect, bmp);
        }
    }

    // ============================================================== Niederschlag
    private void drawRain(Canvas c, float dt) {
        float rain = cur[RAIN];
        int n = Math.round(rain * MAX_RAIN);
        float slant = cur[SLANT];
        int nf = 0, nn = 0;
        float floor = H;
        for (int i = 0; i < MAX_RAIN; i++) {
            float z = rZ[i];
            float v = (720f + 720f * z) * (0.8f + 0.25f * rain);
            float len = (9f + 24f * z) * (0.55f + 0.45f * Math.min(1f, rain * 1.4f));
            float x = rX[i] * (W + H * Math.abs(slant)) - (slant > 0 ? H * slant : 0f);
            float y = rY[i] * H;
            y += v * dt;
            x += v * dt * slant;
            float hitY = floor * rF[i];
            if (y - len > hitY || i >= n) {
                if (y > hitY && i < n && z > 0.55f && dt > 0f) splash(x - (y - hitY) * slant, hitY);
                // neu oben einsetzen (nur aktive Tropfen sind sichtbar)
                y = -len - rnd.nextFloat() * H * 0.4f;
                x = rnd.nextFloat() * (W + H * Math.abs(slant)) - (slant > 0 ? H * slant : 0f);
            }
            rX[i] = (x + (slant > 0 ? H * slant : 0f)) / (W + H * Math.abs(slant));
            rY[i] = y / H;
            if (i >= n) continue;
            float[] arr = z < 0.55f ? linesFar : linesNear;
            int o = (z < 0.55f ? nf++ : nn++) * 4;
            arr[o] = x;
            arr[o + 1] = y;
            arr[o + 2] = x - len * slant;
            arr[o + 3] = y - len;
        }
        if (n > 0) {
            float na = 1f - cur[NIGHT] * 0.35f;
            rainFar.setColor(Colors.alpha(0xFFC4D4E6, (0.22f + 0.12f * rain) * na));
            rainFar.setStrokeWidth(1f);
            rainNear.setColor(Colors.alpha(0xFFDCE7F3, (0.38f + 0.2f * rain) * na));
            rainNear.setStrokeWidth(1.7f);
            if (nf > 0) c.drawLines(linesFar, 0, nf * 4, rainFar);
            if (nn > 0) c.drawLines(linesNear, 0, nn * 4, rainNear);
        }
        // Spritzer
        line.setStrokeWidth(1.2f);
        for (int i = 0; i < N_SPLASH; i++) {
            if (spT[i] > 0.32f) continue;
            spT[i] += dt;
            float u = Math.min(1f, spT[i] / 0.32f);
            float rw = 2f + 9f * u;
            line.setColor(Colors.alpha(0xFFDCE7F3, (1f - u) * 0.5f * (1f - cur[NIGHT] * 0.3f)));
            rect.set(spX[i] - rw, spY[i] - rw * 0.28f, spX[i] + rw, spY[i] + rw * 0.28f);
            c.drawOval(rect, line);
        }
    }

    private void splash(float x, float y) {
        spX[spNext] = x;
        spY[spNext] = y;
        spT[spNext] = 0f;
        spNext = (spNext + 1) % N_SPLASH;
    }

    private void drawHail(Canvas c, float dt) {
        int n = Math.round(cur[HAIL] * MAX_HAIL);
        if (n == 0) return;
        fill.setColor(Colors.alpha(0xFFF4F8FF, 0.85f));
        float slant = cur[SLANT];
        for (int i = 0; i < n; i++) {
            float y = hY[i] * H + 1100f * hV[i] * dt;
            if (y > H) {
                y = -rnd.nextFloat() * H * 0.3f;
                hX[i] = rnd.nextFloat();
            }
            hY[i] = y / H;
            float x = hX[i] * W + y * slant * 0.6f;
            c.drawCircle(x, y, 2.2f + hV[i], fill);
        }
    }

    private void drawSnow(Canvas c, float dt) {
        float snow = cur[SNOW];
        int n = Math.round(snow * MAX_SNOW);
        if (n == 0) return;
        float drift = cur[SLANT] * 60f;
        int ns = 0, nm = 0, nl = 0;
        for (int i = 0; i < n; i++) {
            float r = sR[i];
            float v = 26f + 22f * r;
            float y = sY[i] * H + v * dt;
            float x = sX[i] * W + ((float) Math.sin(t * 0.9f + sP[i]) * 16f * (r / 3f) + drift) * dt;
            if (y > H + 6f) {
                y = -6f - rnd.nextFloat() * 30f;
                x = rnd.nextFloat() * W;
            }
            if (x < -8f) x += W + 16f;
            if (x > W + 8f) x -= W + 16f;
            sY[i] = y / H;
            sX[i] = x / W;
            float sway = (float) Math.sin(t * 1.3f + sP[i] * 2f) * 3f;
            if (r < 2f) {
                ptsS[ns++] = x + sway;
                ptsS[ns++] = y;
            } else if (r < 3f) {
                ptsM[nm++] = x + sway;
                ptsM[nm++] = y;
            } else {
                ptsL[nl++] = x + sway;
                ptsL[nl++] = y;
            }
        }
        float na = 1f - cur[NIGHT] * 0.25f;
        flake.setColor(Colors.alpha(0xFFFFFFFF, 0.6f * na));
        flake.setStrokeWidth(3f);
        if (ns > 0) c.drawPoints(ptsS, 0, ns, flake);
        flake.setColor(Colors.alpha(0xFFFFFFFF, 0.8f * na));
        flake.setStrokeWidth(5f);
        if (nm > 0) c.drawPoints(ptsM, 0, nm, flake);
        flake.setColor(Colors.alpha(0xFFFFFFFF, 0.92f * na));
        flake.setStrokeWidth(7.5f);
        if (nl > 0) c.drawPoints(ptsL, 0, nl, flake);
    }

    // ============================================================== Gewitter
    private void drawStorm(Canvas c, float dt) {
        float storm = cur[STORM];
        if (storm < 0.3f && boltT > 1f) return;
        boltNext -= dt;
        if (boltNext <= 0f && storm > 0.5f) {
            boltNext = 3.5f + rnd.nextFloat() * 7f;
            makeBolt();
            boltT = 0f;
        }
        if (boltT > 1f) return;
        boltT += dt;
        float u = boltT;
        // Doppelblitz: hell – kurz dunkel – hell – ausklingen
        float flash = u < 0.07f ? 1f : u < 0.13f ? 0.2f : u < 0.22f ? 0.8f : Math.max(0f, 0.8f * (1f - (u - 0.22f) / 0.6f));
        fill.setColor(Colors.alpha(0xFFE6ECFF, flash * 0.42f * storm));
        c.drawRect(0f, 0f, W, H, fill);
        if (u < 0.45f && boltN > 0) {
            float a = u < 0.13f ? 1f : u < 0.22f ? 0.7f : (1f - (u - 0.22f) / 0.23f);
            line.setColor(Colors.alpha(0xFFB9C8FF, 0.3f * a));
            line.setStrokeWidth(9f);
            c.drawLines(bolt, 0, boltN * 4, line);
            line.setColor(Colors.alpha(0xFFFFFFFF, a));
            line.setStrokeWidth(2.4f);
            c.drawLines(bolt, 0, boltN * 4, line);
        }
    }

    private void makeBolt() {
        boltN = 0;
        float x = W * (0.3f + rnd.nextFloat() * 0.6f), y = -5f, end = H * (0.5f + rnd.nextFloat() * 0.25f);
        int branchAt = 4 + rnd.nextInt(4);
        float bx = 0f, by = 0f;
        int seg = 0;
        while (y < end && boltN < 48) {
            float nx = x + (rnd.nextFloat() - 0.5f) * 38f, ny = y + 18f + rnd.nextFloat() * 22f;
            addBolt(x, y, nx, ny);
            if (seg++ == branchAt) {
                bx = nx;
                by = ny;
            }
            x = nx;
            y = ny;
        }
        if (by > 0f) {
            float dir = rnd.nextBoolean() ? 1f : -1f;
            for (int i = 0; i < 5 && boltN < 63; i++) {
                float nx = bx + dir * (12f + rnd.nextFloat() * 20f), ny = by + 14f + rnd.nextFloat() * 16f;
                addBolt(bx, by, nx, ny);
                bx = nx;
                by = ny;
            }
        }
    }

    private void addBolt(float x0, float y0, float x1, float y1) {
        int o = boltN * 4;
        bolt[o] = x0;
        bolt[o + 1] = y0;
        bolt[o + 2] = x1;
        bolt[o + 3] = y1;
        boltN++;
    }

    // ============================================================== Vordergrund
    private void drawForeground(Canvas c) {
        Frame.Weather w = wx;
        boolean land = W >= H;
        if (w == null) {
            shadowTx.setTextAlign(Paint.Align.CENTER);
            shadowTx.setTextSize(24f);
            shadowTx.setColor(Colors.TEXT);
            c.drawText(connected ? "Wetter wird geladen …" : "Wetter kommt vom PC", W / 2f, H / 2f - 4f, shadowTx);
            shadowTx.setTextSize(15f);
            shadowTx.setColor(0xDDFFFFFF);
            c.drawText(connected ? "Ort im Browser einstellbar: localhost:8080" : "Bridge starten, dann geht's los",
                    W / 2f, H / 2f + 24f, shadowTx);
            shadowTx.setTextAlign(Paint.Align.LEFT);
            return;
        }
        if (land) {
            card1.set(348f, 22f, W - 14f, 214f);
            card2.set(348f, 226f, W - 14f, H - 26f);
            card3.set(14f, 252f, 334f, H - 26f);
        } else {
            card1.set(14f, 302f, W - 14f, 482f);
            card2.set(14f, 494f, W - 14f, 744f);
            card3.set(14f, 756f, W - 14f, H - 28f);
        }
        if (builtSerial != w.serial) {
            builtSerial = w.serial;
            buildCaches(w);
        }
        drawScrim(c, land);
        drawHeader(c, w, land);
        drawCard(c, card1);
        drawHourly(c, w, card1);
        drawCard(c, card2);
        drawDaily(c, w, card2);
        drawCard(c, card3);
        if (land) drawSunCard(c, w, card3);
        else drawDetailRow(c, w, card3);
    }

    /**
     * Leichte Abdunklung hinter Ort/Temperatur, damit weiße Schrift auch vor hellen Wolken, Schnee oder Nebel lesbar
     * bleibt – stärker, je heller der Himmel gerade ist.
     */
    private void drawScrim(Canvas c, boolean land) {
        float bright = Colors.luma(skyCols[1]);
        float cloudLight = cur[CLOUD] * (1f - Math.min(1f, cur[DARK])) * (1f - cur[NIGHT]);
        float a = clamp01((bright - 0.35f) * 1.4f + cloudLight * 0.5f + cur[FOG] * 0.4f) * 0.55f;
        if (a < 0.02f) return;
        float sw = land ? 380f : W, sh = land ? 250f : 300f;
        if (scrim == null || scrimW != sw || scrimH != sh) {
            scrimW = sw;
            scrimH = sh;
            scrim = new RadialGradient(0f, 0f, 1f, new int[]{0x99000000, 0x55000000, 0x00000000},
                    new float[]{0f, 0.55f, 1f}, Shader.TileMode.CLAMP);
        }
        c.save();
        c.translate(land ? 110f : 120f, land ? 130f : 160f);
        c.scale(sw * 0.75f, sh * 0.75f);
        glow.setShader(scrim);
        glow.setAlpha((int) (255 * a));
        c.drawRect(-1f, -1f, 1f, 1f, glow);   // Rechteck statt Kreis: Verlauf endet ohnehin bei 0
        c.restore();
    }

    private void drawCard(Canvas c, RectF r) {
        fill.setColor(Colors.alpha(0xFF050A14, 0.26f + 0.08f * (1f - cur[NIGHT])));
        c.drawRoundRect(r, 18f, 18f, fill);
        line.setStrokeWidth(1f);
        line.setColor(0x22FFFFFF);
        c.drawRoundRect(r, 18f, 18f, line);
    }

    private void drawHeader(Canvas c, Frame.Weather w, boolean land) {
        float x = land ? 26f : 24f, y0 = land ? 50f : 62f;
        // Ortsmarke
        fill.setColor(Colors.TEXT);
        c.drawCircle(x + 6f, y0 - 9f, 6f, fill);
        line.setStrokeWidth(3f);
        line.setColor(Colors.TEXT);
        c.drawLine(x + 6f, y0 - 4f, x + 6f, y0 + 2f, line);
        fill.setColor(0xFF4A6A8A);
        c.drawCircle(x + 6f, y0 - 9f, 2.3f, fill);
        shadowTx.setTextAlign(Paint.Align.LEFT);
        shadowTx.setTextSize(21f);
        shadowTx.setColor(Colors.TEXT);
        float maxW = land ? 300f : W - 80f;
        c.drawText(fit(w.place, shadowTx, maxW), x + 20f, y0, shadowTx);

        // große Temperatur
        String temp = Float.isNaN(w.t) ? "–" : Math.round(w.t) + "°";
        tBig.setTextSize(land ? 104f : 116f);
        float ty = land ? 156f : 192f;
        c.drawText(temp, x - 4f, ty, tBig);

        shadowTx.setTextSize(land ? 22f : 24f);
        shadowTx.setColor(Colors.TEXT);
        c.drawText(fit(w.text, shadowTx, maxW), x, ty + (land ? 36f : 40f), shadowTx);
        shadowTx.setTextSize(15f);
        shadowTx.setColor(0xE6FFFFFF);
        StringBuilder sb = new StringBuilder();
        if (!Float.isNaN(w.hi)) sb.append("Max ").append(Math.round(w.hi)).append("°   ");
        if (!Float.isNaN(w.lo)) sb.append("Min ").append(Math.round(w.lo)).append("°   ");
        if (!Float.isNaN(w.feel)) sb.append("gefühlt ").append(Math.round(w.feel)).append("°");
        c.drawText(fit(sb.toString().trim(), shadowTx, maxW), x, ty + (land ? 64f : 70f), shadowTx);

        // Stand der Daten (rechts oben auf hochkant, sonst unter den Werten)
        long nowMs = serverMs > 0 ? serverMs + (android.os.SystemClock.elapsedRealtime() - clockAt) : System.currentTimeMillis();
        long ageMin = w.at > 0 ? Math.max(0L, nowMs - w.at) / 60000L : -1;
        String stand = !connected ? "offline · letzter Stand" : ageMin < 0 ? "" : ageMin < 2 ? "gerade aktualisiert"
                : ageMin < 120 ? "vor " + ageMin + " min aktualisiert" : "Daten " + ageMin / 60 + " h alt";
        shadowTx.setTextSize(12.5f);
        shadowTx.setColor(ageMin > 120 || !connected ? 0xFFFFD08A : 0xB3FFFFFF);
        if (land) {
            c.drawText(stand, x, ty + 86f, shadowTx);
        } else {
            shadowTx.setTextAlign(Paint.Align.RIGHT);
            c.drawText(stand, W - 24f, y0, shadowTx);
            shadowTx.setTextAlign(Paint.Align.LEFT);
        }
    }

    /** Pfade und Verläufe, die nur von den Daten (und der Größe) abhängen. */
    private void buildCaches(Frame.Weather w) {
        // Stundenkurve
        boolean land = W >= H;
        RectF r = card1;
        hourCols = Math.min(land ? 8 : 7, w.hTemp.length);
        hourCurve.reset();
        if (hourCols > 0) {
            float tmin = 999f, tmax = -999f;
            for (int i = 0; i < hourCols; i++) {
                if (Float.isNaN(w.hTemp[i])) continue;
                tmin = Math.min(tmin, w.hTemp[i]);
                tmax = Math.max(tmax, w.hTemp[i]);
            }
            if (tmax < tmin) {
                tmin = 0f;
                tmax = 1f;
            }
            float span = Math.max(3f, tmax - tmin);
            float colW = (r.width() - 20f) / hourCols;
            float top = r.top + 108f, h = 36f;
            for (int i = 0; i < hourCols; i++) {
                float tv = Float.isNaN(w.hTemp[i]) ? tmin : w.hTemp[i];
                hourPx[i] = r.left + 10f + colW * (i + 0.5f);
                hourPy[i] = top + h - (tv - tmin) / span * h - (span - (tmax - tmin)) / span * h * 0.5f;
            }
            hourCurve.moveTo(hourPx[0], hourPy[0]);
            for (int i = 1; i < hourCols; i++) {
                float mx = (hourPx[i - 1] + hourPx[i]) / 2f;
                hourCurve.cubicTo(mx, hourPy[i - 1], mx, hourPy[i], hourPx[i], hourPy[i]);
            }
        }
        // Wochenspanne und Farbverlauf der Temperaturbalken
        weekMin = 999f;
        weekMax = -999f;
        for (int i = 0; i < w.dMin.length; i++) {
            if (!Float.isNaN(w.dMin[i])) weekMin = Math.min(weekMin, w.dMin[i]);
            if (!Float.isNaN(w.dMax[i])) weekMax = Math.max(weekMax, w.dMax[i]);
        }
        if (weekMax < weekMin) {
            weekMin = 0f;
            weekMax = 10f;
        }
        if (weekMax - weekMin < 4f) {
            float m = (weekMax + weekMin) / 2f;
            weekMin = m - 2f;
            weekMax = m + 2f;
        }
        float bx0 = barX0(card2), bx1 = barX1(card2);
        int n = 6;
        int[] cols = new int[n];
        for (int i = 0; i < n; i++) cols[i] = tempColor(weekMin + (weekMax - weekMin) * i / (n - 1f));
        rangeShader = new LinearGradient(bx0, 0f, bx1, 0f, cols, null, Shader.TileMode.CLAMP);
    }

    private static int tempColor(float c) {
        // -10 tiefblau, 0 cyan, 10 grün, 20 gelb, 28 orange, 35 rot
        final float[] at = {-10f, 0f, 10f, 20f, 28f, 35f};
        final int[] col = {0xFF5B8CFF, 0xFF4FD6F0, 0xFF7BE07A, 0xFFF5D84A, 0xFFFF9A3C, 0xFFFF5A4E};
        if (c <= at[0]) return col[0];
        for (int i = 1; i < at.length; i++) {
            if (c <= at[i]) return Colors.lerp(col[i - 1], col[i], (c - at[i - 1]) / (at[i] - at[i - 1]));
        }
        return col[col.length - 1];
    }

    private void drawHourly(Canvas c, Frame.Weather w, RectF r) {
        tx.setTextSize(12f);
        tx.setColor(0xB3FFFFFF);
        c.drawText("STÜNDLICH", r.left + 16f, r.top + 22f, tx);
        if (hourCols == 0) return;
        // Kurve
        line.setStrokeWidth(2f);
        line.setColor(0xCCFFFFFF);
        c.drawPath(hourCurve, line);
        for (int i = 0; i < hourCols; i++) {
            float cx = hourPx[i];
            txC.setTextSize(13f);
            txC.setColor(i == 0 ? Colors.TEXT : 0xD9FFFFFF);
            String lab = w.hLabel[i];
            c.drawText(i == 0 ? lab : lab + " Uhr", cx, r.top + 46f, txC);
            icons.draw(c, cx, r.top + 76f, 13f, w.hCode[i], w.hDay[i], 1f);
            fill.setColor(Colors.TEXT);
            c.drawCircle(cx, hourPy[i], 3.2f, fill);
            txC.setTextSize(15f);
            txC.setColor(Colors.TEXT);
            String tv = Float.isNaN(w.hTemp[i]) ? "–" : Math.round(w.hTemp[i]) + "°";
            c.drawText(tv, cx + 3f, hourPy[i] - 9f, txC);
            int pop = w.hPop[i];
            if (pop >= 20) {
                txC.setTextSize(12f);
                txC.setColor(0xFF8FD0FF);
                c.drawText(pop + " %", cx, r.bottom - 14f, txC);
            }
        }
    }

    private float barX0(RectF r) {
        return r.left + r.width() * (W >= H ? 0.46f : 0.47f);
    }

    private float barX1(RectF r) {
        return r.right - 58f;
    }

    private void drawDaily(Canvas c, Frame.Weather w, RectF r) {
        int n = Math.min(7, w.dLabel.length);
        if (n == 0) return;
        tx.setTextSize(12f);
        tx.setColor(0xB3FFFFFF);
        c.drawText("7 TAGE", r.left + 16f, r.top + 22f, tx);
        float top = r.top + 30f, rowH = (r.bottom - 8f - top) / n;
        float bx0 = barX0(r), bx1 = barX1(r);
        for (int i = 0; i < n; i++) {
            float cy = top + rowH * (i + 0.5f);
            if (i > 0) {
                line.setStrokeWidth(1f);
                line.setColor(0x1AFFFFFF);
                c.drawLine(r.left + 16f, top + rowH * i, r.right - 16f, top + rowH * i, line);
            }
            Paint lp = i == 0 ? txB : tx;
            lp.setTextSize(15f);
            lp.setColor(Colors.TEXT);
            c.drawText(w.dLabel[i], r.left + 16f, cy + 5.5f, lp);
            float ix = r.left + (W >= H ? 98f : 104f);
            icons.draw(c, ix, cy, 11f, w.dCode[i], true, 1f);
            if (w.dPop[i] >= 20) {
                tx.setTextSize(12f);
                tx.setColor(0xFF8FD0FF);
                c.drawText(w.dPop[i] + " %", ix + 20f, cy + 4.5f, tx);
            }
            float lo = w.dMin[i], hi = w.dMax[i];
            txR.setTextSize(15f);
            txR.setColor(0xB3FFFFFF);
            c.drawText(Float.isNaN(lo) ? "–" : Math.round(lo) + "°", bx0 - 10f, cy + 5.5f, txR);
            txR.setColor(Colors.TEXT);
            c.drawText(Float.isNaN(hi) ? "–" : Math.round(hi) + "°", r.right - 16f, cy + 5.5f, txR);
            // Balken: Spur + Spanne des Tages im Farbverlauf der Woche
            line.setStrokeWidth(5f);
            line.setColor(0x26FFFFFF);
            c.drawLine(bx0, cy, bx1, cy, line);
            if (!Float.isNaN(lo) && !Float.isNaN(hi)) {
                float x0 = bx0 + (lo - weekMin) / (weekMax - weekMin) * (bx1 - bx0);
                float x1 = bx0 + (hi - weekMin) / (weekMax - weekMin) * (bx1 - bx0);
                line.setShader(rangeShader);
                line.setColor(0xFFFFFFFF);
                c.drawLine(x0, cy, Math.max(x0 + 0.5f, x1), cy, line);
                line.setShader(null);
                if (i == 0 && !Float.isNaN(w.t)) {   // heute: aktuelle Temperatur als Punkt
                    float xc = bx0 + clamp01((w.t - weekMin) / (weekMax - weekMin)) * (bx1 - bx0);
                    fill.setColor(0xFF1B2433);
                    c.drawCircle(xc, cy, 5f, fill);
                    fill.setColor(Colors.TEXT);
                    c.drawCircle(xc, cy, 3.3f, fill);
                }
            }
        }
    }

    /** Quer: Sonnenbogen (Punkte wie im restlichen Design) + Wind, Feuchte, UV. */
    private void drawSunCard(Canvas c, Frame.Weather w, RectF r) {
        tx.setTextSize(12f);
        tx.setColor(0xB3FFFFFF);
        c.drawText("SONNE", r.left + 16f, r.top + 22f, tx);
        float cx = r.centerX(), base = r.top + 98f, rx = r.width() * 0.36f, ry = 56f;
        int m = localMinute();
        float f = -1f;
        if (w.srm >= 0 && w.ssm > w.srm && m >= 0) f = (m - w.srm) / (float) (w.ssm - w.srm);
        // Horizont
        line.setStrokeWidth(1f);
        line.setColor(0x33FFFFFF);
        c.drawLine(r.left + 16f, base, r.right - 16f, base, line);
        int dots = 25;
        for (int i = 0; i < dots; i++) {
            float u = i / (dots - 1f);
            double a = Math.PI * (1 - u);
            float x = cx + (float) Math.cos(a) * rx, y = base - (float) Math.sin(a) * ry;
            boolean passed = f >= 0f && f <= 1f && u <= f;
            fill.setColor(passed ? 0xFFFFD36B : 0x40FFFFFF);
            c.drawCircle(x, y, passed ? 2.4f : 2f, fill);
        }
        if (f >= 0f && f <= 1f) {
            double a = Math.PI * (1 - f);
            float x = cx + (float) Math.cos(a) * rx, y = base - (float) Math.sin(a) * ry;
            fill.setColor(0x55FFD36B);
            c.drawCircle(x, y, 11f, fill);
            fill.setColor(0xFFFFE08A);
            c.drawCircle(x, y, 6.5f, fill);
        } else {
            icons.moon(c, cx, base - ry * 0.45f, 13f, 0.9f);
        }
        tx.setTextSize(12f);
        tx.setColor(0xB3FFFFFF);
        c.drawText("Aufgang", r.left + 16f, base + 20f, tx);
        txR.setTextSize(12f);
        txR.setColor(0xB3FFFFFF);
        c.drawText("Untergang", r.right - 16f, base + 20f, txR);
        tx.setTextSize(16f);
        tx.setColor(Colors.TEXT);
        c.drawText(w.sr.length() > 0 ? w.sr : "–", r.left + 16f, base + 40f, tx);
        txR.setTextSize(16f);
        txR.setColor(Colors.TEXT);
        c.drawText(w.ss.length() > 0 ? w.ss : "–", r.right - 16f, base + 40f, txR);

        // Werte unten
        float y = r.bottom - 40f;
        line.setStrokeWidth(1f);
        line.setColor(0x1AFFFFFF);
        c.drawLine(r.left + 16f, y - 22f, r.right - 16f, y - 22f, line);
        float cw = (r.width() - 32f) / 3f;
        cell(c, r.left + 16f, y, cw, "WIND", windText(w));
        cell(c, r.left + 16f + cw, y, cw, "FEUCHTE", w.hum >= 0 ? w.hum + " %" : "–");
        cell(c, r.left + 16f + 2 * cw, y, cw, "UV-INDEX", Float.isNaN(w.uv) ? "–" : Integer.toString(Math.round(w.uv)));
    }

    /** Hochkant: eine Zeile mit Wind, Feuchte, Auf- und Untergang. */
    private void drawDetailRow(Canvas c, Frame.Weather w, RectF r) {
        float cw = (r.width() - 32f) / 4f, y = r.top + 26f;
        cell(c, r.left + 16f, y, cw, "WIND", windText(w));
        cell(c, r.left + 16f + cw, y, cw, "FEUCHTE", w.hum >= 0 ? w.hum + " %" : "–");
        cell(c, r.left + 16f + 2 * cw, y, cw, "AUFGANG", w.sr.length() > 0 ? w.sr : "–");
        cell(c, r.left + 16f + 3 * cw, y, cw, "UNTERGANG", w.ss.length() > 0 ? w.ss : "–");
    }

    private void cell(Canvas c, float x, float y, float w, String key, String val) {
        tx.setTextSize(11f);
        tx.setColor(0x99FFFFFF);
        c.drawText(key, x, y, tx);
        tx.setTextSize(16f);
        tx.setColor(Colors.TEXT);
        c.drawText(fit(val, tx, w - 6f), x, y + 22f, tx);
    }

    private static String windText(Frame.Weather w) {
        if (Float.isNaN(w.wind)) return "–";
        return Math.round(w.wind) + " km/h" + (w.wdir.length() > 0 ? " " + w.wdir : "");
    }

    // ============================================================== Helfer
    private static float clamp01(float v) {
        return v < 0f ? 0f : (v > 1f ? 1f : v);
    }

    private static float smooth(float e0, float e1, float x) {
        float u = clamp01((x - e0) / (e1 - e0));
        return u * u * (3 - 2 * u);
    }

    private static float bump(float d, float width) {
        float u = 1f - Math.abs(d) / width;
        return u <= 0f ? 0f : u * u * (3 - 2 * u);
    }

    private static String fit(String s, Paint p, float maxW) {
        if (s == null) return "";
        if (p.measureText(s) <= maxW) return s;
        int n = p.breakText(s, true, Math.max(0f, maxW - p.measureText("…")), null);
        return s.substring(0, Math.max(0, n)).trim() + "…";
    }
}
