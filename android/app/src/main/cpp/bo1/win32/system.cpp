// Time, memory, diagnostics and module queries.
#include "internal.h"

#include <string>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#include <map>
#include <mutex>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace {

uint64_t MonotonicNanos() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1000000000ull + static_cast<uint64_t>(t.tv_nsec);
}

constexpr uint64_t kFiletimeAtUnixEpoch = 116444736000000000ull;  // 1601-01-01 to 1970-01-01 in 100 ns

std::mutex g_regionLock;
std::map<char*, size_t> g_regions;  // VirtualAlloc reservations: base -> size

int Protection(DWORD protect) {
    if (protect == PAGE_NOACCESS)
        return PROT_NONE;
    if (protect == PAGE_READONLY)
        return PROT_READ;
    return PROT_READ | PROT_WRITE;
}

// The reservation containing [p, p+size), with g_regionLock held.
bool Inside(char* p, size_t size) {
    auto it = g_regions.upper_bound(p);
    if (it == g_regions.begin())
        return false;
    --it;
    return p + size <= it->first + it->second;
}

// "Key:  123 kB" from /proc/meminfo, in bytes.
uint64_t MemInfo(const char* key) {
    FILE* f = fopen("/proc/meminfo", "r");
    if (!f)
        return 0;
    char line[128];
    uint64_t value = 0;
    const size_t n = strlen(key);
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, key, n) == 0 && line[n] == ':') {
            value = strtoull(line + n + 1, nullptr, 10) * 1024;
            break;
        }
    }
    fclose(f);
    return value;
}

}  // namespace

namespace bo1::win32 {
void DebugLog(int priority, const char* message) {
#ifdef __ANDROID__
    const int level = priority >= 2 ? ANDROID_LOG_ERROR : priority == 1 ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    __android_log_write(level, "bo1engine", message);
#else
    fprintf(stderr, "[bo1engine %d] %s\n", priority, message);
#endif
}
}  // namespace bo1::win32

void Sleep(DWORD milliseconds) {
    if (milliseconds == 0) {
        sched_yield();
        return;
    }
    if (milliseconds == INFINITE) {
        for (;;)
            pause();
    }
    timespec t{static_cast<time_t>(milliseconds / 1000), static_cast<long>(milliseconds % 1000) * 1000000L};
    while (nanosleep(&t, &t) != 0 && errno == EINTR) {
    }
}

BOOL QueryPerformanceCounter(LARGE_INTEGER* count) {
    count->QuadPart = static_cast<LONGLONG>(MonotonicNanos() / 100);
    return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* frequency) {
    frequency->QuadPart = 10000000;
    return TRUE;
}

DWORD GetTickCount() { return static_cast<DWORD>(MonotonicNanos() / 1000000); }
DWORD timeGetTime() { return GetTickCount(); }

void GetSystemTimeAsFileTime(LPFILETIME out) {
    timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    const uint64_t v = kFiletimeAtUnixEpoch + static_cast<uint64_t>(t.tv_sec) * 10000000ull + t.tv_nsec / 100;
    out->dwLowDateTime = static_cast<DWORD>(v);
    out->dwHighDateTime = static_cast<DWORD>(v >> 32);
}

void GetLocalTime(LPSYSTEMTIME out) {
    timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    tm local{};
    localtime_r(&t.tv_sec, &local);
    out->wYear = static_cast<WORD>(local.tm_year + 1900);
    out->wMonth = static_cast<WORD>(local.tm_mon + 1);
    out->wDayOfWeek = static_cast<WORD>(local.tm_wday);
    out->wDay = static_cast<WORD>(local.tm_mday);
    out->wHour = static_cast<WORD>(local.tm_hour);
    out->wMinute = static_cast<WORD>(local.tm_min);
    out->wSecond = static_cast<WORD>(local.tm_sec);
    out->wMilliseconds = static_cast<WORD>(t.tv_nsec / 1000000);
}

