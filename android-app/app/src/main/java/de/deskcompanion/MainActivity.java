package de.deskcompanion;

import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;

/**
 * Kiosk-Activity (als HOME-Launcher registriert): Vollbild, keine Systemleisten,
 * über dem Sperrbildschirm, schaltet das Display beim Start ein. Die Zustandslogik
 * liegt im {@link Controller}; die Activity setzt nur Fenster-Flags.
 */
public final class MainActivity extends Activity {
    private Controller ctl;
    private DisplayView view;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        Window w = getWindow();
        w.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN
                | WindowManager.LayoutParams.FLAG_SHOW_WHEN_LOCKED
                | WindowManager.LayoutParams.FLAG_DISMISS_KEYGUARD
                | WindowManager.LayoutParams.FLAG_TURN_SCREEN_ON
                | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                | WindowManager.LayoutParams.FLAG_HARDWARE_ACCELERATED);
        ctl = ((App) getApplication()).controller;
        view = new DisplayView(this, ctl);
        setContentView(view);
        hideSystemUi();
        ctl.attach(this, view);
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemUi();
        applyBrightness();
        ctl.disableKeyguard();
        view.resume();
    }

    @Override
    protected void onPause() {
        view.pause();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        ctl.detach(this);
        super.onDestroy();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemUi();
    }

    /** Kiosk: Zurück-Taste ignorieren (die Sensortasten liegen ohnehin unter der Blende). */
    @Override
    public void onBackPressed() {
        // absichtlich leer
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_MENU || keyCode == KeyEvent.KEYCODE_SEARCH) return true;
        return super.onKeyDown(keyCode, event);
    }

    void setKeepScreenOn(boolean on) {
        if (on) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    /** auto = Lagesensor (quer mit Kabel unten oder hochkant in beide Richtungen), quer, hoch. */
    void applyOrientation() {
        String o = ctl.orientation();
        int want = "quer".equals(o) ? ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
                : "hoch".equals(o) ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT
                : ActivityInfo.SCREEN_ORIENTATION_FULL_SENSOR;
        if (getRequestedOrientation() != want) setRequestedOrientation(want);
    }

    void applyBrightness() {
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        float b = Math.max(0.02f, Math.min(1f, ctl.displayBrightness()));
        if (Math.abs(lp.screenBrightness - b) > 0.005f) {
            lp.screenBrightness = b;
            getWindow().setAttributes(lp);
        }
    }

    private void hideSystemUi() {
        // API 14: LOW_PROFILE/HIDE_NAVIGATION (das Xperia U hat ohnehin Hardware-Sensortasten)
        view.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LOW_PROFILE | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION);
    }
}
