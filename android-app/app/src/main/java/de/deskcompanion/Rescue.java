package de.deskcompanion;

import android.app.ActivityManager;
import android.app.Notification;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

import java.util.List;

/**
 * Notausgang über die Benachrichtigungsleiste: Die Hardware-Tasten liegen unter der Blende. Schiebt sich eine andere
 * App nach vorn (Absturzmeldung, Play-Store-Fehlerbericht, Einstellungen …), reicht es, die Leiste herunterzuziehen
 * und „Desk Companion“ anzutippen: die App kommt zurück nach vorn (singleTask räumt alles darüber in ihrem Task weg)
 * und anschließend werden alle Apps im Hintergrund beendet.
 */
final class Rescue {
    static final String EXTRA = "de.deskcompanion.RESCUE";
    private static final int NOTIF_ID = 1;
    private static final String TAG = "DeskRescue";

    private Rescue() {}

    /** Dauerhafte Benachrichtigung (nicht wegwischbar). Mehrfach aufrufen ist harmlos. */
    @SuppressWarnings("deprecation")
    static void showNotification(Context ctx) {
        try {
            Intent i = new Intent(ctx, MainActivity.class)
                    .putExtra(EXTRA, true)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
            PendingIntent pi = PendingIntent.getActivity(ctx, 0, i, PendingIntent.FLAG_UPDATE_CURRENT);
            Notification n = new Notification.Builder(ctx)
                    .setSmallIcon(R.drawable.ic_launcher)
                    .setContentTitle("Desk Companion – zurück zur App")
                    .setContentText("Antippen: App nach vorn holen und Hintergrund-Apps schließen")
                    .setContentIntent(pi)
                    .setOngoing(true)
                    .setWhen(0)
                    .getNotification();   // build() gibt es erst ab API 16
            n.flags |= Notification.FLAG_NO_CLEAR | Notification.FLAG_ONGOING_EVENT;
            ((NotificationManager) ctx.getSystemService(Context.NOTIFICATION_SERVICE)).notify(NOTIF_ID, n);
        } catch (Exception e) {
            Log.w(TAG, "Benachrichtigung: " + e);
        }
    }

    /** Alle Apps im Hintergrund beenden (außer dieser). @return Zahl der beendeten Pakete. */
    static int killBackground(Context ctx) {
        int n = 0;
        try {
            ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
            List<ActivityManager.RunningAppProcessInfo> procs = am.getRunningAppProcesses();
            if (procs == null) return 0;
            String own = ctx.getPackageName();
            for (ActivityManager.RunningAppProcessInfo p : procs) {
                if (p.pkgList == null) continue;
                // Nur, was nicht sichtbar ist; persistente Systemdienste beendet Android ohnehin nicht.
                if (p.importance < ActivityManager.RunningAppProcessInfo.IMPORTANCE_SERVICE) continue;
                for (String pkg : p.pkgList) {
                    if (own.equals(pkg) || "android".equals(pkg)) continue;
                    am.killBackgroundProcesses(pkg);
                    n++;
                }
            }
            Log.i(TAG, n + " Hintergrund-Pakete beendet");
        } catch (Exception e) {
            Log.w(TAG, "Hintergrund-Apps beenden: " + e);
        }
        return n;
    }
}