LPVOID VirtualAlloc(LPVOID address, SIZE_T size, DWORD type, DWORD protect) {
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    if (size == 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    std::lock_guard<std::mutex> g(g_regionLock);
    if (!address) {
        if (!(type & (MEM_RESERVE | MEM_COMMIT))) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return nullptr;
        }
        size = (size + page - 1) / page * page;
        const int prot = (type & MEM_COMMIT) ? Protection(protect) : PROT_NONE;
        void* p = mmap(nullptr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return nullptr;
        }
        g_regions[static_cast<char*>(p)] = size;
        return p;
    }
    // Committing pages of an earlier reservation. Reserving at a caller-chosen address is not supported.
    char* begin = reinterpret_cast<char*>(reinterpret_cast<uintptr_t>(address) / page * page);
    const size_t length =
        (static_cast<char*>(address) + size - begin + page - 1) / page * page;
    if (!(type & MEM_COMMIT) || (type & MEM_RESERVE) || !Inside(begin, length) ||
        mprotect(begin, length, Protection(protect)) != 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    return begin;
}

BOOL VirtualFree(LPVOID address, SIZE_T size, DWORD type) {
    std::lock_guard<std::mutex> g(g_regionLock);
    char* p = static_cast<char*>(address);
    if (type == MEM_RELEASE) {
        auto it = g_regions.find(p);
        if (it == g_regions.end() || size != 0 || munmap(p, it->second) != 0) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        g_regions.erase(it);
        return TRUE;
    }
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    if (type != MEM_DECOMMIT || size == 0 || reinterpret_cast<uintptr_t>(p) % page != 0 || !Inside(p, size) ||
        madvise(p, size, MADV_DONTNEED) != 0 || mprotect(p, size, PROT_NONE) != 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return TRUE;
}

BOOL GlobalMemoryStatusEx(LPMEMORYSTATUSEX s) {
    const uint64_t total = MemInfo("MemTotal"), available = MemInfo("MemAvailable");
    if (!total) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    s->dwMemoryLoad = static_cast<DWORD>((total - available) * 100 / total);
    s->ullTotalPhys = total;
    s->ullAvailPhys = available;
    s->ullTotalPageFile = total + MemInfo("SwapTotal");
    s->ullAvailPageFile = available + MemInfo("SwapFree");
    // The address window the engine's 32-bit pointers can use.
    s->ullTotalVirtual = 0xFFFF0000ull;
    s->ullAvailVirtual = 0xC0000000ull;
    s->ullAvailExtendedVirtual = 0;
    return TRUE;
}

// The engine was built for 32-bit Windows and does 32-bit arithmetic on these: report at most 4 GiB - 1.
void GlobalMemoryStatus(LPMEMORYSTATUS s) {
    MEMORYSTATUSEX x{};
    x.dwLength = sizeof(x);
    memset(s, 0, sizeof(*s));
    s->dwLength = sizeof(*s);
    if (!GlobalMemoryStatusEx(&x))
        return;
    auto clamp = [](ULONGLONG v) { return static_cast<SIZE_T>(v > 0xFFFFFFFFull ? 0xFFFFFFFFull : v); };
    s->dwMemoryLoad = x.dwMemoryLoad;
    s->dwTotalPhys = clamp(x.ullTotalPhys);
    s->dwAvailPhys = clamp(x.ullAvailPhys);
    s->dwTotalPageFile = clamp(x.ullTotalPageFile);
    s->dwAvailPageFile = clamp(x.ullAvailPageFile);
    s->dwTotalVirtual = clamp(x.ullTotalVirtual);
    s->dwAvailVirtual = clamp(x.ullAvailVirtual);
}

void GetSystemInfo(LPSYSTEM_INFO info) {
    memset(info, 0, sizeof(*info));
    info->wProcessorArchitecture = 12;  // PROCESSOR_ARCHITECTURE_ARM64
    info->dwPageSize = static_cast<DWORD>(sysconf(_SC_PAGESIZE));
    info->dwAllocationGranularity = 0x10000;
    const long n = sysconf(_SC_NPROCESSORS_CONF);
    info->dwNumberOfProcessors = static_cast<DWORD>(n > 0 ? n : 1);
    info->dwActiveProcessorMask =
        info->dwNumberOfProcessors >= 64 ? ~static_cast<ULONG_PTR>(0)
                                         : (static_cast<ULONG_PTR>(1) << info->dwNumberOfProcessors) - 1;
}

void OutputDebugStringA(LPCSTR text) { bo1::win32::DebugLog(0, text ? text : ""); }

// There is no dialog at this level: the text goes to the log and the caller gets the answer that does not confirm
// anything (Cancel / No). For the engine's assert box that means "log and continue".
int MessageBoxA(HWND, LPCSTR text, LPCSTR caption, UINT type) {
    char line[2048];
    snprintf(line, sizeof(line), "MessageBox [%s] %s", caption ? caption : "", text ? text : "");
    bo1::win32::DebugLog(2, line);
    switch (type & 0xF) {
        case MB_OK: return IDOK;
        case MB_YESNO: return IDNO;
        default: return IDCANCEL;
    }
}

int MessageBoxW(HWND owner, const wchar_t* text, const wchar_t* caption, UINT type) {
    auto narrow = [](const wchar_t* w) {  // for the log only: non-ASCII becomes '?'
        std::string out;
        for (; w && *w; ++w) out += *w < 0x80 ? static_cast<char>(*w) : '?';
        return out;
    };
    return MessageBoxA(owner, narrow(text).c_str(), narrow(caption).c_str(), type);
}

HMODULE LoadLibraryA(LPCSTR) {
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
}

HMODULE GetModuleHandleA(LPCSTR name) {
    if (!name)  // "this executable": a unique non-null token, only ever compared or passed back
        return reinterpret_cast<HMODULE>(&g_regionLock);
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
}

void* GetProcAddress(HMODULE, LPCSTR) {
    SetLastError(ERROR_PROC_NOT_FOUND);
    return nullptr;
}
