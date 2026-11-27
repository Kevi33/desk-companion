package de.deskcompanion;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/**
 * USB-Strom an/aus (PC fährt hoch / ErP schaltet USB ab), Wake/Sleep-Broadcasts der
 * Bridge ({@code adb shell am broadcast -a de.deskcompanion.action.WAKE}) und Boot.
 */
public final class PowerReceiver extends BroadcastReceiver {
    static final String WAKE = "de.deskcompanion.action.WAKE";
    static final String SLEEP = "de.deskcompanion.action.SLEEP";

    @Override
    public void onReceive(Context context, Intent intent) {
        String a = intent.getAction();
        if (a == null) return;
        Controller ctl = ((App) context.getApplicationContext()).controller;
        if (Intent.ACTION_POWER_CONNECTED.equals(a)) {
            ctl.onPower(true);
        } else if (Intent.ACTION_POWER_DISCONNECTED.equals(a)) {
            ctl.onPower(false);
        } else if (WAKE.equals(a) || Intent.ACTION_BOOT_COMPLETED.equals(a)) {
            ctl.wakeRequested();
        } else if (SLEEP.equals(a)) {
            ctl.sleepRequested();
        }
    }
}
