package de.deskcompanion;

/** Zahlen-/Zeitformatierung fürs Display (deutsch, Dezimalkomma). Ganzzahlen ohne Allokation. */
final class Fmt {
    private static final String[] INTS = new String[1001];
    static final String[] WEEKDAYS = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};

    static {
        for (int i = 0; i < INTS.length; i++) INTS[i] = Integer.toString(i);
    }

    private Fmt() {}

    static String i(int v) {
        return v >= 0 && v < INTS.length ? INTS[v] : Integer.toString(v);
    }

    /** Eine Nachkommastelle mit Komma: 12,4 */
    static String d1(double v) {
        long t = Math.round(v * 10.0);
        long whole = t / 10, frac = Math.abs(t % 10);
        return (t < 0 && whole == 0 ? "-" : "") + whole + "," + frac;
    }

    /** Bytes/s -> "12,4 MB/s", "830 KB/s", "0 B/s". */
    static String rate(double bps) {
        if (bps < 0 || Double.isNaN(bps)) return "–";
        if (bps >= 1024.0 * 1024.0 * 100.0) return Math.round(bps / (1024.0 * 1024.0)) + " MB/s";
        if (bps >= 1024.0 * 1024.0) return d1(bps / (1024.0 * 1024.0)) + " MB/s";
        if (bps >= 1024.0) return Math.round(bps / 1024.0) + " KB/s";
        return Math.round(bps) + " B/s";
    }

    /** Minuten bis Reset -> "1h 20m" / "5d 2h" / "45m". */
    static String reset(int min) {
        if (min < 0) return "–";
        if (min >= 1440) return (min / 1440) + "d " + ((min % 1440) / 60) + "h";
        if (min >= 60) return (min / 60) + "h " + (min % 60) + "m";
        return min + "m";
    }

    /** Sekunden -> "0:42" / "12:05" / "1:02:03". */
    static String eta(int s) {
        if (s < 0) return "";
        int h = s / 3600, m = (s % 3600) / 60, sec = s % 60;
        String ss = sec < 10 ? "0" + sec : i(sec);
        if (h > 0) return h + ":" + (m < 10 ? "0" + m : i(m)) + ":" + ss;
        return m + ":" + ss;
    }

    static String two(int v) {
        return v < 10 ? "0" + v : i(v);
    }
}
