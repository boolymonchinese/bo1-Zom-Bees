// Win32 API subset implemented on top of POSIX/bionic for the Android build. See docs/ANDROID_PORT_STATUS.md.
// Grows as the engine probe reveals what is needed; nothing here is a stub that silently returns success.
#pragma once
#include <stdint.h>

#include <sched.h>
#include <sys/syscall.h>
#include <unistd.h>

// ---- opaque handle structs the decompiled code spells out (HWND__ * etc.) ----
struct HWND__ { int unused; };
struct HDC__ { int unused; };
struct HMONITOR__ { int unused; };
struct HINSTANCE__ { int unused; };
struct HMENU__ { int unused; };
struct HICON__ { int unused; };
struct HBITMAP__ { int unused; };
struct HGLRC__ { int unused; };
typedef int64_t LONG64;
typedef uint64_t ULONG64;
typedef uint64_t DWORD64;
typedef uint16_t WORD;
typedef uint8_t BYTE;

struct tagRECT { LONG left, top, right, bottom; };
struct tagPOINT { LONG x, y; };
struct _SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
typedef struct _SYSTEMTIME SYSTEMTIME;

// ---- thread identity ----
// MSVC code reads the current thread id straight from the x86 TEB: __readfsdword(0x24).
inline DWORD GetCurrentThreadId() { return (DWORD)syscall(SYS_gettid); }
#if !defined(__x86_64__) && !defined(__i386__) // on x86 clang provides it as a builtin
inline uint32_t __readfsdword(uint32_t offset)
{
    // 0x24 = TEB.ClientId.UniqueThread. No other TEB offset is supported; fail loudly instead of returning garbage.
    if (offset != 0x24)
        __builtin_trap();
    return (uint32_t)syscall(SYS_gettid);
}
#endif
inline BOOL SwitchToThread() { return sched_yield() == 0; }
