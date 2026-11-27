package de.deskcompanion;

import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.util.Log;

/**
 * Kurze, synthetisierte Hinweistöne (keine Audiodateien nötig) – ein einzelner, weicher
 * Marimba-/Glaston im Stil der Windows-11-Benachrichtigungen: ein Anschlag, sanfter Einsatz,
 * knackiges Ausklingen. Bewusst leise gemischt, damit der kleine Handylautsprecher nicht übersteuert.
 * Alert: ein Ton auf A5; Reset/fertig: ein hellerer Ton auf E6.
 */
final class Chime {
    private static final int RATE = 22050;
    private AudioTrack alertTrack, resetTrack;
    private volatile boolean ready;

    void prepare() {
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    short[] alert = mix(new float[]{880.00f}, new float[]{0f}, 0.70f);
                    short[] reset = mix(new float[]{1318.51f}, new float[]{0f}, 0.70f);
                    alertTrack = track(alert);
                    resetTrack = track(reset);
                    ready = alertTrack != null && resetTrack != null;
                } catch (Throwable t) {
                    Log.w("DeskChime", "Ton-Synthese fehlgeschlagen: " + t);
                }
            }
        }, "dc-chime").start();
    }

    void play(String kind, int volumePct) {
        if (!ready || volumePct <= 0) return;
        AudioTrack t = "reset".equals(kind) ? resetTrack : alertTrack;
        try {
            float v = Math.min(1f, volumePct / 100f);
            t.setStereoVolume(v, v);
            if (t.getPlayState() == AudioTrack.PLAYSTATE_PLAYING) t.stop();
            t.reloadStaticData();
            t.play();
        } catch (Exception e) {
            Log.w("DeskChime", "Abspielen fehlgeschlagen: " + e);
        }
    }

    private static AudioTrack track(short[] pcm) {
        AudioTrack t = new AudioTrack(AudioManager.STREAM_MUSIC, RATE, AudioFormat.CHANNEL_OUT_MONO,
                AudioFormat.ENCODING_PCM_16BIT, pcm.length * 2, AudioTrack.MODE_STATIC);
        t.write(pcm, 0, pcm.length);
        return t.getState() == AudioTrack.STATE_INITIALIZED ? t : null;
    }

    /**
     * Weicher Marimba-/Glaston: Grundton + ein leiser Oberton (4×), der schnell verklingt und den sanften
     * Anschlag gibt. 8 ms weicher Einsatz, zügiges Ausklingen. Am Ende wird auf einen festen, niedrigen
     * Pegel normalisiert (~60 %), damit nichts clippt und der Handylautsprecher nicht verzerrt.
     */
    private static short[] mix(float[] freqs, float[] starts, float seconds) {
        int n = (int) (RATE * seconds);
        float[] buf = new float[n];
        float[] partial = {1f, 4f};            // nur ein dezenter Oberton – keine schrillen hohen Anteile
        float[] amp = {1f, 0.12f};
        float[] decay = {6.5f, 18f};
        for (int s = 0; s < freqs.length; s++) {
            int off = (int) (starts[s] * RATE);
            for (int i = off; i < n; i++) {
                float t = (i - off) / (float) RATE;
                float attack = t < 0.008f ? (float) (0.5 - 0.5 * Math.cos(Math.PI * t / 0.008f)) : 1f;
                float v = 0f;
                for (int p = 0; p < partial.length; p++) {
                    v += amp[p] * (float) Math.exp(-decay[p] * t) * (float) Math.sin(2 * Math.PI * freqs[s] * partial[p] * t);
                }
                buf[i] += v * attack;
            }
        }
        float peak = 0f;
        for (int i = 0; i < n; i++) {
            float fade = i > n - 1200 ? (n - i) / 1200f : 1f;
            buf[i] *= fade;
            peak = Math.max(peak, Math.abs(buf[i]));
        }
        float scale = peak > 0.0001f ? 0.6f * 32000f / peak : 0f;    // fester, sicherer Spitzenpegel
        short[] out = new short[n];
        for (int i = 0; i < n; i++) {
            out[i] = (short) Math.max(-32000f, Math.min(32000f, buf[i] * scale));
        }
        return out;
    }
}
