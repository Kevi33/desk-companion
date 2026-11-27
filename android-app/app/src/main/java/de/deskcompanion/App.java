package de.deskcompanion;

import android.app.Application;

/** Prozessweiter Einstieg: startet Verbindung, LED-Thread und Zustandslogik genau einmal. */
public final class App extends Application {
    Controller controller;

    @Override
    public void onCreate() {
        super.onCreate();
        controller = new Controller(this);
        controller.start();
    }
}
