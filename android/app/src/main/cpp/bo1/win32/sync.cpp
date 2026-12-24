// Handles, errors, events, mutexes, semaphores, critical sections and SRW locks.
#include "internal.h"

#include <errno.h>
#include <stdlib.h>
#include <time.h>

#include <mutex>
#include <unordered_map>

namespace {
thread_local DWORD t_lastError = ERROR_SUCCESS;
constexpr DWORD kErrorNotOwner = 288;
constexpr DWORD kErrorTooManyPosts = 298;

std::mutex g_tableLock;
// Leaked on purpose: worker threads may still close handles while static destructors run.
std::unordered_map<HANDLE, std::shared_ptr<bo1::win32::Object>>& Table() {
    static auto* table = new std::unordered_map<HANDLE, std::shared_ptr<bo1::win32::Object>>();
    return *table;
}
}  // namespace

DWORD GetLastError() { return t_lastError; }
void SetLastError(DWORD code) { t_lastError = code; }

namespace bo1::win32 {

Object::Object(Kind k) : kind(k) {
    pthread_mutex_init(&lock, nullptr);
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&cond, &attr);
    pthread_condattr_destroy(&attr);
}

Object::~Object() {
    pthread_cond_destroy(&cond);
    pthread_mutex_destroy(&lock);
}

HANDLE Register(std::shared_ptr<Object> object) {
    HANDLE handle = static_cast<HANDLE>(object.get());
    std::lock_guard<std::mutex> g(g_tableLock);
    Table()[handle] = std::move(object);
    return handle;
}

std::shared_ptr<Object> Lookup(HANDLE handle) {
    std::lock_guard<std::mutex> g(g_tableLock);
    auto it = Table().find(handle);
    return it == Table().end() ? nullptr : it->second;
}

bool Unregister(HANDLE handle) {
    std::shared_ptr<Object> keep;  // destroyed after the table lock is released
    std::lock_guard<std::mutex> g(g_tableLock);
    auto it = Table().find(handle);
    if (it == Table().end())
        return false;
    keep = std::move(it->second);
    Table().erase(it);
    return true;
}

bool Deadline(DWORD milliseconds, timespec* out) {
    if (milliseconds == INFINITE)
        return false;
    clock_gettime(CLOCK_MONOTONIC, out);
    out->tv_sec += milliseconds / 1000;
    out->tv_nsec += static_cast<long>(milliseconds % 1000) * 1000000L;
    if (out->tv_nsec >= 1000000000L) {
        out->tv_nsec -= 1000000000L;
        ++out->tv_sec;
    }
    return true;
}

bool WaitOn(Object* o, bool bounded, const timespec& deadline) {
    if (!bounded) {
        pthread_cond_wait(&o->cond, &o->lock);
        return true;
    }
    return pthread_cond_timedwait(&o->cond, &o->lock, &deadline) != ETIMEDOUT;
}

DWORD ErrorFromErrno(int e) {
    switch (e) {
        case 0: return ERROR_SUCCESS;
        case ENOENT: return ERROR_FILE_NOT_FOUND;
        case ENOTDIR: return ERROR_PATH_NOT_FOUND;
        case EACCES:
        case EPERM:
        case EROFS:
        case EISDIR: return ERROR_ACCESS_DENIED;
        case EEXIST: return ERROR_ALREADY_EXISTS;
        case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY;
        case EBADF: return ERROR_INVALID_HANDLE;
        default: return ERROR_INVALID_PARAMETER;
    }
}

}  // namespace bo1::win32

using bo1::win32::Deadline;
using bo1::win32::Get;
using bo1::win32::Kind;
using bo1::win32::Locker;
using bo1::win32::Object;
using bo1::win32::WaitOn;

