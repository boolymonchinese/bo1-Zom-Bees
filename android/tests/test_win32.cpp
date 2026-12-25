// Host tests for the Win32 / MSVC CRT layer (android/compat + bo1/win32). Each test states a behaviour of the
// Windows function that the engine depends on.
#include <wchar.h>
#include <fcntl.h>
#include <windows.h>
#include <bo1_crt.h>
#include <XInput.h>
#include <dsound.h>

#include <bo1/win32/paths.h>
#include <bo1_interlocked.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>
#include <vector>

#include "test.h"

namespace {

std::string g_dir;  // scratch directory for the file tests

void Put(const std::string& path, const std::string& content) {
    FILE* f = fopen(path.c_str(), "wb");
    CHECK(f != nullptr);
    if (f) {
        fwrite(content.data(), 1, content.size(), f);
        fclose(f);
    }
}

std::string Slurp(FILE* f) {
    std::string s;
    int c;
    while (f && (c = fgetc(f)) != EOF)
        s.push_back(static_cast<char>(c));
    return s;
}

// ---------------------------------------------------------------------------------------------------- CRT
void test_snprintf_truncation() {
    char b[8];
    memset(b, 'x', sizeof(b));
    CHECK_EQ(_snprintf(b, sizeof(b), "%s", "abc"), 3);
    CHECK(strcmp(b, "abc") == 0);
    memset(b, 'x', sizeof(b));
    CHECK_EQ(_snprintf(b, 4, "%s", "abcd"), 4);  // exactly full: no terminator
    CHECK(memcmp(b, "abcdx", 5) == 0);
    memset(b, 'x', sizeof(b));
    CHECK_EQ(_snprintf(b, 4, "%d", 1234567), -1);  // overflow: count characters, -1
    CHECK(memcmp(b, "1234x", 5) == 0);
    CHECK_EQ(_snprintf(nullptr, 0, "%d", 1234567), 7);
}

void test_safe_strings() {
    char b[8];
    CHECK_EQ(strcpy_s(b, "abc"), 0);
    CHECK_EQ(strcat_s(b, "def"), 0);
    CHECK(strcmp(b, "abcdef") == 0);
    CHECK_EQ(strncpy_s(b, "0123456789", _TRUNCATE), 80);
    CHECK(strcmp(b, "0123456") == 0);
    CHECK_EQ(strncpy_s(b, "hello world", 5), 0);
    CHECK(strcmp(b, "hello") == 0);
    CHECK_EQ(sprintf_s(b, "%d", 42), 2);
    CHECK_EQ(sprintf_s(b, sizeof(b), "%d%d", 4, 2), 2);
    CHECK_EQ(_snprintf_s(b, sizeof(b), _TRUNCATE, "%s", "0123456789"), -1);
    CHECK(strcmp(b, "0123456") == 0);
}

void test_names_and_numbers() {
    CHECK_EQ(_stricmp("Zombie_Theater", "zombie_theater"), 0);
    CHECK(_stricmp("abc", "ABD") < 0);
    CHECK_EQ(_strnicmp("MapName", "mapNAMES", 7), 0);
    CHECK(_strnicmp("ab", "abc", 3) < 0);
    char b[70];
    CHECK(strcmp(_itoa(-42, b, 10), "-42") == 0);
    CHECK(strcmp(_itoa(-1, b, 16), "ffffffff") == 0);
    CHECK(strcmp(_itoa(5, b, 2), "101") == 0);
    CHECK(strcmp(_itoa(INT32_MIN, b, 10), "-2147483648") == 0);
    CHECK(strcmp(_i64toa(INT64_MIN, b, 10), "-9223372036854775808") == 0);
    char s[] = "MiXeD";
    CHECK(strcmp(_strlwr(s), "mixed") == 0);
    CHECK(strcmp(_strupr(s), "MIXED") == 0);
    void* p = _aligned_malloc(100, 64);
    CHECK(p != nullptr && reinterpret_cast<uintptr_t>(p) % 64 == 0);
    _aligned_free(p);
    CHECK_EQ(_byteswap_ulong(0x11223344u), 0x44332211u);
}

void test_min_max_by_value() {
    int a = 3, b = 9;
    CHECK_EQ(min(a, b), 3);
    CHECK_EQ(max(a, b), 9);
    CHECK_EQ(max(1.5f, 2), 2.0f);
    const int& keep = max(a, b);  // must bind to a temporary value, not to a dead parameter
    CHECK_EQ(keep, 9);
}

// ---------------------------------------------------------------------------------------- synchronisation
void test_events() {
    HANDLE manual = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    HANDLE autoReset = CreateEventA(nullptr, FALSE, TRUE, nullptr);
    CHECK_EQ(WaitForSingleObject(manual, 0), WAIT_TIMEOUT);
    CHECK_EQ(WaitForSingleObject(autoReset, 0), WAIT_OBJECT_0);
    CHECK_EQ(WaitForSingleObject(autoReset, 0), WAIT_TIMEOUT);  // consumed
    CHECK(SetEvent(manual));
    CHECK_EQ(WaitForSingleObject(manual, 0), WAIT_OBJECT_0);
    CHECK_EQ(WaitForSingleObject(manual, 0), WAIT_OBJECT_0);  // stays set
    CHECK(ResetEvent(manual));
    const DWORD start = GetTickCount();
    CHECK_EQ(WaitForSingleObject(manual, 30), WAIT_TIMEOUT);
    CHECK(GetTickCount() - start >= 29);
    CHECK(PulseEvent(manual));  // nobody waiting: nothing remains signalled
    CHECK_EQ(WaitForSingleObject(manual, 0), WAIT_TIMEOUT);
    CHECK(CloseHandle(manual));
    CHECK(!CloseHandle(manual));
    CHECK_EQ(GetLastError(), static_cast<DWORD>(ERROR_INVALID_HANDLE));
    CHECK(!SetEvent(manual));
    CHECK_EQ(WaitForSingleObject(manual, 0), WAIT_FAILED);
    CloseHandle(autoReset);
}

struct PingPong {
    HANDLE ping, pong;
    int rounds = 0;
};

DWORD Ponger(LPVOID p) {
    PingPong* s = static_cast<PingPong*>(p);
    for (int i = 0; i < 2000; ++i) {
        if (WaitForSingleObject(s->ping, 5000) != WAIT_OBJECT_0)
            return 1;
        ++s->rounds;
        SetEvent(s->pong);
    }
    return 7;
}

void test_threads_handshake() {
    PingPong s{CreateEventA(nullptr, FALSE, FALSE, nullptr), CreateEventA(nullptr, FALSE, FALSE, nullptr)};
    DWORD tid = 0;
    HANDLE t = CreateThread(nullptr, 0, Ponger, &s, 0, &tid);
    CHECK(t != nullptr);
    CHECK(tid != 0 && tid != GetCurrentThreadId());
    bool ok = true;
    for (int i = 0; i < 2000 && ok; ++i) {
        SetEvent(s.ping);
        ok = WaitForSingleObject(s.pong, 5000) == WAIT_OBJECT_0;
    }
    CHECK(ok);
    CHECK_EQ(WaitForSingleObject(t, 5000), WAIT_OBJECT_0);
    DWORD code = 0;
    CHECK(GetExitCodeThread(t, &code));
    CHECK_EQ(code, 7u);
    CHECK_EQ(s.rounds, 2000);
    CloseHandle(t);
    CloseHandle(s.ping);
    CloseHandle(s.pong);
}

struct Flag {
    volatile int ran = 0;
};
DWORD SetFlag(LPVOID p) {
    static_cast<Flag*>(p)->ran = 1;
    return 0;
}

void test_create_suspended() {
    Flag f;
    HANDLE t = CreateThread(nullptr, 0, SetFlag, &f, CREATE_SUSPENDED, nullptr);
    CHECK_EQ(WaitForSingleObject(t, 30), WAIT_TIMEOUT);
    CHECK_EQ(f.ran, 0);
    CHECK_EQ(SuspendThread(t), 1u);  // not started yet, so a second suspend count is possible
    CHECK_EQ(ResumeThread(t), 2u);
    CHECK_EQ(WaitForSingleObject(t, 20), WAIT_TIMEOUT);
    CHECK_EQ(ResumeThread(t), 1u);
    CHECK_EQ(WaitForSingleObject(t, 5000), WAIT_OBJECT_0);
    CHECK_EQ(f.ran, 1);
    CHECK_EQ(ResumeThread(t), 0u);
    CloseHandle(t);
}

struct Counter {
    CRITICAL_SECTION cs;
    HANDLE mutex;
    long long inCs = 0, inMutex = 0;
};
DWORD Hammer(LPVOID p) {
    Counter* c = static_cast<Counter*>(p);
    for (int i = 0; i < 20000; ++i) {
        EnterCriticalSection(&c->cs);
        EnterCriticalSection(&c->cs);  // recursive
        ++c->inCs;
        LeaveCriticalSection(&c->cs);
        LeaveCriticalSection(&c->cs);
        if (i % 20 == 0) {
            WaitForSingleObject(c->mutex, INFINITE);
            ++c->inMutex;
            ReleaseMutex(c->mutex);
        }
    }
    return 0;
}

void test_locks() {
    Counter c;
    InitializeCriticalSection(&c.cs);
    c.mutex = CreateMutexA(nullptr, FALSE, nullptr);
    CHECK(!ReleaseMutex(c.mutex));  // not the owner
    HANDLE t[4];
    for (HANDLE& h : t)
        h = CreateThread(nullptr, 0, Hammer, &c, 0, nullptr);
    for (HANDLE h : t) {
        CHECK_EQ(WaitForSingleObject(h, 30000), WAIT_OBJECT_0);
        CloseHandle(h);
    }
    CHECK_EQ(c.inCs, 80000);
    CHECK_EQ(c.inMutex, 4000);
    CHECK_EQ(c.cs.RecursionCount, 0);
    DeleteCriticalSection(&c.cs);
    CloseHandle(c.mutex);

    HANDLE sem = CreateSemaphoreA(nullptr, 1, 2, nullptr);
    LONG previous = -1;
    CHECK(ReleaseSemaphore(sem, 1, &previous));
    CHECK_EQ(previous, 1);
    CHECK(!ReleaseSemaphore(sem, 1, nullptr));  // over the maximum
    CHECK_EQ(WaitForSingleObject(sem, 0), WAIT_OBJECT_0);
    CHECK_EQ(WaitForSingleObject(sem, 0), WAIT_OBJECT_0);
    CHECK_EQ(WaitForSingleObject(sem, 0), WAIT_TIMEOUT);
    CloseHandle(sem);

    SRWLOCK srw = SRWLOCK_INIT;
    AcquireSRWLockShared(&srw);
    AcquireSRWLockShared(&srw);
    CHECK(!TryAcquireSRWLockExclusive(&srw));
    ReleaseSRWLockShared(&srw);
    ReleaseSRWLockShared(&srw);
    CHECK(TryAcquireSRWLockExclusive(&srw));
    ReleaseSRWLockExclusive(&srw);
}

// The engine's spellings, on the operand types it uses. Return value is the previous (or, for ++/--, the new) value.
void test_interlocked() {
    volatile int i = 5;
    volatile unsigned int u = 0xFFFFFFFFu;
    volatile long long q = 1;
    CHECK_EQ(_InterlockedExchangeAdd(&i, 3), 5);
    CHECK_EQ(i, 8);
    CHECK_EQ(InterlockedIncrement(&u), 0u);  // unsigned wraps, stays 32 bits
    CHECK_EQ(InterlockedDecrement(&u), 0xFFFFFFFFu);
    CHECK_EQ(_InterlockedCompareExchange(&i, 1, 7), 8);  // comparand differs: unchanged
    CHECK_EQ(i, 8);
    CHECK_EQ(_InterlockedCompareExchange(&u, 2, -1), 0xFFFFFFFFu);
    CHECK_EQ(u, 2u);
    CHECK_EQ(_InterlockedCompareExchange64(&q, 1LL << 40, 1), 1);
    CHECK_EQ(q, 1LL << 40);
    CHECK_EQ(InterlockedExchange(&i, -4), 8);
    int a = 0, b = 0;
    int* volatile slot = &a;
    CHECK(InterlockedCompareExchangePointer((void* volatile*)&slot, &b, &a) == &a);
    CHECK(InterlockedExchangePointer((void**)&slot, nullptr) == &b);
    CHECK(slot == nullptr);
}

void test_time() {
    LARGE_INTEGER f, a, b;
    CHECK(QueryPerformanceFrequency(&f) && f.QuadPart == 10000000);
    QueryPerformanceCounter(&a);
    Sleep(20);
    QueryPerformanceCounter(&b);
    CHECK(b.QuadPart - a.QuadPart >= 190000);  // >= 19 ms
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    CHECK(ft.dwHighDateTime > 0x01D00000u);  // after 2014
    SYSTEMTIME st;
    GetLocalTime(&st);
    CHECK(st.wYear >= 2025 && st.wMonth >= 1 && st.wMonth <= 12);
}

// -------------------------------------------------------------------------------------------------- files
void test_game_and_writable_layers() {
    const std::string game = g_dir + "/game", writable = g_dir + "/writable";
    mkdir(game.c_str(), 0700);
    mkdir(writable.c_str(), 0700);
    mkdir((game + "/Zone").c_str(), 0700);
    mkdir((game + "/Zone/Common").c_str(), 0700);
    mkdir((game + "/players").c_str(), 0700);
    Put(game + "/Zone/Common/Patch.ff", "0123456789");
    Put(game + "/players/config.cfg", "seta a \"1\"\n");
    bo1::win32::MountFiles(bo1::win32::MakeDirectoryGameFiles(game), writable);

    // Windows spelling: backslashes, any case, relative or under the reported install directory.
    FILE* f = bo1_fopen("zone\\common\\patch.ff", "rb");
    CHECK(Slurp(f) == "0123456789");
    if (f) fclose(f);
    char dir[64];
    CHECK_EQ(GetCurrentDirectoryA(sizeof(dir), dir), 4u);
    CHECK(GetFileAttributesA((std::string(dir) + "\\ZONE\\common").c_str()) == FILE_ATTRIBUTE_DIRECTORY);
    CHECK(GetFileAttributesA("zone\\missing.ff") == INVALID_FILE_ATTRIBUTES);
    CHECK(bo1_fopen("..\\outside.txt", "rb") == nullptr);
    CHECK(bo1_fopen("zone\\nope.ff", "rb") == nullptr && errno == ENOENT);

    // Writing never touches the game folder.
    f = bo1_fopen("Players\\Config.cfg", "a");
    CHECK(f != nullptr);
    if (f) {
        fputs("seta b \"2\"\n", f);
        fclose(f);
    }
    f = bo1_fopen("players/config.cfg", "r");
    CHECK(Slurp(f) == "seta a \"1\"\nseta b \"2\"\n");
    if (f) fclose(f);
    f = fopen((game + "/players/config.cfg").c_str(), "rb");
    CHECK(Slurp(f) == "seta a \"1\"\n");
    if (f) fclose(f);
    CHECK(!DeleteFileA("zone\\common\\patch.ff"));
    CHECK_EQ(GetLastError(), static_cast<DWORD>(ERROR_ACCESS_DENIED));
    CHECK(GetFileAttributesA("zone\\common\\patch.ff") == FILE_ATTRIBUTE_NORMAL);
    CHECK(bo1_fopen("no_such_dir\\x.txt", "w") == nullptr);
    CHECK(CreateDirectoryA("demos", nullptr));
    CHECK(!CreateDirectoryA("DEMOS", nullptr));
    CHECK_EQ(GetLastError(), static_cast<DWORD>(ERROR_ALREADY_EXISTS));
    f = bo1_fopen("demos\\one.dm", "wb");
    CHECK(f != nullptr);
    if (f) fclose(f);
    CHECK(DeleteFileA("demos\\ONE.dm"));
}

void test_find_files() {
    Put(g_dir + "/game/Zone/Common/zombie_theater.FF", "a");
    Put(g_dir + "/game/Zone/Common/readme.txt", "bb");
    WIN32_FIND_DATAA data;
    HANDLE h = FindFirstFileA("zone\\common\\*.ff", &data);
    CHECK(h != INVALID_HANDLE_VALUE);
    std::vector<std::string> names;
    if (h != INVALID_HANDLE_VALUE) {
        do
            names.push_back(data.cFileName);
        while (FindNextFileA(h, &data));
        CHECK_EQ(GetLastError(), static_cast<DWORD>(ERROR_NO_MORE_FILES));
        CHECK(FindClose(h));
    }
    CHECK(names == (std::vector<std::string>{"Patch.ff", "zombie_theater.FF"}));
    CHECK(FindFirstFileA("zone\\common\\*.iwd", &data) == INVALID_HANDLE_VALUE);
}

// Sys_ListFiles' pattern: _findfirst64i32 with a handle kept in an int.
void test_findfirst_crt() {
    _finddata64i32_t fd;
    const int handle = static_cast<int>(_findfirst64i32("zone\\common\\*.ff", &fd));
    CHECK(handle > 0);
    int count = 0;
    bool sizes = true;
    if (handle > 0) {
        do {
            ++count;
            sizes = sizes && !(fd.attrib & _A_SUBDIR) && fd.size > 0;
        } while (_findnext64i32(handle, &fd) == 0);
        CHECK_EQ(_findclose(handle), 0);
    }
    CHECK_EQ(count, 2);
    CHECK(sizes);
    CHECK_EQ(static_cast<int>(_findfirst64i32("zone\\*", &fd)) > 0, true);
    CHECK((fd.attrib & _A_SUBDIR) && strcmp(fd.name, "Common") == 0);
    CHECK_EQ(_findclose(handle), -1);
    char cwd[16];
    CHECK(_getcwd(cwd, sizeof(cwd)) != nullptr && strcmp(cwd, "/bo1") == 0);
}

void test_controller_and_missing_hardware() {
    XINPUT_STATE s{};
    XINPUT_CAPABILITIES caps;
    CHECK_EQ(XInputGetState(0, &s), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
    XINPUT_GAMEPAD pad{};
    pad.wButtons = XINPUT_GAMEPAD_A;
    pad.sThumbLX = -32768;
    bo1::win32::SetGamepad(pad, true);
    CHECK_EQ(XInputGetState(0, &s), static_cast<DWORD>(ERROR_SUCCESS));
    const DWORD packet = s.dwPacketNumber;
    CHECK(s.Gamepad.wButtons == XINPUT_GAMEPAD_A && s.Gamepad.sThumbLX == -32768);
    bo1::win32::SetGamepad(pad, true);
    CHECK_EQ(XInputGetState(0, &s), 0u);
    CHECK_EQ(s.dwPacketNumber, packet);  // unchanged state, unchanged packet
    CHECK_EQ(XInputGetCapabilities(0, XINPUT_FLAG_GAMEPAD, &caps), 0u);
    CHECK_EQ(XInputGetState(1, &s), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
    bo1::win32::SetGamepad(pad, false);
    CHECK_EQ(XInputGetState(0, &s), static_cast<DWORD>(ERROR_DEVICE_NOT_CONNECTED));
    LPDIRECTSOUND8 ds = reinterpret_cast<LPDIRECTSOUND8>(1);
    CHECK_EQ(DirectSoundCreate8(nullptr, &ds, nullptr), DSERR_NODRIVER);
    CHECK(ds == nullptr);
}

// Plain fopen/remove/rename, as the engine writes them, in a binary linked with --wrap like the engine library.
void test_wrapped_stdio() {
    FILE* f = fopen("zone\\common\\patch.ff", "rb");
    CHECK(Slurp(f) == "0123456789");
    if (f) fclose(f);
    f = fopen("players\\tmp.cfg", "w");
    CHECK(f != nullptr);
    if (f) fclose(f);
    CHECK_EQ(rename("players\\tmp.cfg", "players\\config.cfg"), -1);  // MSVC does not overwrite
    CHECK_EQ(errno, EEXIST);
    CHECK_EQ(rename("players\\tmp.cfg", "players\\new.cfg"), 0);
    CHECK_EQ(remove("players\\new.cfg"), 0);
    CHECK_EQ(remove("players\\new.cfg"), -1);
    CHECK_EQ(rename("zone\\common\\patch.ff", "zone\\common\\moved.ff"), -1);  // game files stay put
    CHECK_EQ(errno, EACCES);
}

DWORD g_completedBytes = 0;
int g_completions = 0;
void Completed(DWORD error, DWORD bytes, LPOVERLAPPED) {
    CHECK_EQ(error, 0u);
    g_completedBytes += bytes;
    ++g_completions;
}

// The fastfile streamer's pattern: ReadFileEx at growing offsets, then an alertable SleepEx per chunk.
void test_overlapped_streaming() {
    std::string content(100000, '\0');
    for (size_t i = 0; i < content.size(); ++i)
        content[i] = static_cast<char>(i * 7);
    Put(g_dir + "/game/Zone/Common/big.ff", content);
    HANDLE h = CreateFileA("zone\\common\\BIG.ff", GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING, nullptr);
    CHECK(h != INVALID_HANDLE_VALUE);
    CHECK_EQ(GetFileSize(h, nullptr), 100000u);
    std::string got;
    OVERLAPPED o{};
    char chunk[0x8000];
    g_completions = 0;
    g_completedBytes = 0;
    while (ReadFileEx(h, chunk, sizeof(chunk), &o, Completed)) {
        const int before = g_completions;
        CHECK_EQ(SleepEx(INFINITE, TRUE), static_cast<DWORD>(WAIT_IO_COMPLETION));
        CHECK_EQ(g_completions, before + 1);
        got.append(chunk, o.InternalHigh);
        o.Offset += sizeof(chunk);
    }
    CHECK_EQ(GetLastError(), static_cast<DWORD>(ERROR_HANDLE_EOF));
    CHECK(got == content);
    CHECK_EQ(g_completedBytes, 100000u);
    DWORD read = 0;
    char four[4];
    CHECK_EQ(SetFilePointer(h, -4, nullptr, FILE_END), 99996u);
    CHECK(ReadFile(h, four, 4, &read, nullptr) && read == 4 && memcmp(four, content.data() + 99996, 4) == 0);
    CHECK(CloseHandle(h));
    CHECK(CreateFileA("zone\\common\\none.ff", GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr) ==
          INVALID_HANDLE_VALUE);
    CHECK_EQ(GetLastError(), static_cast<DWORD>(ERROR_FILE_NOT_FOUND));
}

void test_memory_and_misc() {
    char* p = static_cast<char*>(VirtualAlloc(nullptr, 1 << 20, MEM_RESERVE, PAGE_READWRITE));
    CHECK(p != nullptr);
    CHECK(VirtualAlloc(p + 4096, 4096, MEM_COMMIT, PAGE_READWRITE) != nullptr);
    if (p) p[4096] = 1;
    CHECK(VirtualFree(p + 4096, 4096, MEM_DECOMMIT));
    CHECK(VirtualFree(p, 0, MEM_RELEASE));
    CHECK(!VirtualFree(p, 0, MEM_RELEASE));
    MEMORYSTATUS m;
    GlobalMemoryStatus(&m);
    CHECK(m.dwTotalPhys > 0 && m.dwTotalPhys <= 0xFFFFFFFFull);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    CHECK(si.dwNumberOfProcessors >= 1);
    CHECK(GetModuleHandleA("kernel32.dll") == nullptr);
    CHECK(GetModuleHandleA(nullptr) != nullptr);
    CHECK_EQ(MessageBoxA(nullptr, "test assert box", "test", 0x12011), IDCANCEL);
    unsigned int on = 1;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(s != INVALID_SOCKET);
    CHECK_EQ(ioctlsocket(s, FIONBIO, &on), 0);
    char buf[4];
    CHECK_EQ(recv(s, buf, sizeof(buf), 0), -1);
    CHECK_EQ(WSAGetLastError(), WSAEWOULDBLOCK);
    CHECK_EQ(closesocket(s), 0);
}

}  // namespace

static void test_thread_platform() {
    HANDLE self = nullptr;
    CHECK(DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self, 0, FALSE,
                          DUPLICATE_SAME_ACCESS));
    CHECK(self != nullptr && self != GetCurrentThread());
    CHECK(SetThreadPriority(self, THREAD_PRIORITY_NORMAL));
    CHECK(SetThreadIdealProcessor(self, 0) != static_cast<DWORD>(-1));
    CHECK(CloseHandle(self));
    HANDLE none = nullptr;
    CHECK(!DuplicateHandle(GetCurrentProcess(), nullptr, GetCurrentProcess(), &none, 0, FALSE, DUPLICATE_SAME_ACCESS));

    DWORD process = 0, system = 0;
    CHECK(GetProcessAffinityMask(GetCurrentProcess(), &process, &system));
    CHECK(process != 0 && (process & ~system) == 0);
    CHECK(GetCurrentProcessorNumber() < 4096);
    CHECK(GetPriorityClass(GetCurrentProcess()) == NORMAL_PRIORITY_CLASS);
    CHECK(!SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS));

