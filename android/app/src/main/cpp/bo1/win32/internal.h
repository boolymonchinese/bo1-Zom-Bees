// Shared plumbing of the Win32 layer: handle table, errors, timed waits.
#pragma once

#include <windows.h>

#include <memory>
#include <string>

namespace bo1::win32 {

enum class Kind { Event, Mutex, Semaphore, Thread, File, Find };

// Every kernel object the engine gets a HANDLE to. Handles are looked up in a table, so a stale or garbage handle
// fails with ERROR_INVALID_HANDLE instead of crashing.
struct Object {
    explicit Object(Kind k);
    virtual ~Object();
    Object(const Object&) = delete;

    const Kind kind;
    pthread_mutex_t lock;
    pthread_cond_t cond;  // uses CLOCK_MONOTONIC
};

struct Locker {
    explicit Locker(pthread_mutex_t& m) : m_(m) { pthread_mutex_lock(&m_); }
    ~Locker() { pthread_mutex_unlock(&m_); }
    pthread_mutex_t& m_;
};

HANDLE Register(std::shared_ptr<Object> object);
std::shared_ptr<Object> Lookup(HANDLE handle);  // null for unknown, closed, or pseudo handles
bool Unregister(HANDLE handle);

template <class T>
std::shared_ptr<T> Get(HANDLE handle, Kind kind) {
    std::shared_ptr<Object> o = Lookup(handle);
    if (!o || o->kind != kind) {
        SetLastError(ERROR_INVALID_HANDLE);
        return nullptr;
    }
    return std::static_pointer_cast<T>(o);
}

// Absolute CLOCK_MONOTONIC deadline. Returns false for INFINITE (no deadline).
bool Deadline(DWORD milliseconds, timespec* out);
// Waits on o->cond with o->lock held. Returns false once the deadline has passed.
bool WaitOn(Object* o, bool bounded, const timespec& deadline);

DWORD ErrorFromErrno(int e);
DWORD WaitForThread(Object* o, DWORD milliseconds);  // threads.cpp
DWORD WaitForSync(Object* o, DWORD milliseconds);    // sync.cpp

// Where diagnostics go (logcat on the device, stderr in host tests).
void DebugLog(int priority, const char* message);

}  // namespace bo1::win32
