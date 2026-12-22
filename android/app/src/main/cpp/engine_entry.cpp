#include "engine_entry.h"

#include "bo1/game_fs.h"
#include "bo1/log.h"

namespace bo1 {

GameFileSystem& GlobalGameFs();   // jni_bridge.cpp

#ifndef BO1_ENGINE_LINKED

bool EngineLinked() { return false; }

EngineStartResult EngineStart(ANativeWindow* window, const EngineSettings& settings) {
    EngineStartResult r;
    if (!window) {
        r.code = ENGINE_NO_SURFACE;
        r.message = "No rendering surface.";
        return r;
    }
    if (GlobalGameFs().fileCount() == 0) {
        r.code = ENGINE_NO_GAME_DATA;
        r.message = "No game data folder has been selected.";
        return r;
    }
    BO1_LOGW("engine", "EngineStart: engine not linked (renderer=%d res=%d%% fps=%d)", settings.renderer, settings.resolutionPercent, settings.fpsLimit);
    r.code = ENGINE_NOT_LINKED;
    r.message =
        "The BO1 engine is not linked into this build yet, so the game cannot start.\n"
        "Done and tested on a host (not on this phone): 32-bit fastfile struct layout (Ptr32), the game-folder VFS, frame pacing, "
        "shader cache and touch/gamepad input.\n"
        "Still open: the DirectX 9 renderer backend (DXVK), the XAudio2 audio backend, the Win32 layer and the x86 assembly "
        "replacements. See docs/ANDROID_PORT_STATUS.md.";
    return r;
}

void EngineStop() {}
bool EngineRunning() { return false; }

#endif  // !BO1_ENGINE_LINKED

}  // namespace bo1