namespace {

struct Event : Object {
    Event(bool m, bool s) : Object(Kind::Event), manual(m), signaled(s) {}
    const bool manual;
    bool signaled;
    unsigned long long pulse = 0;  // manual-reset PulseEvent generation
    int pulseTokens = 0;           // auto-reset PulseEvent releases not yet consumed
    int waiters = 0;
};

struct Mutex : Object {
    Mutex() : Object(Kind::Mutex) {}
    DWORD owner = 0;
    unsigned count = 0;
};

struct Semaphore : Object {
    Semaphore(LONG c, LONG m) : Object(Kind::Semaphore), count(c), maximum(m) {}
    LONG count;
    const LONG maximum;
};

}  // namespace

HANDLE CreateEventA(LPSECURITY_ATTRIBUTES, BOOL manualReset, BOOL initialState, LPCSTR) {
    return bo1::win32::Register(std::make_shared<Event>(manualReset != 0, initialState != 0));
}

BOOL SetEvent(HANDLE handle) {
    auto e = Get<Event>(handle, Kind::Event);
    if (!e)
        return FALSE;
    Locker l(e->lock);
    e->signaled = true;
    // Broadcast in both cases: for auto-reset exactly one waiter consumes the flag, the others go back to sleep.
    // (pthread_cond_signal could wake a waiter that is just timing out and lose the wake-up.)
    pthread_cond_broadcast(&e->cond);
    return TRUE;
}

BOOL ResetEvent(HANDLE handle) {
    auto e = Get<Event>(handle, Kind::Event);
    if (!e)
        return FALSE;
    Locker l(e->lock);
    e->signaled = false;
    return TRUE;
}

BOOL PulseEvent(HANDLE handle) {
    auto e = Get<Event>(handle, Kind::Event);
    if (!e)
        return FALSE;
    Locker l(e->lock);
    if (e->manual) {
        if (e->waiters)
            ++e->pulse;
    } else if (e->waiters > e->pulseTokens) {
        ++e->pulseTokens;
    }
    e->signaled = false;
    pthread_cond_broadcast(&e->cond);
    return TRUE;
}

HANDLE CreateMutexA(LPSECURITY_ATTRIBUTES, BOOL initialOwner, LPCSTR) {
    auto m = std::make_shared<Mutex>();
    if (initialOwner) {
        m->owner = GetCurrentThreadId();
        m->count = 1;
    }
    return bo1::win32::Register(std::move(m));
}

BOOL ReleaseMutex(HANDLE handle) {
    auto m = Get<Mutex>(handle, Kind::Mutex);
    if (!m)
        return FALSE;
    Locker l(m->lock);
    if (m->owner != GetCurrentThreadId()) {
        SetLastError(kErrorNotOwner);
        return FALSE;
    }
    if (--m->count == 0) {
        m->owner = 0;
        pthread_cond_broadcast(&m->cond);
    }
    return TRUE;
}

HANDLE CreateSemaphoreA(LPSECURITY_ATTRIBUTES, LONG initial, LONG maximum, LPCSTR) {
    if (maximum <= 0 || initial < 0 || initial > maximum) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    return bo1::win32::Register(std::make_shared<Semaphore>(initial, maximum));
}

BOOL ReleaseSemaphore(HANDLE handle, LONG count, PLONG previous) {
    auto s = Get<Semaphore>(handle, Kind::Semaphore);
    if (!s)
        return FALSE;
    Locker l(s->lock);
    if (count <= 0 || count > s->maximum - s->count) {
        SetLastError(kErrorTooManyPosts);
        return FALSE;
    }
    if (previous)
        *previous = s->count;
    s->count += count;
    pthread_cond_broadcast(&s->cond);
    return TRUE;
}

