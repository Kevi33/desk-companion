package de.deskcompanion;

import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.util.Log;

/**
 * Kurze, synthetisierte Glockentöne (keine Audiodateien nötig).
 * Alert: zwei Anschläge auf C#5 (554,4 Hz); Reset: aufsteigend C#5 → G#5.
 * Hüllkurve: 4 ms Attack, Anschlag, exponentielles Ausklingen.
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
                    short[] alert = mix(new float[]{554.37f, 554.37f}, new float[]{0f, 0.28f}, 1.4f);
                    short[] reset = mix(new float[]{554.37f, 830.61f}, new float[]{0f, 0.22f}, 1.6f);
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

    /** Glockenklang: Grundton + leicht inharmonische Obertöne, je Anschlag eigene Hüllkurve. */
    private static short[] mix(float[] freqs, float[] starts, float seconds) {
        int n = (int) (RATE * seconds);
        float[] buf = new float[n];
        float[] partial = {1f, 2.0f, 2.76f, 5.4f};
        float[] amp = {1f, 0.45f, 0.22f, 0.08f};
        float[] decay = {2.6f, 4.0f, 6.0f, 9.0f};
        for (int s = 0; s < freqs.length; s++) {
            int off = (int) (starts[s] * RATE);
            for (int i = off; i < n; i++) {
                float t = (i - off) / (float) RATE;
                float attack = Math.min(1f, t / 0.004f);
                float v = 0f;
                for (int p = 0; p < partial.length; p++) {
                    v += amp[p] * (float) Math.exp(-decay[p] * t) * (float) Math.sin(2 * Math.PI * freqs[s] * partial[p] * t);
                }
                buf[i] += v * attack * 0.42f;
            }
        }
        short[] out = new short[n];
        for (int i = 0; i < n; i++) {
            float fade = i > n - 400 ? (n - i) / 400f : 1f;
            float v = Math.max(-1f, Math.min(1f, buf[i] * fade));
            out[i] = (short) (v * 32000);
        }
        return out;
    }
}
