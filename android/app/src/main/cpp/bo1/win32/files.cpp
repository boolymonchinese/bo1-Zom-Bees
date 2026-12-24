// File handles: CreateFileA/ReadFile/ReadFileEx/WriteFile, FindFirstFileA, attributes.
#include "internal.h"
#include "paths.h"

#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <algorithm>
#include <deque>

using bo1::win32::Get;
using bo1::win32::Kind;
using bo1::win32::Locker;
using bo1::win32::Object;

namespace {

struct File : Object {
    explicit File(int f) : Object(Kind::File), fd(f) {}
    ~File() override {
        if (fd >= 0)
            ::close(fd);
    }
    const int fd;
    uint64_t position = 0;
};

struct Find : Object {
    Find() : Object(Kind::Find) {}
    std::string directory;  // as given, with a trailing separator (or empty)
    std::vector<std::string> names;
    size_t next = 0;
};

// Completion routines queued by ReadFileEx; they run inside the same thread's next alertable SleepEx.
struct Apc {
    LPOVERLAPPED_COMPLETION_ROUTINE routine;
    DWORD error;
    DWORD bytes;
    LPOVERLAPPED overlapped;
};
thread_local std::deque<Apc> t_apcs;

// Reads until `count` bytes, end of file or error. Returns -1 on error.
ssize_t PReadFully(int fd, void* buffer, size_t count, uint64_t offset) {
    size_t done = 0;
    while (done < count) {
        const ssize_t n = ::pread(fd, static_cast<char*>(buffer) + done, count - done, static_cast<off_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            break;
        done += static_cast<size_t>(n);
    }
    return static_cast<ssize_t>(done);
}

uint64_t OffsetOf(const OVERLAPPED* o) { return (static_cast<uint64_t>(o->OffsetHigh) << 32) | o->Offset; }

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return tolower(c); });
    return s;
}

bool Matches(const std::string& pattern, const std::string& name) {
    if (pattern == "*.*" || pattern == "*")
        return true;
    return fnmatch(Lower(pattern).c_str(), Lower(name).c_str(), FNM_NOESCAPE) == 0;
}

bool FillFindData(Find* f, WIN32_FIND_DATAA* data) {
    while (f->next < f->names.size()) {
        const std::string& name = f->names[f->next++];
        bo1::win32::FileInfo info;
        if (!bo1::win32::StatPath((f->directory + name).c_str(), &info))
            continue;  // removed since it was listed
        memset(data, 0, sizeof(*data));
        data->dwFileAttributes = info.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        data->nFileSizeHigh = static_cast<DWORD>(info.size >> 32);
        data->nFileSizeLow = static_cast<DWORD>(info.size);
        snprintf(data->cFileName, sizeof(data->cFileName), "%s", name.c_str());
        return true;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return false;
}

void SetErrnoError() {
    const int e = errno;
    SetLastError(e == ENOTDIR ? ERROR_PATH_NOT_FOUND : bo1::win32::ErrorFromErrno(e));
}

}  // namespace

HANDLE CreateFileA(LPCSTR path, DWORD access, DWORD, LPSECURITY_ATTRIBUTES, DWORD disposition, DWORD, HANDLE) {
    const bool read = (access & GENERIC_READ) != 0, write = (access & GENERIC_WRITE) != 0;
    int flags = write ? (read ? O_RDWR : O_WRONLY) : O_RDONLY;
    switch (disposition) {
        case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
        case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
        case OPEN_EXISTING: break;
        case OPEN_ALWAYS: flags |= O_CREAT; break;
        case TRUNCATE_EXISTING: flags |= O_TRUNC; break;
        default: SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE;
    }
    const int fd = bo1::win32::OpenPath(path, flags);
    if (fd < 0) {
        SetErrnoError();
        return INVALID_HANDLE_VALUE;
    }
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
        ::close(fd);
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    SetLastError(ERROR_SUCCESS);
    return bo1::win32::Register(std::make_shared<File>(fd));
}

