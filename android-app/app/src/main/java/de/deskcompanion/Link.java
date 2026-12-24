package de.deskcompanion;

import android.os.SystemClock;
import android.util.Log;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.net.URLEncoder;
import java.util.concurrent.ConcurrentLinkedQueue;

/**
 * Verbindung zur PC-Bridge – nur über USB, WLAN/Mobilfunk bleiben aus.
 *
 * <ul>
 * <li><b>Poll</b> (wie gewünscht): alle 300 ms {@code GET http://localhost:8080/stats}
 * per {@link HttpURLConnection}. Funktioniert mit {@code adb reverse tcp:8080 tcp:8080}
 * – das gibt es allerdings erst ab Android 5.0.</li>
 * <li><b>Push</b> (Fallback für Android 4.0.4): die App lauscht auf 127.0.0.1:8090, die Bridge
 * verbindet sich per {@code adb forward} und schickt alle 300 ms dieselben Frames als
 * JSON-Zeilen. Status und Aktionen gehen über dieselbe Verbindung zurück.</li>
 * </ul>
 * Beide laufen parallel; sobald Push-Frames kommen, pausiert das Polling.
 */
final class Link {
    interface Sink {
        void onFrame(Frame f, String transport);

        /** Gerätestatus als JSON (wird ca. alle 2 s mitgeschickt). */
        String statusJson();
    }

    static final String TAG = "DeskLink";
    static final int PUSH_PORT = 8090;
    static final String BASE_URL = "http://127.0.0.1:8080";
    static final long POLL_MS = 300;
    static final long STATUS_EVERY_MS = 2000;

    private final Sink sink;
    private volatile boolean running;
    private volatile int knownRev = -1;
    private volatile long lastPushFrame;
    private volatile long lastPollOk;
    private volatile Socket pushClient;
    private static final long ASK_TTL_MS = 60000;
    private final java.util.concurrent.atomic.AtomicReference<AskOut> askOut =
            new java.util.concurrent.atomic.AtomicReference<AskOut>();

    /** Wartende Antwort auf ein Genehmigungs-Pop-up. */
    private static final class AskOut {
        final String json;
        final long at;

        AskOut(String json, long at) {
            this.json = json;
            this.at = at;
        }
    }

    private final ConcurrentLinkedQueue<String> outbox = new ConcurrentLinkedQueue<String>();
    private Thread pollThread, serverThread;
    volatile String transport = "";
    /** Kennung für den Gerätestatus in der Bridge (Seriennummer). */
    volatile String deviceId = android.os.Build.SERIAL != null ? android.os.Build.SERIAL : "phone";

    Link(Sink sink) {
        this.sink = sink;
    }

    private volatile int knownWx = -1;
    private volatile int knownCl = -1;
    private volatile int knownSg = -1;

    void setKnownSg(int rev) {
        knownSg = rev;
    }

    void setKnownCl(int rev) {
        knownCl = rev;
    }

    void setKnownWx(int rev) {
        knownWx = rev;
    }

    void setKnownRev(int rev) {
        knownRev = rev;
    }

    synchronized void start() {
        if (running) return;
        running = true;
        pollThread = new Thread(new Runnable() {
            @Override
            public void run() {
                pollLoop();
            }
        }, "dc-poll");
        serverThread = new Thread(new Runnable() {
            @Override
            public void run() {
                serverLoop();
            }
        }, "dc-push");
        pollThread.setPriority(Thread.NORM_PRIORITY - 1);
        pollThread.start();
        serverThread.start();
    }

    synchronized void stop() {
        running = false;
        if (pollThread != null) pollThread.interrupt();
        closeQuietly(pushClient);
    }

    boolean pushActive() {
        return SystemClock.elapsedRealtime() - lastPushFrame < 2500;
    }

    /** Aktion an die Bridge ("focus", "dismiss", "long_press"): über Push, sonst per HTTP. */
    void sendAction(String action) {
        sendAction(action, -1);
    }

    /** @param seq Nummer des Alerts, auf den sich die Aktion bezieht (-1 = keiner). */
    void sendAction(final String action, int seq) {
        final String json = "{\"type\":\"action\",\"action\":\"" + action + "\""
                + (seq >= 0 ? ",\"seq\":" + seq : "") + ",\"id\":\"" + deviceId + "\"}";
        if (pushActive() && pushClient != null) {
            outbox.add(json);
            return;
        }
        new Thread(new Runnable() {
            @Override
            public void run() {
                post("/api/device", json);
            }
        }, "dc-action").start();
    }

