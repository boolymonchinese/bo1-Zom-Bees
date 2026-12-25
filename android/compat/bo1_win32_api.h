// The Win32 subset the engine calls, implemented on POSIX/bionic in android/app/src/main/cpp/bo1/win32/.
//
// Rules for this file: a function declared here either does what the Windows one does, or returns failure with
// GetLastError() set. Nothing silently pretends to succeed. Behaviour that differs from Windows is noted beside
// the declaration.
#pragma once
#include <stdint.h>
#include <stddef.h>

#include <pthread.h>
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
struct HFONT__ { int unused; };

typedef int64_t LONG64;
typedef uint64_t ULONG64;
typedef uint64_t DWORD64;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef double DOUBLE;
typedef ULONG_PTR DWORD_PTR;
typedef DWORD ACCESS_MASK;
typedef LONG_PTR LPARAM;
typedef UINT_PTR WPARAM;
typedef LONG_PTR LRESULT;
typedef const void *LPCVOID;
typedef LONG *PLONG;
typedef char TCHAR;
typedef const char *LPCTSTR;
typedef GUID *LPGUID;
#define _GUID GUID  // the MSVC struct tag; DXVK names it GUID
typedef SECURITY_ATTRIBUTES *LPSECURITY_ATTRIBUTES;

typedef RECT tagRECT;
typedef POINT tagPOINT;

typedef struct _SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME,
    *LPSYSTEMTIME;
typedef struct _FILETIME { DWORD dwLowDateTime, dwHighDateTime; } FILETIME, *LPFILETIME;

typedef struct _OVERLAPPED {
    ULONG_PTR Internal;
    ULONG_PTR InternalHigh;
    union {
        struct {
            DWORD Offset;
            DWORD OffsetHigh;
        };
        void *Pointer;
    };
    HANDLE hEvent;
} OVERLAPPED, *LPOVERLAPPED;

typedef void (*LPOVERLAPPED_COMPLETION_ROUTINE)(DWORD error, DWORD bytes, LPOVERLAPPED overlapped);
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID parameter);
typedef LPTHREAD_START_ROUTINE PTHREAD_START_ROUTINE;

// Crash-handler types. Only the two top-level pointers exist: code that reads x86 CONTEXT registers must not compile.
struct _EXCEPTION_RECORD;
struct _CONTEXT;
typedef struct _EXCEPTION_POINTERS {
    struct _EXCEPTION_RECORD *ExceptionRecord;
    struct _CONTEXT *ContextRecord;
} EXCEPTION_POINTERS, *PEXCEPTION_POINTERS;

typedef struct _RTL_CRITICAL_SECTION {
    pthread_mutex_t mutex;  // recursive
    LONG LockCount;         // -1 when free, as on Windows XP (informational)
    LONG RecursionCount;
    HANDLE OwningThread;    // thread id
} CRITICAL_SECTION, *LPCRITICAL_SECTION, *PCRITICAL_SECTION;

typedef struct _RTL_SRWLOCK { pthread_rwlock_t lock; } SRWLOCK, *PSRWLOCK;
#define SRWLOCK_INIT { PTHREAD_RWLOCK_INITIALIZER }

typedef struct _MEMORYSTATUS {
    DWORD dwLength;
    DWORD dwMemoryLoad;
    SIZE_T dwTotalPhys, dwAvailPhys, dwTotalPageFile, dwAvailPageFile, dwTotalVirtual, dwAvailVirtual;
} MEMORYSTATUS, *LPMEMORYSTATUS;

typedef struct _MEMORYSTATUSEX {
    DWORD dwLength;
    DWORD dwMemoryLoad;
    ULONGLONG ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual,
        ullAvailExtendedVirtual;
} MEMORYSTATUSEX, *LPMEMORYSTATUSEX;

typedef struct _SYSTEM_INFO {
    union {
        DWORD dwOemId;
        struct {
            WORD wProcessorArchitecture;
            WORD wReserved;
        };
    };
    DWORD dwPageSize;
    LPVOID lpMinimumApplicationAddress;
    LPVOID lpMaximumApplicationAddress;
    ULONG_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD wProcessorLevel;
    WORD wProcessorRevision;
} SYSTEM_INFO, *LPSYSTEM_INFO;

