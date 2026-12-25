# Android port: status

**The game is not playable.** The APK is a launcher and test tool. The BO1 engine is not linked into it.

Evidence below is from commit `d78d7c2`,
[CI run 51734986552](https://github.com/boolymonchinese/bo1-Zom-Bees/actions/runs/51734986552).
Newer results are on the `ci-reports` branch.

Target: POCO X7 Pro (Dimensity 8400 Ultra, Mali-G720), arm64-v8a, Android 10 or newer.

## Implemented and verified

Verified means automated tests or checks passed on GitHub's x86_64 and ARM64 Linux machines. **Not** on a phone,
and not with real game files.

| Part | Check |
|---|---|
| 4-byte pointers and handles (`Ptr32`, `Handle32`) | 6972 checks |
| Game folder file system, frame pacer, shader cache, touch and gamepad logic | 130 checks |
| Windows replacement layer (threads, sync, files, CRT), partial | 193 checks |
| Fastfile header and asset table reader, on synthetic data | 79 checks |
| Game folder validator, control layout (Java) | 17 + 31 checks |
| Struct sizes reachable from fastfiles, compiled for arm64 | 288 of 288 match the 32-bit sizes (sizes only, not member offsets; templates not covered) |
| APK build | AArch64, 16 KiB page aligned, native methods exported |

The frame pacer and shader cache are tested parts that nothing uses yet, because there is no renderer.

## Compiled but not device-tested

- Launcher, folder picker (no permissions requested) and folder validation
- Graphics and audio settings screen (values are saved; nothing consumes them yet)
- Touch control test screen with movable buttons, and controller input display
- Diagnostics: GPU/Vulkan report, game file check, 64-bit memory check, log with copy and share
- DXVK `d3d9` library for arm64 (builds in CI, not in the APK, never run)

## Not implemented

- Linking or loading the engine
- Renderer integration: DXVK plus an Android window surface, or anything equivalent
- Texture fallback if the phone has no BC (DXT) support. The GPU check reports whether it does.
- Audio: XAudio2 has a header only; DirectSound reports "no driver"
- Touch controls on the game screen, controller rebinding, feeding input to the engine
- Videos (Bink has no library here)
- Voice chat, vibration, Steam and online features
- Windows-style text mode for `fopen` (files are read byte for byte)

## Blocked or unresolved

### 1. 112 of 1250 source files do not compile for Android (690 errors)

This is a syntax check only. The 1138 files that pass have not been linked or run.

| Folder | Files failing |
|---|---:|
| `src/gfx_d3d` (renderer) | 24 |
| `src/win32` (Windows platform code) | 13 |
| `src/universal` | 10 |
| `src/qcommon` | 8 |
| `src/clientscript` | 6 |
| `src/game_sp` | 5 |
| `src/live`, `src/ui`, `src/xanim` | 4 each |
| all others | 34 |

Six engine files still contain x86 assembly: `universal/com_math.cpp`, `qcommon/msg.cpp`, `qcommon/common.h`,
`gfx_d3d/r_material_load_obj.cpp`, `win32/win_configure.cpp`, `win32/win_shared.cpp`.

Linking has not been attempted and will expose functions that are declared but have no Android version.

### 2. Where the engine can live in memory: unknown on this phone

The engine stores pointers in 4 bytes. The current design needs its library, heap and thread stacks below 4 GiB.
Whether Android on this phone allows that is what **Diagnostics > Check 64-bit memory** answers
(the `LOW MEMORY RESULT` line). No result has been received yet. If it fails, pointers must instead be offsets
from a base address, which means more source changes.

### 3. Third-party Windows libraries

The PC build links `d3dx9`, `binkw32`, `steam_api`, `nvapi`, `dsound`, `xapobase` and `dxerr`. None of these
binaries can be used on Android. Each use must be replaced or removed. For D3DX9 that includes shader compile and
shader reflection calls.

### 4. Problems already present in the decompiled source

- Fixed 32-bit addresses remain where the decompiler did not recover a symbol, mostly in `src/live`.
- Some pointer comparisons against large negative constants are decompiler artifacts. They were left unchanged.

These can only be fixed by working out what each one meant.

## Next steps, in order

1. Fix the remaining compile errors, replacing `src/win32` with Android code rather than patching it.
2. Link the engine library and resolve missing symbols.
3. Load real fastfiles on the phone.
4. Bring up DXVK on an Android surface.
5. Audio, then input.

## Legal

Unofficial. The engine source is an inherited decompilation of a commercial game. This port adds no game files and
does not bypass ownership checks or DRM. You need your own copy of the PC game.