    /** Einstellung ändern: {@code partialJson} ist ein Teil der Bridge-Konfiguration, z. B. {"display":{"clock":"12h"}}. */
    void sendSet(String partialJson) {
        send("{\"type\":\"set\",\"cfg\":" + partialJson + ",\"id\":\"" + deviceId + "\"}");
    }

    /** Schnitt-Editor: op an die Bridge (play/stop/save/discard/voice), edit = Schnitt als JSON oder null. */
    void sendClip(String op, String editJson) {
        send("{\"type\":\"clip\",\"op\":\"" + op + "\"" + (editJson != null ? ",\"edit\":" + editJson : "")
                + ",\"id\":\"" + deviceId + "\"}");
    }

    /** Titel-/Bildauswahl: ti = Titel-Index (-1 = Name behalten), ii = Bild-Index (-1 = Wellenform). */
    void sendPick(int ti, int ii, boolean skip) {
        send("{\"type\":\"clip\",\"op\":\"" + (skip ? "skip" : "pick") + "\",\"ti\":" + ti + ",\"ii\":" + ii
                + ",\"id\":\"" + deviceId + "\"}");
    }

    /**
     * Antwort auf ein Genehmigungs-Pop-up. Geht nur per Push: Über HTTP nimmt die Bridge sie nicht an. Bei einem
     * USB-Aussetzer wartet sie und geht beim Wiederverbinden raus. Es gibt nur einen Platz: Die letzte Antwort zählt,
     * nach einer Minute verfällt sie (dann zeigt AskScene das Pop-up wieder).
     * @return true = Verbindung steht, false = wird nachgereicht.
     */
    boolean sendAsk(String id, String what, int n) {
        String json = "{\"type\":\"ask\",\"ask\":" + org.json.JSONObject.quote(id) + ",\"do\":\"" + what + "\""
                + (n >= 0 ? ",\"n\":" + n : "") + ",\"id\":\"" + deviceId + "\"}";
        askOut.set(new AskOut(json, SystemClock.elapsedRealtime()));
        return pushActive() && pushClient != null;
    }

    private void send(final String json) {
        if (pushActive() && pushClient != null) {
            outbox.add(json);
            return;
        }
        new Thread(new Runnable() {
            @Override
            public void run() {
                post("/api/device", json);
            }
        }, "dc-set").start();
    }

    // ------------------------------------------------------------------ Poll
    private void pollLoop() {
        int failures = 0;
        long lastStatus = 0;
        while (running) {
            long t0 = SystemClock.elapsedRealtime();
            if (pushActive()) {
                sleep(1000);
                continue;
            }
            StringBuilder url = new StringBuilder(BASE_URL).append("/stats?cfg=").append(knownRev)
                    .append("&wx=").append(knownWx).append("&cl=").append(knownCl)
                    .append("&sg=").append(knownSg);
            if (t0 - lastStatus >= STATUS_EVERY_MS) {
                try {
                    url.append("&dev=").append(URLEncoder.encode(sink.statusJson(), "UTF-8"));
                    lastStatus = t0;
                } catch (Exception ignored) {
                    // Status ist optional
                }
            }
            HttpURLConnection c = null;
            try {
                c = (HttpURLConnection) new URL(url.toString()).openConnection();
                c.setConnectTimeout(800);
                c.setReadTimeout(2500);
                c.setUseCaches(false);
                c.setRequestProperty("Accept-Encoding", "identity");
                int code = c.getResponseCode();
                InputStream in = code == 200 ? c.getInputStream() : c.getErrorStream();
                String body = readAll(in);
                if (code == 200) {
                    Frame f = Frame.parse(body, SystemClock.elapsedRealtime());
                    lastPollOk = SystemClock.elapsedRealtime();
                    transport = "poll";
                    sink.onFrame(f, "poll");
                    failures = 0;
                } else {
                    failures++;
                }
            } catch (Exception e) {
                failures++;
                if (failures == 1 || failures % 50 == 0) Log.d(TAG, "Poll fehlgeschlagen: " + e);
                if (c != null) c.disconnect();
            }
            long period = failures == 0 ? POLL_MS : Math.min(3000, 400L * failures);
            sleep(Math.max(10, period - (SystemClock.elapsedRealtime() - t0)));
        }
    }