    bo1_SetThreadName(GetCurrentThreadId(), "bo1-test-name-that-is-long");
    char path[64], name[32] = {0};
    snprintf(path, sizeof(path), "/proc/self/task/%u/comm", GetCurrentThreadId());
    const int fd = open(path, O_RDONLY);  // not wrapped, unlike fopen
    CHECK(fd >= 0);
    if (fd >= 0) {
        CHECK(read(fd, name, sizeof(name) - 1) > 0);
        close(fd);
    }
    CHECK(strncmp(name, "bo1-test-name-t", 15) == 0);
}

static void test_window_and_cursor() {
    bo1_SetSurfaceSize(1280, 720);
    CHECK(SetCursorPos(100, 50));
    POINT p{};
    CHECK(GetCursorPos(&p) && p.x == 100 && p.y == 50);
    CHECK(SetCursorPos(5000, -3));
    CHECK(GetCursorPos(&p) && p.x == 1279 && p.y == 0);
    const int first = ShowCursor(FALSE);
    CHECK(ShowCursor(TRUE) == first + 1);
    RECT r{};
    CHECK(GetWindowRect(nullptr, &r) && r.right == 1280 && r.bottom == 720);
    CHECK(GetForegroundWindow() == nullptr);
    int token = 0;
    bo1_SetForegroundWindow(reinterpret_cast<HWND>(&token));
    CHECK(GetForegroundWindow() == reinterpret_cast<HWND>(&token));
    bo1_SetForegroundWindow(nullptr);
}

