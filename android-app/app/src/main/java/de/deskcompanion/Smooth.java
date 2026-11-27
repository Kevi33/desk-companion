package de.deskcompanion;

import android.animation.ValueAnimator;
import android.view.animation.DecelerateInterpolator;

/**
 * Ein weich animierter Zahlenwert: jeder neue Zielwert startet einen
 * {@link ValueAnimator} vom aktuellen (ggf. noch laufenden) Wert aus.
 * Muss auf dem UI-Thread benutzt werden. Keine Boxing-Allokation pro Frame.
 */
final class Smooth implements ValueAnimator.AnimatorUpdateListener {
    private final ValueAnimator anim;
    private float from, to, value;
    private boolean valid;

    Smooth(long durationMs) {
        anim = ValueAnimator.ofFloat(0f, 1f);
        anim.setDuration(durationMs);
        anim.setInterpolator(new DecelerateInterpolator(1.6f));
        anim.addUpdateListener(this);
    }

    /** Neues Ziel. NaN = "kein Wert" (springt ohne Animation). */
    void set(float target) {
        if (Float.isNaN(target)) {
            anim.cancel();
            valid = false;
            value = to = from = 0f;
            return;
        }
        if (!valid) {
            snap(target);
            return;
        }
        if (target == to) return;
        from = value;
        to = target;
        anim.cancel();
        anim.start();
    }

    void snap(float target) {
        anim.cancel();
        from = to = value = target;
        valid = !Float.isNaN(target);
    }

    float get() {
        return value;
    }

    float target() {
        return to;
    }

    boolean valid() {
        return valid;
    }

    @Override
    public void onAnimationUpdate(ValueAnimator a) {
        value = from + (to - from) * a.getAnimatedFraction();
    }
}
