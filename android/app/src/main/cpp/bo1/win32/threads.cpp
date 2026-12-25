// CreateThread and friends on pthreads.
#include "internal.h"

#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <sys/resource.h>

#include <algorithm>

using bo1::win32::Get;
using bo1::win32::Kind;
using bo1::win32::Locker;
using bo1::win32::Object;

namespace {

// Big enough for the decompiled code's large stack arrays with 64-bit frames.
constexpr size_t kMinStack = 4u << 20;

struct Thread : Object {
    Thread() : Object(Kind::Thread) {}
    LPTHREAD_START_ROUTINE start = nullptr;
    void* parameter = nullptr;
    DWORD tid = 0;
    int suspendCount = 0;
    bool running = false;  // left the CREATE_SUSPENDED gate
    bool finished = false;
    DWORD exitCode = STILL_ACTIVE;
    DWORD idealProcessor = 0;
};

thread_local std::shared_ptr<Thread> t_self;  // set for threads made by CreateThread

void* Trampoline(void* arg) {
    std::unique_ptr<std::shared_ptr<Thread>> boxed(static_cast<std::shared_ptr<Thread>*>(arg));
    t_self = *boxed;
    Thread* t = t_self.get();
    {
        Locker l(t->lock);
        t->tid = GetCurrentThreadId();
        pthread_cond_broadcast(&t->cond);  // CreateThread is waiting for the id
        while (t->suspendCount > 0)
            pthread_cond_wait(&t->cond, &t->lock);
        t->running = true;
    }
    const DWORD code = t->start(t->parameter);
    {
        Locker l(t->lock);
        t->exitCode = code;
        t->finished = true;
        pthread_cond_broadcast(&t->cond);
    }
    return nullptr;
}

// Kernel thread id of a handle, or 0 (with the error set).
DWORD ThreadIdOf(HANDLE handle) {
    if (handle == GetCurrentThread())
        return GetCurrentThreadId();
    auto t = Get<Thread>(handle, Kind::Thread);
    if (!t)
        return 0;
    Locker l(t->lock);
    if (t->finished) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return t->tid;
}

}  // namespace

HANDLE CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                    DWORD flags, DWORD* threadId) {
    auto t = std::make_shared<Thread>();
    t->start = start;
    t->parameter = parameter;
    t->suspendCount = (flags & CREATE_SUSPENDED) ? 1 : 0;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    const size_t stack = (std::max<size_t>(stackSize, kMinStack) + page - 1) / page * page;
    pthread_attr_setstacksize(&attr, stack);

    auto* boxed = new std::shared_ptr<Thread>(t);
    pthread_t id;
    const int rc = pthread_create(&id, &attr, Trampoline, boxed);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        delete boxed;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    {
        Locker l(t->lock);
        while (t->tid == 0)
            pthread_cond_wait(&t->cond, &t->lock);
        if (threadId)
            *threadId = t->tid;
    }
    return bo1::win32::Register(std::move(t));
}

DWORD ResumeThread(HANDLE handle) {
    auto t = Get<Thread>(handle, Kind::Thread);
    if (!t)
        return static_cast<DWORD>(-1);
    Locker l(t->lock);
    const int previous = t->suspendCount;
    if (t->suspendCount > 0 && --t->suspendCount == 0)
        pthread_cond_broadcast(&t->cond);
    return static_cast<DWORD>(previous);
}

DWORD SuspendThread(HANDLE handle) {
    std::shared_ptr<Thread> t;
    if (handle == GetCurrentThread())
        t = t_self;
    else
        t = Get<Thread>(handle, Kind::Thread);
    if (!t) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return static_cast<DWORD>(-1);
    }
    Locker l(t->lock);
    const bool self = t == t_self;
    if (t->running && !self) {
        SetLastError(ERROR_NOT_SUPPORTED);  // POSIX cannot freeze another running thread
        return static_cast<DWORD>(-1);
    }
    const int previous = t->suspendCount++;
    if (self) {
        while (t->suspendCount > 0)
            pthread_cond_wait(&t->cond, &t->lock);
    }
    return static_cast<DWORD>(previous);
}