BOOL ReadFile(HANDLE handle, void* buffer, DWORD count, DWORD* read, LPOVERLAPPED overlapped) {
    auto f = Get<File>(handle, Kind::File);
    if (read)
        *read = 0;
    if (!f)
        return FALSE;
    Locker l(f->lock);
    const uint64_t offset = overlapped ? OffsetOf(overlapped) : f->position;
    const ssize_t n = PReadFully(f->fd, buffer, count, offset);
    if (n < 0) {
        SetErrnoError();
        return FALSE;
    }
    if (read)
        *read = static_cast<DWORD>(n);
    f->position = offset + static_cast<uint64_t>(n);
    if (overlapped) {
        overlapped->Internal = 0;
        overlapped->InternalHigh = static_cast<ULONG_PTR>(n);
        if (n == 0 && count != 0) {
            SetLastError(ERROR_HANDLE_EOF);
            return FALSE;
        }
    }
    return TRUE;
}

BOOL ReadFileEx(HANDLE handle, void* buffer, DWORD count, LPOVERLAPPED overlapped,
                LPOVERLAPPED_COMPLETION_ROUTINE completion) {
    auto f = Get<File>(handle, Kind::File);
    if (!f)
        return FALSE;
    if (!overlapped || !completion) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    // The read itself is done now, on the calling thread; only the notification is deferred to SleepEx.
    const ssize_t n = PReadFully(f->fd, buffer, count, OffsetOf(overlapped));
    if (n < 0) {
        SetErrnoError();
        return FALSE;
    }
    if (n == 0 && count != 0) {
        SetLastError(ERROR_HANDLE_EOF);
        return FALSE;
    }
    overlapped->Internal = 0;
    overlapped->InternalHigh = static_cast<ULONG_PTR>(n);
    t_apcs.push_back(Apc{completion, ERROR_SUCCESS, static_cast<DWORD>(n), overlapped});
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

DWORD SleepEx(DWORD milliseconds, BOOL alertable) {
    if (alertable) {
        if (!t_apcs.empty()) {
            // Routines may queue further reads; those run in this same call, as on Windows.
            while (!t_apcs.empty()) {
                const Apc apc = t_apcs.front();
                t_apcs.pop_front();
                apc.routine(apc.error, apc.bytes, apc.overlapped);
            }
            return WAIT_IO_COMPLETION;
        }
        if (milliseconds == INFINITE) {
            // Only ReadFileEx queues completions here, so this could never wake. Say so instead of hanging.
            bo1::win32::DebugLog(2, "SleepEx(INFINITE, alertable) with no read pending on this thread");
            abort();
        }
    }
    Sleep(milliseconds);
    return 0;
}

BOOL GetOverlappedResult(HANDLE handle, LPOVERLAPPED overlapped, DWORD* transferred, BOOL) {
    if (!Get<File>(handle, Kind::File))
        return FALSE;
    *transferred = static_cast<DWORD>(overlapped->InternalHigh);  // reads and writes complete before returning
    return TRUE;
}

BOOL WriteFile(HANDLE handle, const void* buffer, DWORD count, DWORD* written, LPOVERLAPPED overlapped) {
    auto f = Get<File>(handle, Kind::File);
    if (written)
        *written = 0;
    if (!f)
        return FALSE;
    Locker l(f->lock);
    const uint64_t offset = overlapped ? OffsetOf(overlapped) : f->position;
    size_t done = 0;
    while (done < count) {
        const ssize_t n = ::pwrite(f->fd, static_cast<const char*>(buffer) + done, count - done,
                                   static_cast<off_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            SetErrnoError();
            return FALSE;
        }
        done += static_cast<size_t>(n);
    }
    f->position = offset + done;
    if (written)
        *written = static_cast<DWORD>(done);
    if (overlapped) {
        overlapped->Internal = 0;
        overlapped->InternalHigh = done;
    }
    return TRUE;
}

DWORD SetFilePointer(HANDLE handle, LONG distance, PLONG distanceHigh, DWORD method) {
    auto f = Get<File>(handle, Kind::File);
    if (!f)
        return INVALID_SET_FILE_POINTER;
    Locker l(f->lock);
    const int64_t move = distanceHigh
        ? static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(*distanceHigh)) << 32) |
                               static_cast<uint32_t>(distance))
        : distance;
    int64_t base = 0;
    if (method == FILE_CURRENT) {
        base = static_cast<int64_t>(f->position);
    } else if (method == FILE_END) {
        struct stat st;
        if (fstat(f->fd, &st) != 0) {
            SetErrnoError();
            return INVALID_SET_FILE_POINTER;
        }
        base = st.st_size;
    }
    if (base + move < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_SET_FILE_POINTER;
    }
    f->position = static_cast<uint64_t>(base + move);
    if (distanceHigh)
        *distanceHigh = static_cast<LONG>(f->position >> 32);
    SetLastError(ERROR_SUCCESS);
    return static_cast<DWORD>(f->position);
}

