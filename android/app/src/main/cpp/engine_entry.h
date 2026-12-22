// Entry point from the Android shell into the game engine.
//
// STATUS: the decompiled BO1 engine is not linked into this library yet (see docs/ANDROID_PORT_STATUS.md for the
// measured list of what still blocks it). EngineStart therefore reports exactly that instead of pretending to run.
// When the engine target links, BO1_ENGINE_LINKED is defined by CMake and EngineStart hands the surface, settings and
// game-data VFS to the real engine main loop.
#pragma once

#include <string>

struct ANativeWindow;

namespace bo1 {

enum RendererChoice { RENDERER_AUTO = 0, RENDERER_VULKAN = 1, RENDERER_GLES = 2 };

struct EngineSettings {
    int renderer = RENDERER_AUTO;
    int resolutionPercent = 100;   // 25..100, see display_math.h
    int fpsLimit = 60;             // 0 = unlimited
    bool shaderCache = true;
    float masterVolume = 1.0f;     // 0..1
    bool lowLatencyAudio = true;
    std::string cacheDir;
};

enum EngineStartCode {
    ENGINE_OK = 0,
    ENGINE_NOT_LINKED = 1,
    ENGINE_NO_GAME_DATA = 2,
    ENGINE_NO_SURFACE = 3,
};

struct EngineStartResult {
    int code = ENGINE_NOT_LINKED;
    std::string message;
};

// True only when the engine library is part of this build.
bool EngineLinked();
EngineStartResult EngineStart(ANativeWindow* window, const EngineSettings& settings);
void EngineStop();
bool EngineRunning();

}  // namespace bo1