typedef struct _WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    char cFileName[260];
    char cAlternateFileName[14];
} WIN32_FIND_DATAA, *LPWIN32_FIND_DATAA, WIN32_FIND_DATA;

// ---- constants ----
#define ERROR_SUCCESS 0L
#define ERROR_FILE_NOT_FOUND 2L
#define ERROR_PATH_NOT_FOUND 3L
#define ERROR_ACCESS_DENIED 5L
#define ERROR_INVALID_HANDLE 6L
#define ERROR_NOT_ENOUGH_MEMORY 8L
#define ERROR_NO_MORE_FILES 18L
#define ERROR_HANDLE_EOF 38L
#define ERROR_NOT_SUPPORTED 50L
#define ERROR_INVALID_PARAMETER 87L
#define ERROR_ALREADY_EXISTS 183L
#define ERROR_MOD_NOT_FOUND 126L
#define ERROR_PROC_NOT_FOUND 127L
#define ERROR_IO_PENDING 997L

#define WAIT_IO_COMPLETION 0x000000C0L
#define STILL_ACTIVE 259L
#define CREATE_SUSPENDED 0x00000004

#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15

#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_FLAG_OVERLAPPED 0x40000000u
#define FILE_FLAG_NO_BUFFERING 0x20000000u
#define INVALID_FILE_SIZE ((DWORD)0xFFFFFFFF)
#define INVALID_SET_FILE_POINTER ((DWORD)-1)
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2

#define MEM_COMMIT 0x00001000
#define MEM_RESERVE 0x00002000
#define MEM_DECOMMIT 0x00004000
#define MEM_RELEASE 0x00008000
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04

#define MB_OK 0x0
#define MB_OKCANCEL 0x1
#define MB_YESNOCANCEL 0x3
#define MB_YESNO 0x4
#define MB_ICONERROR 0x10
#define IDOK 1
#define IDCANCEL 2
#define IDYES 6
#define IDNO 7

// ---- errors ----
DWORD GetLastError();
void SetLastError(DWORD code);

// ---- handles, synchronisation ----
BOOL CloseHandle(HANDLE handle);
HANDLE CreateEventA(LPSECURITY_ATTRIBUTES, BOOL manualReset, BOOL initialState, LPCSTR name);
BOOL SetEvent(HANDLE event);
BOOL ResetEvent(HANDLE event);
BOOL PulseEvent(HANDLE event);
HANDLE CreateMutexA(LPSECURITY_ATTRIBUTES, BOOL initialOwner, LPCSTR name);  // names are not shared across processes
BOOL ReleaseMutex(HANDLE mutex);
HANDLE CreateSemaphoreA(LPSECURITY_ATTRIBUTES, LONG initial, LONG maximum, LPCSTR name);
BOOL ReleaseSemaphore(HANDLE semaphore, LONG count, PLONG previous);
DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds);
#define CreateEvent CreateEventA

void InitializeCriticalSection(LPCRITICAL_SECTION cs);
void DeleteCriticalSection(LPCRITICAL_SECTION cs);
void EnterCriticalSection(LPCRITICAL_SECTION cs);
BOOL TryEnterCriticalSection(LPCRITICAL_SECTION cs);
void LeaveCriticalSection(LPCRITICAL_SECTION cs);
void AcquireSRWLockExclusive(PSRWLOCK lock);
void ReleaseSRWLockExclusive(PSRWLOCK lock);
void AcquireSRWLockShared(PSRWLOCK lock);
void ReleaseSRWLockShared(PSRWLOCK lock);
BOOL TryAcquireSRWLockExclusive(PSRWLOCK lock);