DWORD GetFileSize(HANDLE handle, DWORD* sizeHigh) {
    auto f = Get<File>(handle, Kind::File);
    struct stat st;
    if (!f || fstat(f->fd, &st) != 0)
        return INVALID_FILE_SIZE;
    if (sizeHigh)
        *sizeHigh = static_cast<DWORD>(static_cast<uint64_t>(st.st_size) >> 32);
    SetLastError(ERROR_SUCCESS);
    return static_cast<DWORD>(st.st_size);
}

DWORD GetFileAttributesA(LPCSTR path) {
    bo1::win32::FileInfo info;
    if (!bo1::win32::StatPath(path, &info)) {
        SetErrnoError();
        return INVALID_FILE_ATTRIBUTES;
    }
    return info.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

BOOL CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES) {
    if (bo1::win32::MakeDirectory(path))
        return TRUE;
    SetErrnoError();
    return FALSE;
}

BOOL DeleteFileA(LPCSTR path) {
    if (bo1::win32::RemoveFile(path))
        return TRUE;
    SetErrnoError();
    return FALSE;
}

HANDLE FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data) {
    const std::string full = pattern ? pattern : "";
    const size_t slash = full.find_last_of("/\\");
    auto f = std::make_shared<Find>();
    f->directory = slash == std::string::npos ? std::string() : full.substr(0, slash + 1);
    const std::string mask = slash == std::string::npos ? full : full.substr(slash + 1);
    std::vector<std::string> all;
    if (!bo1::win32::ListPath(f->directory.c_str(), &all)) {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    for (const std::string& n : all)
        if (Matches(mask, n))
            f->names.push_back(n);
    if (!FillFindData(f.get(), data)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    return bo1::win32::Register(std::move(f));
}

BOOL FindNextFileA(HANDLE handle, LPWIN32_FIND_DATAA data) {
    auto f = Get<Find>(handle, Kind::Find);
    if (!f)
        return FALSE;
    Locker l(f->lock);
    return FillFindData(f.get(), data);
}

BOOL FindClose(HANDLE handle) { return Get<Find>(handle, Kind::Find) && bo1::win32::Unregister(handle); }

DWORD GetCurrentDirectoryA(DWORD size, char* buffer) {
    const size_t length = strlen(bo1::win32::kVirtualRoot);
    if (size <= length)
        return static_cast<DWORD>(length + 1);  // required size, as on Windows
    memcpy(buffer, bo1::win32::kVirtualRoot, length + 1);
    return static_cast<DWORD>(length);
}

DWORD GetModuleFileNameA(HMODULE module, char* buffer, DWORD size) {
    if (module) {
        SetLastError(ERROR_MOD_NOT_FOUND);
        return 0;
    }
    char path[64];
    const int n = snprintf(path, sizeof(path), "%s/BlackOps.exe", bo1::win32::kVirtualRoot);
    if (size == 0)
        return 0;
    snprintf(buffer, size, "%s", path);
    return static_cast<DWORD>(static_cast<DWORD>(n) < size ? n : size);
}