static void test_wide_printf() {
    wchar_t out[64];
    CHECK(_snwprintf_s(out, 64, 64, L"%s=%d %S %5.1f", L"face", 3, "ok", 2.25) > 0);
    CHECK(wcscmp(out, L"face=3 ok   2.2") == 0);
    wchar_t small[5];
    CHECK(_snwprintf_s(small, 5, _TRUNCATE, L"%s", L"abcdefgh") == -1);
    CHECK(small[4] == 0);
    CHECK(MessageBoxW(nullptr, L"wide", L"title", MB_YESNO) == IDNO);
}

int main() {
    char pattern[] = "/tmp/bo1win32XXXXXX";
    const char* dir = mkdtemp(pattern);
    if (!dir)
        return 2;
    g_dir = dir;
    RUN(test_snprintf_truncation);
    RUN(test_safe_strings);
    RUN(test_names_and_numbers);
    RUN(test_min_max_by_value);
    RUN(test_events);
    RUN(test_threads_handshake);
    RUN(test_create_suspended);
    RUN(test_thread_platform);
    RUN(test_window_and_cursor);
    RUN(test_wide_printf);
    RUN(test_locks);
    RUN(test_interlocked);
    RUN(test_time);
    RUN(test_game_and_writable_layers);
    RUN(test_find_files);
    RUN(test_findfirst_crt);
    RUN(test_wrapped_stdio);
    RUN(test_controller_and_missing_hardware);
    RUN(test_overlapped_streaming);
    RUN(test_memory_and_misc);
    const std::string cleanup = "rm -rf '" + g_dir + "'";
    if (system(cleanup.c_str()) != 0)
        fprintf(stderr, "could not remove %s\n", g_dir.c_str());
    TEST_MAIN_END();
}