namespace bo1::win32 {

DWORD WaitForSync(Object* object, DWORD milliseconds) {
    timespec deadline{};
    const bool bounded = Deadline(milliseconds, &deadline);
    Locker l(object->lock);
    bool timedOut = false;
    switch (object->kind) {
        case Kind::Event: {
            auto* e = static_cast<Event*>(object);
            const unsigned long long pulse = e->pulse;
            ++e->waiters;
            DWORD result = WAIT_TIMEOUT;
            for (;;) {
                if (e->signaled) {
                    if (!e->manual)
                        e->signaled = false;
                    result = WAIT_OBJECT_0;
                } else if (e->manual && e->pulse != pulse) {
                    result = WAIT_OBJECT_0;
                } else if (!e->manual && e->pulseTokens > 0) {
                    --e->pulseTokens;
                    result = WAIT_OBJECT_0;
                } else if (!timedOut) {
                    timedOut = !WaitOn(e, bounded, deadline);
                    continue;  // check the state once more even after a timeout
                }
                break;
            }
            --e->waiters;
            return result;
        }
        case Kind::Mutex: {
            auto* m = static_cast<Mutex*>(object);
            const DWORD self = GetCurrentThreadId();
            while (m->owner != 0 && m->owner != self) {
                if (timedOut)
                    return WAIT_TIMEOUT;
                timedOut = !WaitOn(m, bounded, deadline);
            }
            m->owner = self;
            ++m->count;
            return WAIT_OBJECT_0;
        }
        case Kind::Semaphore: {
            auto* s = static_cast<Semaphore*>(object);
            while (s->count == 0) {
                if (timedOut)
                    return WAIT_TIMEOUT;
                timedOut = !WaitOn(s, bounded, deadline);
            }
            --s->count;
            return WAIT_OBJECT_0;
        }
        default: SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED;
    }
}

}  // namespace bo1::win32

DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds) {
    std::shared_ptr<Object> o = bo1::win32::Lookup(handle);
    if (!o) {
        SetLastError(ERROR_INVALID_HANDLE);
        return WAIT_FAILED;
    }
    if (o->kind == Kind::Thread)
        return bo1::win32::WaitForThread(o.get(), milliseconds);
    return bo1::win32::WaitForSync(o.get(), milliseconds);
}

BOOL CloseHandle(HANDLE handle) {
    if (handle == GetCurrentThread() || handle == GetCurrentProcess())
        return TRUE;  // closing a pseudo handle is a no-op on Windows too
    if (!bo1::win32::Unregister(handle)) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

// ---- critical sections ----
void InitializeCriticalSection(LPCRITICAL_SECTION cs) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&cs->mutex, &attr);
    pthread_mutexattr_destroy(&attr);
    cs->LockCount = -1;
    cs->RecursionCount = 0;
    cs->OwningThread = nullptr;
}

void DeleteCriticalSection(LPCRITICAL_SECTION cs) { pthread_mutex_destroy(&cs->mutex); }

static void Entered(LPCRITICAL_SECTION cs) {
    ++cs->RecursionCount;
    cs->LockCount = cs->RecursionCount - 1;
    cs->OwningThread = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(GetCurrentThreadId()));
}

void EnterCriticalSection(LPCRITICAL_SECTION cs) {
    if (pthread_mutex_lock(&cs->mutex) != 0) {
        bo1::win32::DebugLog(2, "EnterCriticalSection on an uninitialised or deleted critical section");
        abort();
    }
    Entered(cs);
}

BOOL TryEnterCriticalSection(LPCRITICAL_SECTION cs) {
    if (pthread_mutex_trylock(&cs->mutex) != 0)
        return FALSE;
    Entered(cs);
    return TRUE;
}

void LeaveCriticalSection(LPCRITICAL_SECTION cs) {
    if (--cs->RecursionCount == 0) {
        cs->OwningThread = nullptr;
        cs->LockCount = -1;
    } else {
        cs->LockCount = cs->RecursionCount - 1;
    }
    pthread_mutex_unlock(&cs->mutex);
}

void AcquireSRWLockExclusive(PSRWLOCK l) { pthread_rwlock_wrlock(&l->lock); }
void ReleaseSRWLockExclusive(PSRWLOCK l) { pthread_rwlock_unlock(&l->lock); }
void AcquireSRWLockShared(PSRWLOCK l) { pthread_rwlock_rdlock(&l->lock); }
void ReleaseSRWLockShared(PSRWLOCK l) { pthread_rwlock_unlock(&l->lock); }
BOOL TryAcquireSRWLockExclusive(PSRWLOCK l) { return pthread_rwlock_trywrlock(&l->lock) == 0; }