    private void post(String path, String json) {
        HttpURLConnection c = null;
        try {
            c = (HttpURLConnection) new URL(BASE_URL + path).openConnection();
            c.setConnectTimeout(1000);
            c.setReadTimeout(2000);
            c.setDoOutput(true);
            c.setRequestMethod("POST");
            c.setRequestProperty("Content-Type", "application/json");
            byte[] b = json.getBytes("UTF-8");
            c.setFixedLengthStreamingMode(b.length);
            OutputStream os = c.getOutputStream();
            os.write(b);
            os.close();
            readAll(c.getResponseCode() == 200 ? c.getInputStream() : c.getErrorStream());
        } catch (Exception e) {
            Log.d(TAG, "POST " + path + " fehlgeschlagen: " + e);
            if (c != null) c.disconnect();
        }
    }

    // ------------------------------------------------------------------ Push
    private void serverLoop() {
        while (running) {
            ServerSocket ss = null;
            try {
                ss = new ServerSocket();
                ss.setReuseAddress(true);
                ss.bind(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), PUSH_PORT), 2);
                Log.i(TAG, "Push-Server lauscht auf 127.0.0.1:" + PUSH_PORT);
                while (running) {
                    final Socket s = ss.accept();
                    closeQuietly(pushClient); // nur eine Bridge gleichzeitig
                    pushClient = s;
                    Thread t = new Thread(new Runnable() {
                        @Override
                        public void run() {
                            handlePush(s);
                        }
                    }, "dc-push-conn");
                    t.start();
                }
            } catch (IOException e) {
                Log.w(TAG, "Push-Server: " + e);
            } finally {
                if (ss != null) {
                    try {
                        ss.close();
                    } catch (IOException ignored) {
                        // egal
                    }
                }
            }
            sleep(2000);
        }
    }

    private void handlePush(Socket s) {
        long lastStatus = 0;
        try {
            s.setTcpNoDelay(true);
            s.setSoTimeout(5000);
            BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), "UTF-8"), 16384);
            OutputStream out = s.getOutputStream();
            write(out, "{\"type\":\"hello\",\"proto\":1}");
            Log.i(TAG, "Bridge per Push verbunden");
            String line;
            while (running && (line = in.readLine()) != null) {
                if (line.length() == 0) continue;
                long now = SystemClock.elapsedRealtime();
                try {
                    Frame f = Frame.parse(line, now);
                    lastPushFrame = now;
                    transport = "push";
                    sink.onFrame(f, "push");
                } catch (Exception e) {
                    Log.d(TAG, "Ungültige Push-Zeile: " + e);
                }
                if (now - lastStatus >= STATUS_EVERY_MS) {
                    lastStatus = now;
                    String st = sink.statusJson();
                    write(out, st.length() > 2 ? "{\"type\":\"status\"," + st.substring(1) : st);
                }
                AskOut ask = askOut.getAndSet(null);
                if (ask != null && now - ask.at < ASK_TTL_MS) write(out, ask.json);
                String msg;
                while ((msg = outbox.poll()) != null) write(out, msg);
            }
        } catch (SocketTimeoutException e) {
            Log.i(TAG, "Push: 5 s keine Daten – Verbindung geschlossen");
        } catch (IOException e) {
            Log.i(TAG, "Push getrennt: " + e);
        } finally {
            closeQuietly(s);
            if (pushClient == s) pushClient = null;
        }
    }

    private static void write(OutputStream out, String json) throws IOException {
        out.write((json + "\n").getBytes("UTF-8"));
        out.flush();
    }

    // --------------------------------------------------------------- Helfer
    private static String readAll(InputStream in) throws IOException {
        if (in == null) return "";
        try {
            ByteArrayOutputStream bos = new ByteArrayOutputStream(4096);
            byte[] buf = new byte[4096];
            int n;
            while ((n = in.read(buf)) != -1) bos.write(buf, 0, n);
            return bos.toString("UTF-8");
        } finally {
            in.close();
        }
    }

    private static void closeQuietly(Socket s) {
        if (s == null) return;
        try {
            s.close();
        } catch (IOException ignored) {
            // egal
        }
    }

    private static void sleep(long ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException ignored) {
            // weiter
        }
    }
}
