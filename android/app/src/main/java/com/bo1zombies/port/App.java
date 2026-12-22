package com.bo1zombies.port;

import android.app.Application;

import java.io.File;
import java.io.FileOutputStream;
import java.io.PrintStream;

/** Records uncaught Java exceptions to a file so they can be read in-app on a phone without adb. */
public final class App extends Application {
    static final String CRASH_FILE = "last_crash.txt";

    @Override
    public void onCreate() {
        super.onCreate();
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            try (PrintStream out = new PrintStream(new FileOutputStream(new File(getFilesDir(), CRASH_FILE)))) {
                out.println("thread: " + thread.getName());
                error.printStackTrace(out);
            } catch (Exception ignored) {
                // Nothing useful can be done while crashing.
            }
            if (previous != null) previous.uncaughtException(thread, error);
        });
    }
}