// ---- threads ----
// SuspendThread only works on a thread that has not started running (CREATE_SUSPENDED); POSIX cannot freeze a
// running thread, so it then fails with ERROR_NOT_SUPPORTED. TerminateThread always fails the same way.
HANDLE CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                    DWORD flags, DWORD *threadId);
DWORD ResumeThread(HANDLE thread);
DWORD SuspendThread(HANDLE thread);
BOOL TerminateThread(HANDLE thread, DWORD exitCode);
BOOL GetExitCodeThread(HANDLE thread, DWORD *exitCode);
BOOL SetThreadPriority(HANDLE thread, int priority);
DWORD_PTR SetThreadAffinityMask(HANDLE thread, DWORD_PTR mask);
DWORD SetThreadIdealProcessor(HANDLE thread, DWORD processor);  // a hint on Windows; recorded, not applied
#define DUPLICATE_SAME_ACCESS 2
// Only the GetCurrentThread() pseudo handle can be duplicated (that is all the engine does).
BOOL DuplicateHandle(HANDLE sourceProcess, HANDLE source, HANDLE targetProcess, HANDLE *target, DWORD access,
                     BOOL inherit, DWORD options);
BOOL GetProcessAffinityMask(HANDLE process, DWORD_PTR *processMask, DWORD_PTR *systemMask);
inline BOOL GetProcessAffinityMask(HANDLE process, DWORD *processMask, DWORD *systemMask)
{
    DWORD_PTR p = 0, s = 0;  // the engine keeps 32-bit masks
    const BOOL ok = GetProcessAffinityMask(process, &p, &s);
    *processMask = (DWORD)p;
    *systemMask = (DWORD)s;
    return ok;
}
DWORD GetCurrentProcessorNumber();
// Android does not let an app change its priority class: Get reports normal, Set fails.
#define NORMAL_PRIORITY_CLASS 0x20
#define HIGH_PRIORITY_CLASS 0x80
#define ABOVE_NORMAL_PRIORITY_CLASS 0x8000
inline DWORD GetPriorityClass(HANDLE) { return NORMAL_PRIORITY_CLASS; }
inline BOOL SetPriorityClass(HANDLE, DWORD) { return 0; }
void bo1_SetThreadName(DWORD threadId, const char *name);  // kernel limit: 15 characters
inline HANDLE GetCurrentThread() { return (HANDLE)(LONG_PTR)-2; }
inline HANDLE GetCurrentProcess() { return (HANDLE)(LONG_PTR)-1; }
inline DWORD GetCurrentThreadId()
{
    static thread_local DWORD id = (DWORD)syscall(SYS_gettid);
    return id;
}
inline DWORD GetCurrentProcessId() { return (DWORD)getpid(); }
inline BOOL SwitchToThread() { return sched_yield() == 0; }
[[noreturn]] void ExitProcess(UINT code);

// MSVC code reads the current thread id straight from the x86 TEB: __readfsdword(0x24).
#if !defined(__x86_64__) && !defined(__i386__)  // on x86 clang provides it as a builtin
inline uint32_t __readfsdword(uint32_t offset)
{
    // 0x24 = TEB.ClientId.UniqueThread. No other TEB offset is supported; fail loudly instead of returning garbage.
    if (offset != 0x24)
        __builtin_trap();
    return GetCurrentThreadId();
}
#endif

// ---- time ----
void Sleep(DWORD milliseconds);
DWORD SleepEx(DWORD milliseconds, BOOL alertable);  // alertable: runs ReadFileEx completion routines
BOOL QueryPerformanceCounter(LARGE_INTEGER *count);  // 10 MHz, monotonic
BOOL QueryPerformanceFrequency(LARGE_INTEGER *frequency);
DWORD GetTickCount();
DWORD timeGetTime();
void GetSystemTimeAsFileTime(LPFILETIME time);
void GetLocalTime(LPSYSTEMTIME time);

// ---- files ----
// Paths are Windows paths: '\' separators, case-insensitive. See bo1/win32/paths.h for how they are resolved.
HANDLE CreateFileA(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES, DWORD disposition, DWORD flags,
                   HANDLE templateFile);
BOOL ReadFile(HANDLE file, void *buffer, DWORD count, DWORD *read, LPOVERLAPPED overlapped);
BOOL ReadFileEx(HANDLE file, void *buffer, DWORD count, LPOVERLAPPED overlapped,
                LPOVERLAPPED_COMPLETION_ROUTINE completion);
