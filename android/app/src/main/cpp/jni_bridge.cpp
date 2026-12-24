// JNI bridge between the Java launcher (com.bo1zombies.port.NativeBridge) and the native platform layer.
#include <jni.h>

#include <android/native_window_jni.h>

#include <mutex>
#include <string>
#include <vector>

#include "bo1/display_math.h"
#include "bo1/ff_inspect.h"
#include "bo1/frame_pacer.h"
#include "bo1/game_fs.h"
#include "bo1/gamepad_map.h"
#include "bo1/gpu_probe.h"
#include "bo1/log.h"
#include "bo1/low_window.h"
#include "bo1/memory_check.h"
#include "bo1/touch_input.h"
#include "engine_entry.h"

namespace bo1 {
GameFileSystem& GlobalGameFs() {
    static GameFileSystem fs;
    return fs;
}
}  // namespace bo1

namespace {

using bo1::GlobalGameFs;

JavaVM* g_vm = nullptr;
jobject g_opener = nullptr;     // global ref: com.bo1zombies.port.FdOpener
jmethodID g_openFd = nullptr;   // int openFd(String path)

std::mutex g_gpuMu;
bo1::GpuProbeResult g_gpu;
bool g_gpuDone = false;

std::mutex g_touchMu;
bo1::TouchControls g_touch;
bo1::GamepadMapper g_pad;

ANativeWindow* g_window = nullptr;

std::mutex g_engineMu;
std::string g_engineMessage;

std::string ToStd(JNIEnv* env, jstring s) {
    if (!s) return std::string();
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string r = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return r;
}

jstring ToJava(JNIEnv* env, const std::string& s) { return env->NewStringUTF(s.c_str()); }

// Called from native threads (the VFS reads on the engine's loader threads), so attach on demand.
int OpenViaJava(const std::string& path) {
    if (!g_vm || !g_opener) return -1;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
#if defined(__ANDROID__)
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return -1;
#else  // the JDK's jni.h takes void** (the NDK's takes JNIEnv**); only used for host syntax checks
        if (g_vm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr) != JNI_OK) return -1;
#endif
        attached = true;
    }
    jstring jp = env->NewStringUTF(path.c_str());
    jint fd = env->CallIntMethod(g_opener, g_openFd, jp);
    env->DeleteLocalRef(jp);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        fd = -1;
    }
    if (attached) g_vm->DetachCurrentThread();
    return fd;
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_vm = vm;
    BO1_LOGI("jni", "libbo1port loaded");
    return JNI_VERSION_1_6;
}

#define BRIDGE(ret, name) JNIEXPORT ret JNICALL Java_com_bo1zombies_port_NativeBridge_##name

BRIDGE(jstring, probeGpu)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(g_gpuMu);
    g_gpu = bo1::RunGpuProbe();
    g_gpuDone = true;
    BO1_LOGI("gpu", "probe: vulkan=%d device='%s' dxvkMissing=%d unknown=%d", g_gpu.vulkanDeviceFound, g_gpu.vulkanDeviceName.c_str(),
             g_gpu.dxvkMissing, g_gpu.dxvkUnknown);
    return ToJava(env, g_gpu.report);
}

// 0 = not probed, 1 = Vulkan missing, 2 = DXVK baseline not satisfied, 3 = DXVK baseline satisfied.
BRIDGE(jint, gpuVerdict)(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(g_gpuMu);
    if (!g_gpuDone) return 0;
    if (!g_gpu.vulkanDeviceFound) return 1;
    return g_gpu.dxvkBaselineSatisfied ? 3 : 2;
}

BRIDGE(jstring, gpuMissing)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(g_gpuMu);
    std::string s;
    for (const std::string& m : g_gpu.missingItems) {
        s += m;
        s += '\n';
    }
    return ToJava(env, s);
}

BRIDGE(jstring, memoryCheck)(JNIEnv* env, jclass) {
    std::string r = bo1::RunMemoryCheck() + "\n" + bo1::RunLowWindowCheck("libbo1probe.so");
    BO1_LOGI("memory", "%s", r.c_str());
    return ToJava(env, r);
}

// ---- game folder VFS --------------------------------------------------------------------------------------------
BRIDGE(void, vfsSetOpener)(JNIEnv* env, jclass, jobject opener) {
    if (g_opener) {
        env->DeleteGlobalRef(g_opener);
        g_opener = nullptr;
    }
    if (!opener) return;
    g_opener = env->NewGlobalRef(opener);
    jclass cls = env->GetObjectClass(opener);
    g_openFd = env->GetMethodID(cls, "openFd", "(Ljava/lang/String;)I");
    GlobalGameFs().setOpener(OpenViaJava);
}

