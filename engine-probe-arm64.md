# Engine ARM64 probe (`clang -fsyntax-only`, first error per file)

- target: `aarch64-linux-android29`
- translation units probed: **1250**
- compile cleanly: **1162**
- stopped by an error: **88**

This is a syntax/semantic check only. Nothing is linked and nothing was run, so even the files that
compile cleanly are not evidence that the engine works on ARM64.

- total errors reported across all files: **242**

## Replaced for Android

The Windows file on the left is not compiled; the file on the right is compiled and counted instead.

| original | replacement | why |
|---|---|---|
| `src/universal/assertive.cpp` | `android/engine/assert_android.cpp` | message boxes, .map stack traces, clipboard |
| `src/win32/win_syscon.cpp` | `android/engine/console_android.cpp` | Windows console window; output goes to the app log |
| `src/win32/win_voice.cpp` | `android/engine/voice_android.cpp` | voice chat is not supported (no microphone) |
| `src/win32/win_wndproc.cpp` | `android/engine/window_android.cpp` | Windows window messages and keyboard hook |

## First error, by cause

| cause | files |
|---|---:|
| other | 39 |
| undeclared identifier | 18 |
| unknown type name (other) | 15 |
| MSVC-only syntax / attribute | 5 |
| missing header: windows.h / win32 SDK | 3 |
| missing header: other | 2 |
| pointer <-> int size mismatch (64-bit) | 2 |
| x86 inline assembly / MSVC __asm | 2 |
| static_assert on struct size (32-bit layout) | 1 |
| missing header: DirectX 9 / XAudio2 / XInput / DXSDK | 1 |

## Most common missing headers

| header | files |
|---|---:|
| `minwindef.h` | 1 |
| `psapi.h` | 1 |
| `dxerr.h` | 1 |
| `tlhelp32.h` | 1 |
| `ShlObj.h` | 1 |
| `Psapi.h` | 1 |

## Most common error messages (identifiers masked)

| message | count |
|---|---:|
| `unknown type name '_'` | 60 |
| `no matching function for call to '_'` | 51 |
| `use of undeclared identifier '_'` | 47 |
| `use of undeclared identifier '_'; did you mean '_'?` | 14 |
| `no viable overloaded '_'` | 12 |
| `'_' file not found` | 7 |
| `no member named '_' in '_'` | 7 |
| `unsupported architecture '_' for MS-style inline assembly` | 4 |
| `unknown type name '_'; did you mean '_'?` | 3 |
| `cannot initialize a parameter of type '_' (aka '_') with an rvalue of type '_'` | 3 |
| `reference to overloaded function could not be resolved; did you mean to call it?` | 3 |
| `cannot initialize a parameter of type '_' (aka '_') with an rvalue of type '_' (aka '_')` | 2 |
| `no viable conversion from '_' to '_' (aka '_')` | 2 |
| `'_' attribute cannot be applied to types` | 2 |
| `incompatible pointer types assigning to '_' from '_'` | 2 |
| `cannot initialize return object of type '_' with an rvalue of type '_'` | 2 |
| `reinterpret_cast from '_' to '_' is not allowed` | 2 |
| `call to undeclared function '_'; ISO C99 and later do not support implicit function declarations [-Wimplicit-f` | 2 |
| `"unexpected configuration - check your compiler defines"` | 2 |
| `address of overloaded function '_' does not match required type '_'` | 2 |

## Most common missing identifiers / types (errors, files)

