#include <bo1_crt.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <map>
#include <mutex>
#include <string>
#include <wchar.h>

#include "internal.h"
#include "paths.h"

namespace {

[[noreturn]] void InvalidParameter(const char* function) {
    char line[128];
    snprintf(line, sizeof(line), "%s: invalid parameter (buffer too small or null)", function);
    bo1::win32::DebugLog(2, line);
    abort();
}

int Fold(char c) { return tolower(static_cast<unsigned char>(c)); }

char* ToText(uint64_t magnitude, bool negative, char* buffer, int radix) {
    if (radix < 2 || radix > 36)
        InvalidParameter("_itoa");
    char digits[65];
    int n = 0;
    do {
        digits[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[magnitude % radix];
        magnitude /= radix;
    } while (magnitude);
    char* out = buffer;
    if (negative)
        *out++ = '-';
    while (n)
        *out++ = digits[--n];
    *out = '\0';
    return buffer;
}

thread_local tm t_tm;

}  // namespace

int _vsnprintf(char* buffer, size_t count, const char* format, va_list args) {
    va_list again;
    va_copy(again, args);
    const int needed = vsnprintf(buffer, buffer ? count : 0, format, args);
    int result = needed;
    if (needed >= 0 && buffer && static_cast<size_t>(needed) >= count) {
        // C99 wrote count-1 characters and a terminator; MSVC writes `count` characters and no terminator.
        if (count > 0) {
            std::string full(static_cast<size_t>(needed) + 1, '\0');
            vsnprintf(&full[0], full.size(), format, again);
            memcpy(buffer, full.data(), count);
        }
        result = static_cast<size_t>(needed) == count ? needed : -1;
    }
    va_end(again);
    return result;
}

int _snprintf(char* buffer, size_t count, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int n = _vsnprintf(buffer, count, format, args);
    va_end(args);
    return n;
}

int vsprintf_s(char* buffer, size_t size, const char* format, va_list args) {
    if (!buffer || !size || !format)
        InvalidParameter("sprintf_s");
    const int n = vsnprintf(buffer, size, format, args);
    if (n < 0 || static_cast<size_t>(n) >= size) {
        buffer[0] = '\0';
        InvalidParameter("sprintf_s");
    }
    return n;
}

int sprintf_s(char* buffer, size_t size, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int n = vsprintf_s(buffer, size, format, args);
    va_end(args);
    return n;
}

int _vsnprintf_s(char* buffer, size_t size, size_t count, const char* format, va_list args) {
    if (!buffer || !size || !format)
        InvalidParameter("_vsnprintf_s");
    const size_t limit = count < size ? count + 1 : size;  // characters plus terminator
    const int n = vsnprintf(buffer, limit, format, args);
    if (n < 0) {
        buffer[0] = '\0';
        return -1;
    }
    if (static_cast<size_t>(n) < limit)
        return n;
    if (count == _TRUNCATE || count < size)
        return -1;  // truncation was asked for; the buffer is terminated
    buffer[0] = '\0';
    InvalidParameter("_vsnprintf_s");
}

int _snprintf_s(char* buffer, size_t size, size_t count, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int n = _vsnprintf_s(buffer, size, count, format, args);
    va_end(args);
    return n;
}

int _stricmp(const char* a, const char* b) {
    while (*a && Fold(*a) == Fold(*b))
        ++a, ++b;
    return Fold(*a) - Fold(*b);
}

int _strnicmp(const char* a, const char* b, size_t n) {
    for (; n; --n, ++a, ++b) {
        if (Fold(*a) != Fold(*b) || !*a)
            return Fold(*a) - Fold(*b);
    }
    return 0;
}

char* _strlwr(char* s) {
    for (char* p = s; *p; ++p)
        *p = static_cast<char>(tolower(static_cast<unsigned char>(*p)));
    return s;
}

char* _strupr(char* s) {
    for (char* p = s; *p; ++p)
        *p = static_cast<char>(toupper(static_cast<unsigned char>(*p)));
    return s;
}

char* _strdup(const char* s) { return strdup(s); }

char* _itoa(int value, char* buffer, int radix) {
    // MSVC: a minus sign only in base 10; other bases show the two's complement bit pattern.
    const bool negative = radix == 10 && value < 0;
    const uint64_t magnitude = negative ? static_cast<uint64_t>(-static_cast<int64_t>(value))
                                        : static_cast<uint64_t>(static_cast<uint32_t>(value));
    return ToText(magnitude, negative, buffer, radix);
}

char* _ltoa(int value, char* buffer, int radix) { return _itoa(value, buffer, radix); }
int64_t _atoi64(const char* text) { return strtoll(text, nullptr, 10); }

char* _i64toa(int64_t value, char* buffer, int radix) {
    const bool negative = radix == 10 && value < 0;
    const uint64_t magnitude = negative ? 0 - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
    return ToText(magnitude, negative, buffer, radix);
}

errno_t strcpy_s(char* destination, size_t size, const char* source) {
    if (!destination || !size || !source)
        InvalidParameter("strcpy_s");
    const size_t n = strlen(source);
    if (n >= size) {
        destination[0] = '\0';
        InvalidParameter("strcpy_s");
    }
    memcpy(destination, source, n + 1);
    return 0;
}

errno_t strncpy_s(char* destination, size_t size, const char* source, size_t count) {
    if (!destination || !size || !source)
        InvalidParameter("strncpy_s");
    size_t n = count == _TRUNCATE ? strlen(source) : strnlen(source, count);
    if (n >= size) {
        if (count != _TRUNCATE) {
            destination[0] = '\0';
            InvalidParameter("strncpy_s");
        }
        n = size - 1;
        memcpy(destination, source, n);
        destination[n] = '\0';
        return 80;  // STRUNCATE
    }
    memcpy(destination, source, n);
    destination[n] = '\0';
    return 0;
}

errno_t strcat_s(char* destination, size_t size, const char* source) {
    if (!destination || !size || !source)
        InvalidParameter("strcat_s");
    const size_t used = strnlen(destination, size);
    if (used >= size)
        InvalidParameter("strcat_s");
    return strcpy_s(destination + used, size - used, source);
}

errno_t memcpy_s(void* destination, size_t size, const void* source, size_t count) {
    if (count == 0)
        return 0;
    if (!destination || !source || count > size)
        InvalidParameter("memcpy_s");
    memcpy(destination, source, count);
    return 0;
}

__time64_t _time64(__time64_t* out) {
    const __time64_t now = static_cast<__time64_t>(time(nullptr));
    if (out)
        *out = now;
    return now;
}

struct tm* _localtime64(const __time64_t* when) {
    const time_t t = static_cast<time_t>(*when);
    return localtime_r(&t, &t_tm);
}

struct tm* _gmtime64(const __time64_t* when) {
    const time_t t = static_cast<time_t>(*when);
    return gmtime_r(&t, &t_tm);
}

char* _ctime64(const __time64_t* when) {
    static thread_local char text[32];  // ctime_r needs 26
    const time_t t = static_cast<time_t>(*when);
    return ctime_r(&t, text);
}

int _vsnwprintf_s(wchar_t* buffer, size_t size, size_t count, const wchar_t* format, va_list args) {
    if (!buffer || !size || !format)
        return -1;
    // MSVC: %s takes a wide string and %S a narrow one in wide formats; POSIX: %ls and %s.
    std::wstring posix;
    for (const wchar_t* p = format; *p;) {
        if (*p != L'%') {
            posix += *p++;
            continue;
        }
        posix += *p++;
        while (*p && wcschr(L"-+ #0123456789.*", *p))
            posix += *p++;
        if (*p == L's')
            posix += L"ls", ++p;
        else if (*p == L'S')
            posix += L"s", ++p;
        else if (*p)
            posix += *p++;
    }
    const size_t limit = count == _TRUNCATE || count >= size ? size : count + 1;
    const int n = vswprintf(buffer, limit, posix.c_str(), args);
    if (n < 0)
        buffer[limit - 1] = 0;  // truncated
    return n < 0 ? -1 : n;
}

int _snwprintf_s(wchar_t* buffer, size_t size, size_t count, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    const int n = _vsnwprintf_s(buffer, size, count, format, args);
    va_end(args);
    return n;
}

FILE* bo1_fopen(const char* path, const char* mode) {
    if (!path || !mode || !*mode) {
        errno = EINVAL;
        return nullptr;
    }
    const bool plus = strchr(mode, '+') != nullptr;
    int flags;
    const char* stream;
    switch (mode[0]) {
        case 'r':
            flags = plus ? O_RDWR : O_RDONLY;
            stream = plus ? "r+b" : "rb";
            break;
        case 'w':
            flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
            stream = plus ? "w+b" : "wb";
            break;
        case 'a':
            flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
            stream = plus ? "a+b" : "ab";
            break;
        default: errno = EINVAL; return nullptr;
    }
    if (strchr(mode, 'x'))
        flags |= O_EXCL;
    const int fd = bo1::win32::OpenPath(path, flags);
    if (fd < 0)
        return nullptr;
    FILE* f = fdopen(fd, stream);
    if (!f)
        close(fd);
    return f;
}

errno_t fopen_s(FILE** file, const char* path, const char* mode) {
    if (!file)
        InvalidParameter("fopen_s");
    *file = bo1_fopen(path, mode);
    return *file ? 0 : errno;
}

int _mkdir(const char* path) { return bo1::win32::MakeDirectory(path) ? 0 : -1; }

int _access(const char* path, int mode) {
    bo1::win32::FileInfo info;
    (void)mode;  // every file the game can see is readable, and writing copies game files into the writable layer
    return bo1::win32::StatPath(path, &info) ? 0 : -1;
}

char* _getcwd(char* buffer, int size) {
    const size_t length = strlen(bo1::win32::kVirtualRoot);
    if (!buffer || size <= static_cast<int>(length)) {
        errno = ERANGE;
        return nullptr;
    }
    memcpy(buffer, bo1::win32::kVirtualRoot, length + 1);
    return buffer;
}

int _chdir(const char* path) {
    if (path && strcmp(path, bo1::win32::kVirtualRoot) == 0)
        return 0;
    errno = ENOENT;
    return -1;
}

namespace {
std::mutex g_findLock;
std::map<intptr_t, HANDLE> g_finds;
intptr_t g_nextFind = 1;

void Convert(const WIN32_FIND_DATAA& from, _finddata64i32_t* to) {
    memset(to, 0, sizeof(*to));
    to->attrib = (from.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? _A_SUBDIR : _A_NORMAL;
    to->size = from.nFileSizeLow;
    snprintf(to->name, sizeof(to->name), "%s", from.cFileName);
}
}  // namespace

intptr_t _findfirst64i32(const char* pattern, _finddata64i32_t* data) {
    WIN32_FIND_DATAA found;
    const HANDLE h = FindFirstFileA(pattern, &found);
    if (h == INVALID_HANDLE_VALUE) {
        errno = ENOENT;
        return -1;
    }
    Convert(found, data);
    std::lock_guard<std::mutex> g(g_findLock);
    g_finds[g_nextFind] = h;
    return g_nextFind++;
}

int _findnext64i32(intptr_t handle, _finddata64i32_t* data) {
    std::lock_guard<std::mutex> g(g_findLock);
    auto it = g_finds.find(handle);
    WIN32_FIND_DATAA found;
    if (it == g_finds.end() || !FindNextFileA(it->second, &found)) {
        errno = ENOENT;
        return -1;
    }
    Convert(found, data);
    return 0;
}

int _findclose(intptr_t handle) {
    std::lock_guard<std::mutex> g(g_findLock);
    auto it = g_finds.find(handle);
    if (it == g_finds.end()) {
        errno = EINVAL;
        return -1;
    }
    FindClose(it->second);
    g_finds.erase(it);
    return 0;
}

void* _aligned_malloc(size_t size, size_t alignment) {
    if (!alignment || (alignment & (alignment - 1))) {
        errno = EINVAL;
        return nullptr;
    }
    void* p = nullptr;
    if (alignment < sizeof(void*))
        alignment = sizeof(void*);
    return posix_memalign(&p, alignment, size ? size : 1) == 0 ? p : nullptr;
}

void _aligned_free(void* p) { free(p); }