BOOL TerminateThread(HANDLE, DWORD) {
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL GetExitCodeThread(HANDLE handle, DWORD* exitCode) {
    auto t = Get<Thread>(handle, Kind::Thread);
    if (!t)
        return FALSE;
    Locker l(t->lock);
    *exitCode = t->exitCode;
    return TRUE;
}

BOOL SetThreadPriority(HANDLE handle, int priority) {
    const DWORD tid = ThreadIdOf(handle);
    if (!tid)
        return FALSE;
    int nice;
    if (priority >= THREAD_PRIORITY_TIME_CRITICAL) nice = -8;
    else if (priority >= THREAD_PRIORITY_HIGHEST) nice = -4;
    else if (priority == THREAD_PRIORITY_ABOVE_NORMAL) nice = -2;
    else if (priority == THREAD_PRIORITY_NORMAL) nice = 0;
    else if (priority == THREAD_PRIORITY_BELOW_NORMAL) nice = 4;
    else if (priority >= THREAD_PRIORITY_LOWEST) nice = 8;
    else nice = 19;  // THREAD_PRIORITY_IDLE
    if (setpriority(PRIO_PROCESS, tid, nice) != 0) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

DWORD_PTR SetThreadAffinityMask(HANDLE handle, DWORD_PTR mask) {
    const DWORD tid = ThreadIdOf(handle);
    if (!tid)
        return 0;
    cpu_set_t set;
    CPU_ZERO(&set);
    DWORD_PTR previous = 0;
    constexpr int kBits = sizeof(DWORD_PTR) * 8;
    if (sched_getaffinity(tid, sizeof(set), &set) != 0) {
        SetLastError(bo1::win32::ErrorFromErrno(errno));
        return 0;
    }
    for (int i = 0; i < kBits; ++i)
        if (CPU_ISSET(i, &set))
            previous |= static_cast<DWORD_PTR>(1) << i;
    CPU_ZERO(&set);
    for (int i = 0; i < kBits; ++i)
        if (mask & (static_cast<DWORD_PTR>(1) << i))
            CPU_SET(i, &set);
    if (sched_setaffinity(tid, sizeof(set), &set) != 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return previous;
}

DWORD SetThreadIdealProcessor(HANDLE handle, DWORD processor) {
    std::shared_ptr<Thread> t = handle == GetCurrentThread() ? t_self : Get<Thread>(handle, Kind::Thread);
    if (!t) {
        if (handle == GetCurrentThread())
            return 0;  // the main thread has no record; it is only a hint
        return static_cast<DWORD>(-1);
    }
    Locker l(t->lock);
    const DWORD previous = t->idealProcessor;
    t->idealProcessor = processor;
    return previous;
}

BOOL DuplicateHandle(HANDLE, HANDLE source, HANDLE, HANDLE* target, DWORD, BOOL, DWORD) {
    if (source != GetCurrentThread() || !target) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }
    if (!t_self) {  // the main thread has no record yet
        t_self = std::make_shared<Thread>();
        t_self->tid = GetCurrentThreadId();
        t_self->running = true;
    }
    *target = bo1::win32::Register(t_self);
    return TRUE;
}

BOOL GetProcessAffinityMask(HANDLE, DWORD_PTR* processMask, DWORD_PTR* systemMask) {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) != 0) {
        SetLastError(bo1::win32::ErrorFromErrno(errno));
        return FALSE;
    }
    constexpr int kBits = sizeof(DWORD_PTR) * 8;
    DWORD_PTR process = 0, system = 0;
    const long configured = sysconf(_SC_NPROCESSORS_CONF);
    for (int i = 0; i < kBits; ++i) {
        const DWORD_PTR bit = static_cast<DWORD_PTR>(1) << i;
        if (CPU_ISSET(i, &set))
            process |= bit;
        if (i < configured)
            system |= bit;
    }
    *processMask = process;
    *systemMask = system | process;
    return TRUE;
}

DWORD GetCurrentProcessorNumber() {
    const int cpu = sched_getcpu();
    return cpu < 0 ? 0 : static_cast<DWORD>(cpu);
}

void bo1_SetThreadName(DWORD threadId, const char* name) {
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/task/%u/comm", static_cast<unsigned>(threadId));
    if (FILE* f = ::fopen(path, "w")) {
        fprintf(f, "%.15s", name ? name : "");
        fclose(f);
    }
}

void ExitProcess(UINT code) {
    fflush(nullptr);
    _exit(static_cast<int>(code));
}

namespace bo1::win32 {

DWORD WaitForThread(Object* object, DWORD milliseconds) {
    auto* t = static_cast<Thread*>(object);
    timespec deadline{};
    const bool bounded = Deadline(milliseconds, &deadline);
    Locker l(t->lock);
    bool timedOut = false;
    while (!t->finished) {
        if (timedOut)
            return WAIT_TIMEOUT;
        timedOut = !WaitOn(t, bounded, deadline);
    }
    return WAIT_OBJECT_0;
}

}  // namespace bo1::win32