BRIDGE(void, vfsSetEntries)(JNIEnv* env, jclass, jobjectArray paths, jlongArray sizes) {
    std::vector<bo1::GameFileSystem::Entry> entries;
    jsize n = paths ? env->GetArrayLength(paths) : 0;
    std::vector<jlong> sz(static_cast<size_t>(n), -1);
    if (sizes && env->GetArrayLength(sizes) >= n && n > 0) env->GetLongArrayRegion(sizes, 0, n, sz.data());
    entries.reserve(static_cast<size_t>(n));
    for (jsize i = 0; i < n; ++i) {
        jstring js = static_cast<jstring>(env->GetObjectArrayElement(paths, i));
        entries.push_back({ToStd(env, js), static_cast<int64_t>(sz[static_cast<size_t>(i)])});
        env->DeleteLocalRef(js);
    }
    GlobalGameFs().setEntries(entries);
    BO1_LOGI("vfs", "%zu game files registered", entries.size());
}

BRIDGE(jboolean, vfsExists)(JNIEnv* env, jclass, jstring path) { return GlobalGameFs().exists(ToStd(env, path)); }
BRIDGE(jlong, vfsSize)(JNIEnv* env, jclass, jstring path) { return GlobalGameFs().size(ToStd(env, path)); }

// Opens `path` through the same code path the engine will use (case-insensitive name -> SAF file descriptor -> pread),
// reads up to `count` bytes at `offset` and returns them as a hex string, or an "error: ..." message.
BRIDGE(jstring, vfsReadTest)(JNIEnv* env, jclass, jstring path, jlong offset, jint count) {
    std::string p = ToStd(env, path);
    bo1::GameFileSystem& fs = GlobalGameFs();
    int h = fs.open(p);
    if (h < 0) return ToJava(env, "error: open failed (" + std::to_string(h) + ")");
    std::vector<uint8_t> buf(static_cast<size_t>(count > 0 && count <= 4096 ? count : 16));
    int64_t n = fs.read(h, buf.data(), buf.size(), offset);
    int64_t total = fs.handleSize(h);
    fs.close(h);
    if (n < 0) return ToJava(env, "error: read failed (" + std::to_string(n) + ")");
    static const char* hex = "0123456789abcdef";
    std::string out = "size=" + std::to_string(total) + " read=" + std::to_string(n) + " bytes: ";
    for (int64_t i = 0; i < n; ++i) {
        out += hex[buf[static_cast<size_t>(i)] >> 4];
        out += hex[buf[static_cast<size_t>(i)] & 15];
    }
    return ToJava(env, out);
}

// Parses the header and asset table of a fastfile in the game folder (see bo1/ff_inspect.h).
BRIDGE(jstring, ffInspect)(JNIEnv* env, jclass, jstring path) {
    std::string p = ToStd(env, path);
    bo1::GameFileSystem& fs = GlobalGameFs();
    int h = fs.open(p);
    if (h < 0) return ToJava(env, "RESULT: FAILED - cannot open " + p + " (" + std::to_string(h) + ")");
    bo1::FastfileReport r = bo1::InspectFastfile(
        [&](void* buf, size_t count, int64_t offset) { return fs.read(h, buf, count, offset); });
    fs.close(h);
    BO1_LOGI("ff", "%s: %s %s", p.c_str(), r.ok ? "ok" : "failed", r.error.c_str());
    return ToJava(env, p + "\n" + r.toText());
}

// ---- engine ------------------------------------------------------------------------------------------------------
BRIDGE(void, surfaceChanged)(JNIEnv* env, jclass, jobject surface) {
    if (g_window) {
        ANativeWindow_release(g_window);
        g_window = nullptr;
    }
    if (surface) g_window = ANativeWindow_fromSurface(env, surface);
}

BRIDGE(jint, engineStart)(JNIEnv* env, jclass, jint renderer, jint resPercent, jint fpsLimit, jboolean shaderCache, jfloat volume,
                          jboolean lowLatency, jstring cacheDir) {
    bo1::EngineSettings s;
    s.renderer = renderer;
    s.resolutionPercent = resPercent;
    s.fpsLimit = fpsLimit;
    s.shaderCache = shaderCache;
    s.masterVolume = volume;
    s.lowLatencyAudio = lowLatency;
    s.cacheDir = ToStd(env, cacheDir);
    bo1::EngineStartResult r = bo1::EngineStart(g_window, s);
    {
        std::lock_guard<std::mutex> lock(g_engineMu);
        g_engineMessage = r.message;
    }
    BO1_LOGI("engine", "EngineStart -> %d", r.code);
    return r.code;
}

