package com.bo1zombies.port;

/** JNI entry points of libbo1port.so (see src/main/cpp/jni_bridge.cpp). */
public final class NativeBridge {
    private static boolean loaded;
    private static String loadError;

    static {
        try {
            System.loadLibrary("bo1port");
            loaded = true;
        } catch (Throwable t) {
            loadError = t.toString();
        }
    }

    private NativeBridge() {}

    public static boolean isLoaded() { return loaded; }
    public static String loadError() { return loadError; }

    // GPU / DXVK requirement check. verdict: 0 not probed, 1 no Vulkan, 2 DXVK baseline not satisfied, 3 satisfied.
    public static native String probeGpu();
    public static native int gpuVerdict();
    public static native String gpuMissing();

    // 64-bit memory layout self-check (the asset loader's pointer scheme).
    public static native String memoryCheck();

    // Game folder VFS.
    public static native void vfsSetOpener(FdOpener opener);
    public static native void vfsSetEntries(String[] paths, long[] sizes);
    public static native boolean vfsExists(String path);
    public static native long vfsSize(String path);
    public static native String vfsReadTest(String path, long offset, int count);
    public static native String ffInspect(String path);

    // Engine.
    public static native void surfaceChanged(android.view.Surface surface);
    public static native boolean engineLinked();
    public static native int engineStart(int renderer, int resolutionPercent, int fpsLimit, boolean shaderCache, float volume,
                                         boolean lowLatencyAudio, String cacheDir);
    public static native String engineMessage();
    public static native void engineStop();
    public static native boolean engineRunning();
    public static native int renderSizeWidth(int displayW, int displayH, int percent);
    public static native int renderSizeHeight(int displayW, int displayH, int percent);

    // Touch and controller.
    public static native void touchConfigure(float w, float h, float[] joystick, float[] buttons);
    public static native void touchEvent(int action, int pointerId, float x, float y);
    public static native float[] touchState();
    public static native int gamepadMap(int keycode);
    public static native void gamepadBind(int keycode, int gameButton);
    public static native void gamepadReset();

    // Logs.
    public static native String logDump();
    public static native void logClear();
    public static native void logLine(String tag, String msg);
}
