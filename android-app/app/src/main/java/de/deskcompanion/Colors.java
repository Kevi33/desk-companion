package de.deskcompanion;

/** Farb-Hilfen ohne Objekt-Allokation (alles int-ARGB). */
final class Colors {
    static final int BLACK = 0xFF000000;
    static final int TEXT = 0xFFF4F2EC;
    static final int DIM = 0xFF9B9890;
    static final int FAINT = 0xFF5F5D58;
    static final int CARD = 0xFF101010;
    static final int TRACK = 0xFF242424;
    static final int GOOD = 0xFF7FA35B;
    static final int BATTERY = 0xFF46D160;  // Akku voll genug: helles, sattes Grün
    static final int WARN = 0xFFE0A03A;
    static final int BAD = 0xFFD4483B;
    static final int FABLE = 0xFF9775C7;
    static final int CLAUDE = 0xFFD97757;   // Claude-Orange (Limit-Balken)

    private Colors() {}

    /** "#D95B26" / "D95B26" -> 0xFFD95B26; bei Fehlern {@code fallback}. */
    static int parse(String hex, int fallback) {
        if (hex == null) return fallback;
        String h = hex.trim();
        if (h.startsWith("#")) h = h.substring(1);
        if (h.length() != 6) return fallback;
        try {
            return 0xFF000000 | Integer.parseInt(h, 16);
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    static int lerp(int a, int b, float t) {
        if (t <= 0f) return a;
        if (t >= 1f) return b;
        int aa = a >>> 24, ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
        int ba = b >>> 24, br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
        return ((int) (aa + (ba - aa) * t + 0.5f) << 24)
                | ((int) (ar + (br - ar) * t + 0.5f) << 16)
                | ((int) (ag + (bg - ag) * t + 0.5f) << 8)
                | (int) (ab + (bb - ab) * t + 0.5f);
    }

    /** Multipliziert den Alphakanal mit {@code a} (0..1). */
    static int alpha(int c, float a) {
        if (a >= 1f) return c;
        if (a <= 0f) return c & 0x00FFFFFF;
        int al = (int) ((c >>> 24) * a + 0.5f);
        return (c & 0x00FFFFFF) | (al << 24);
    }

    /** Helligkeit skalieren (0 = schwarz, 1 = unverändert). */
    static int shade(int c, float f) {
        int r = Math.min(255, (int) (((c >> 16) & 0xFF) * f));
        int g = Math.min(255, (int) (((c >> 8) & 0xFF) * f));
        int b = Math.min(255, (int) ((c & 0xFF) * f));
        return (c & 0xFF000000) | (r << 16) | (g << 8) | b;
    }

    /** Wahrgenommene Helligkeit 0..1 (für Kontrastentscheidungen). */
    static float luma(int c) {
        return (0.2126f * ((c >> 16) & 0xFF) + 0.7152f * ((c >> 8) & 0xFF) + 0.0722f * (c & 0xFF)) / 255f;
    }

    /** Fortschrittsverlauf wie die LED: Orange (0 %) -> Cyan (50 %) -> Grün (100 %). */
    static int progress(float pct) {
        float p = Math.max(0f, Math.min(100f, pct)) / 100f;
        final int orange = 0xFFFF7A1A, cyan = 0xFF00D8FF, green = 0xFF2BE36B;
        return p < 0.5f ? lerp(orange, cyan, p * 2f) : lerp(cyan, green, (p - 0.5f) * 2f);
    }
}