// Message of the last engineStart call (empty before the first one).
BRIDGE(jstring, engineMessage)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(g_engineMu);
    return ToJava(env, g_engineMessage);
}

BRIDGE(jboolean, engineLinked)(JNIEnv*, jclass) { return bo1::EngineLinked(); }
BRIDGE(void, engineStop)(JNIEnv*, jclass) { bo1::EngineStop(); }
BRIDGE(jboolean, engineRunning)(JNIEnv*, jclass) { return bo1::EngineRunning(); }

BRIDGE(jint, renderSizeWidth)(JNIEnv*, jclass, jint w, jint h, jint percent) { return bo1::ScaledRenderSize(w, h, percent).width; }
BRIDGE(jint, renderSizeHeight)(JNIEnv*, jclass, jint w, jint h, jint percent) { return bo1::ScaledRenderSize(w, h, percent).height; }

// ---- touch / gamepad -----------------------------------------------------------------------------------------------
// joystick: {cx, cy, radius, deadzone, floating(0/1), zoneWidth}; buttons: flat array of {id, cx, cy, radius}.
BRIDGE(void, touchConfigure)(JNIEnv* env, jclass, jfloat w, jfloat h, jfloatArray joystick, jfloatArray buttons) {
    std::lock_guard<std::mutex> lock(g_touchMu);
    g_touch.setViewSize(w, h);
    if (joystick && env->GetArrayLength(joystick) >= 6) {
        jfloat j[6];
        env->GetFloatArrayRegion(joystick, 0, 6, j);
        bo1::JoystickConfig c;
        c.cx = j[0]; c.cy = j[1]; c.radius = j[2]; c.deadzone = j[3]; c.floating = j[4] != 0.f; c.zoneWidth = j[5];
        g_touch.setJoystick(c);
    }
    std::vector<bo1::ButtonDef> defs;
    jsize n = buttons ? env->GetArrayLength(buttons) / 4 : 0;
    if (n > 0) {
        std::vector<jfloat> b(static_cast<size_t>(n) * 4);
        env->GetFloatArrayRegion(buttons, 0, n * 4, b.data());
        for (jsize i = 0; i < n; ++i) {
            bo1::ButtonDef d;
            d.id = static_cast<int>(b[static_cast<size_t>(i) * 4]);
            d.cx = b[static_cast<size_t>(i) * 4 + 1];
            d.cy = b[static_cast<size_t>(i) * 4 + 2];
            d.radius = b[static_cast<size_t>(i) * 4 + 3];
            defs.push_back(d);
        }
    }
    g_touch.setButtons(defs);
}

// action: 0 down, 1 up, 2 move, 3 cancel
BRIDGE(void, touchEvent)(JNIEnv*, jclass, jint action, jint pointerId, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lock(g_touchMu);
    switch (action) {
        case 0: g_touch.pointerDown(pointerId, x, y); break;
        case 1: g_touch.pointerUp(pointerId); break;
        case 2: g_touch.pointerMove(pointerId, x, y); break;
        default: g_touch.cancelAll(); break;
    }
}

// {lx, ly, buttonsBitmask, joyActive, baseX, baseY, knobX, knobY, joyRadiusPx}
BRIDGE(jfloatArray, touchState)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(g_touchMu);
    bo1::TouchControls::State s = g_touch.state();
    float bx = 0, by = 0, kx = 0, ky = 0;
    g_touch.joystickBase(bx, by);
    g_touch.joystickKnob(kx, ky);
    jfloat out[9] = {s.lx, s.ly, static_cast<jfloat>(s.buttons), g_touch.joystickActive() ? 1.f : 0.f, bx, by, kx, ky, g_touch.joystickRadiusPx()};
    jfloatArray arr = env->NewFloatArray(9);
    env->SetFloatArrayRegion(arr, 0, 9, out);
    return arr;
}

BRIDGE(jint, gamepadMap)(JNIEnv*, jclass, jint keycode) { return g_pad.map(keycode); }
BRIDGE(void, gamepadBind)(JNIEnv*, jclass, jint keycode, jint gameButton) { g_pad.set(keycode, gameButton); }
BRIDGE(void, gamepadReset)(JNIEnv*, jclass) { g_pad.reset(); }

// ---- logs ------------------------------------------------------------------------------------------------------------
BRIDGE(jstring, logDump)(JNIEnv* env, jclass) { return ToJava(env, bo1::LogDump()); }
BRIDGE(void, logClear)(JNIEnv*, jclass) { bo1::LogClear(); }
BRIDGE(void, logLine)(JNIEnv* env, jclass, jstring tag, jstring msg) {
    BO1_LOGI(ToStd(env, tag).c_str(), "%s", ToStd(env, msg).c_str());
}

}  // extern "C"