BOOL WriteFile(HANDLE file, const void *buffer, DWORD count, DWORD *written, LPOVERLAPPED overlapped);
BOOL GetOverlappedResult(HANDLE file, LPOVERLAPPED overlapped, DWORD *transferred, BOOL wait);
DWORD SetFilePointer(HANDLE file, LONG distance, PLONG distanceHigh, DWORD method);
DWORD GetFileSize(HANDLE file, DWORD *sizeHigh);
DWORD GetFileAttributesA(LPCSTR path);
BOOL CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES);
BOOL DeleteFileA(LPCSTR path);
HANDLE FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data);
BOOL FindNextFileA(HANDLE find, LPWIN32_FIND_DATAA data);
BOOL FindClose(HANDLE find);
DWORD GetCurrentDirectoryA(DWORD size, char *buffer);
DWORD GetModuleFileNameA(HMODULE module, char *buffer, DWORD size);
#define CreateFile CreateFileA
#define DeleteFile DeleteFileA
#define FindFirstFile FindFirstFileA
#define FindNextFile FindNextFileA

// ---- memory ----
LPVOID VirtualAlloc(LPVOID address, SIZE_T size, DWORD type, DWORD protect);  // address must be NULL to reserve
BOOL VirtualFree(LPVOID address, SIZE_T size, DWORD type);
void GlobalMemoryStatus(LPMEMORYSTATUS status);
BOOL GlobalMemoryStatusEx(LPMEMORYSTATUSEX status);
void GetSystemInfo(LPSYSTEM_INFO info);

// ---- the app surface as the one window (bo1/win32/window.cpp) ----
void bo1_SetSurfaceSize(int width, int height);
void bo1_SetForegroundWindow(HWND window);  // null when the activity loses focus
BOOL GetCursorPos(POINT *point);
BOOL SetCursorPos(int x, int y);
int ShowCursor(BOOL show);
BOOL ClientToScreen(HWND window, POINT *point);
BOOL ScreenToClient(HWND window, POINT *point);
BOOL GetWindowRect(HWND window, RECT *rect);
HWND GetForegroundWindow();
BOOL PostMessageA(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
#define PostMessage PostMessageA

// ---- diagnostics, modules ----
int MessageBoxW(HWND owner, const wchar_t *text, const wchar_t *caption, UINT type);  // logged, like MessageBoxA
// There is no desktop cursor image to choose.
typedef HICON__ *HCURSOR;
#define IDC_ARROW ((LPCSTR)32512)
#define IDC_WAIT ((LPCSTR)32514)
inline HCURSOR LoadCursorA(HINSTANCE, LPCSTR) { return nullptr; }
inline HCURSOR SetCursor(HCURSOR) { return nullptr; }
#define LoadCursor LoadCursorA
void OutputDebugStringA(LPCSTR text);
int MessageBoxA(HWND owner, LPCSTR text, LPCSTR caption, UINT type);  // logged; answers the cancel/no button
// There are no Windows DLLs: these always fail (ERROR_MOD_NOT_FOUND / ERROR_PROC_NOT_FOUND), which the engine's
// optional-API probes (dbghelp, user32 DPI calls, ddraw) already handle.
HMODULE LoadLibraryA(LPCSTR name);
HMODULE GetModuleHandleA(LPCSTR name);
void *GetProcAddress(HMODULE module, LPCSTR name);
inline BOOL FreeLibrary(HMODULE) { return 0; }
#define OutputDebugString OutputDebugStringA
#define MessageBox MessageBoxA

// ---- min/max (windows.h macros on MSVC; functions here so that std::min still works) ----
#ifdef __cplusplus
template <class A, class B>
constexpr auto min(A a, B b) { return b < a ? b : a; }  // `auto` returns by value (decltype would give A&)
template <class A, class B>
constexpr auto max(A a, B b) { return a < b ? b : a; }
#endif

// The engine passes the Windows FIONBIO literal to ioctlsocket; the name must give the same value.
#include <sys/ioctl.h>
#undef FIONBIO
#define FIONBIO 0x8004667EULL
