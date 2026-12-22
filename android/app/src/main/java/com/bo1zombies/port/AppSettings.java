package com.bo1zombies.port;

import android.content.Context;
import android.content.SharedPreferences;

/** Typed access to the persisted settings. The engine reads them when it is started. */
public final class AppSettings {
    public static final int RENDERER_AUTO = 0, RENDERER_VULKAN = 1, RENDERER_GLES = 2;

    private final SharedPreferences p;

    public AppSettings(Context context) {
        p = context.getApplicationContext().getSharedPreferences("settings", Context.MODE_PRIVATE);
    }

    public int renderer() { return p.getInt("renderer", RENDERER_AUTO); }
    public int resolutionPercent() { return p.getInt("resolution", 75); }
    public int fpsLimit() { return p.getInt("fps", 60); }
    public boolean shaderCache() { return p.getBoolean("shaderCache", true); }
    public int volumePercent() { return p.getInt("volume", 100); }
    public boolean lowLatencyAudio() { return p.getBoolean("lowLatency", true); }

    public void put(String key, int value) { p.edit().putInt(key, value).apply(); }
    public void put(String key, boolean value) { p.edit().putBoolean(key, value).apply(); }

    public String controls() { return p.getString("controls", null); }
    public void putControls(String s) {
        if (s == null) p.edit().remove("controls").apply();
        else p.edit().putString("controls", s).apply();
    }
}