| identifier | errors | files |
|---|---:|---:|
| `unknown _iobuf` | 20 | 9 |
| `use LF_FACESIZE` | 6 | 3 |
| `unknown GLYPHMETRICSFLOAT` | 6 | 3 |
| `unknown ADPCMCOEFSET` | 6 | 6 |
| `unknown XAUDIO2_WINDOWS_PROCESSOR_SPECIFIER` | 6 | 6 |
| `unknown _TOKEN_PRIVILEGES` | 5 | 1 |
| `use GetCommandLineA` | 4 | 3 |
| `unknown TEXTMETRICA` | 3 | 3 |
| `unknown TEXTMETRICW` | 3 | 3 |
| `unknown STDAPI` | 3 | 3 |
| `unknown IStream` | 3 | 3 |
| `use _m_empty` | 3 | 1 |
| `use DestroyWindow` | 3 | 2 |
| `no SetFrequency` | 3 | 1 |
| `unknown _MEMORY_BASIC_INFORMATION` | 3 | 1 |
| `use SetEnvironmentVariableA` | 3 | 1 |
| `use sscanf_s` | 2 | 1 |
| `use strtok_s` | 2 | 1 |
| `use GetSystemTime` | 2 | 2 |
| `unknown tagMONITORINFO` | 2 | 1 |
| `use MonitorFromWindow` | 2 | 1 |
| `use WideCharToMultiByte` | 2 | 1 |
| `use _errno` | 2 | 1 |
| `use GetActiveWindow` | 2 | 1 |
| `use SystemParametersInfoA` | 2 | 1 |
| `no fd_count` | 2 | 1 |
| `no fd_array` | 2 | 1 |
| `use _putenv` | 1 | 1 |
| `use _setjmp` | 1 | 1 |
| `use THREAD_SUSPEND_RESUME` | 1 | 1 |
| `use THREAD_GET_CONTEXT` | 1 | 1 |
| `unknown CONTEXT` | 1 | 1 |
| `use CONTEXT_CONTROL` | 1 | 1 |
| `unknown PDWORD64` | 1 | 1 |
| `use localtime_s` | 1 | 1 |
| `use SystemTimeToFileTime` | 1 | 1 |
| `use CompareFileTime` | 1 | 1 |
| `use RemoveDirectoryA` | 1 | 1 |
| `use GetFullPathNameA` | 1 | 1 |
| `use CreateWindowExA` | 1 | 1 |
| `use _CoreCrtNonSecureSearchSortCompareFunction` | 1 | 1 |
| `call mp_read_unsigned_bin` | 1 | 1 |
| `call mp_prime_is_prime` | 1 | 1 |
| `use ShellExecuteA` | 1 | 1 |
| `use _iobuf` | 1 | 1 |
| `use _ui64toa` | 1 | 1 |
| `use _strtoui64` | 1 | 1 |
| `use CoUninitialize` | 1 | 1 |
| `use CoInitializeEx` | 1 | 1 |
| `use GlobalDefaultDevice` | 1 | 1 |
| `use CLSIDFromString` | 1 | 1 |
| `use lzo_init` | 1 | 1 |
| `unknown _LARGE_INTEGER` | 1 | 1 |
| `use IsDebuggerPresent` | 1 | 1 |
| `use SetUnhandledExceptionFilter` | 1 | 1 |
| `use OpenThreadToken` | 1 | 1 |
| `use OpenProcessToken` | 1 | 1 |
| `use ShowWindow` | 1 | 1 |

## By folder (compiles / stopped)

| folder | ok | stopped |
|---|---:|---:|
| DemonWare | 9 | 0 |
| android | 4 | 0 |
| src/CubeMapGenLib | 4 | 0 |
| src/DW | 14 | 0 |
| src/DynEntity | 6 | 0 |
| src/EffectsCore | 19 | 1 |
| src/aim_assist | 2 | 0 |
| src/bgame | 26 | 0 |
| src/binklib | 1 | 1 |
| src/cgame | 44 | 1 |
| src/cgame_mp | 21 | 1 |
| src/client | 15 | 1 |
| src/client_mp | 12 | 1 |
| src/clientscript | 11 | 6 |
| src/common | 1 | 0 |
| src/database | 8 | 1 |
| src/ddl | 5 | 0 |
| src/demo | 7 | 0 |
| src/devgui | 3 | 0 |
| src/flame | 8 | 2 |
| src/game | 54 | 1 |
| src/game_mp | 16 | 1 |
| src/game_sp | 26 | 5 |
| src/gfx_d3d | 111 | 19 |
| src/glass | 4 | 2 |
| src/groupvoice | 40 | 1 |
| src/ik | 4 | 1 |
| src/jpeg | 45 | 1 |
| src/libs | 417 | 1 |
| src/live | 28 | 3 |
| src/minilzo | 0 | 1 |
| src/mjpeg | 3 | 0 |
| src/monkey | 2 | 0 |
| src/physics | 28 | 2 |
| src/qcommon | 35 | 6 |
| src/ragdoll | 5 | 0 |
| src/server | 4 | 0 |
| src/server_mp | 8 | 2 |
| src/sound | 15 | 3 |
| src/stringed | 4 | 0 |
| src/tracy | 1 | 0 |
| src/turret | 1 | 0 |
| src/ui | 18 | 2 |
| src/ui_mp | 4 | 0 |
| src/universal | 32 | 7 |
| src/vehicle | 4 | 0 |
| src/vpx | 1 | 0 |
| src/win32 | 8 | 9 |
| src/xanim | 7 | 4 |
| src/zlib | 11 | 0 |
| tl | 6 | 2 |

