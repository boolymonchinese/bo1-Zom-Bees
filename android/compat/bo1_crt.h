// The Microsoft C runtime functions the engine calls, with MSVC behaviour (implemented in bo1/win32/crt.cpp).
// Like MSVC's default "invalid parameter handler", the *_s functions terminate the process on a buffer that is too
// small; _snprintf/_vsnprintf keep MSVC's "no terminator, return -1" truncation.
#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

typedef int errno_t;
typedef long long __time64_t;  // same type as MSVC, so engine "long long *" arguments match

#define _TRUNCATE ((size_t)-1)
#ifndef _countof
template <class T, size_t N>
constexpr size_t bo1_countof(T (&)[N]) { return N; }
#define _countof(a) bo1_countof(a)
#endif

int _snprintf(char* buffer, size_t count, const char* format, ...);
int _vsnprintf(char* buffer, size_t count, const char* format, va_list args);
int sprintf_s(char* buffer, size_t size, const char* format, ...);
int vsprintf_s(char* buffer, size_t size, const char* format, va_list args);
int _snprintf_s(char* buffer, size_t size, size_t count, const char* format, ...);
int _vsnprintf_s(char* buffer, size_t size, size_t count, const char* format, va_list args);
// Wide versions, with MSVC's meaning of %s (a wide string) and %S (a narrow one). wchar_t is 4 bytes here.
int _vsnwprintf_s(wchar_t* buffer, size_t size, size_t count, const wchar_t* format, va_list args);
int _snwprintf_s(wchar_t* buffer, size_t size, size_t count, const wchar_t* format, ...);

int _stricmp(const char* a, const char* b);
int _strnicmp(const char* a, const char* b, size_t n);
char* _strlwr(char* s);
char* _strupr(char* s);
char* _strdup(const char* s);
char* _itoa(int value, char* buffer, int radix);
char* _ltoa(int value, char* buffer, int radix);  // MSVC long is 32 bits
char* _i64toa(int64_t value, char* buffer, int radix);
int64_t _atoi64(const char* text);

errno_t strcpy_s(char* destination, size_t size, const char* source);
errno_t strncpy_s(char* destination, size_t size, const char* source, size_t count);
errno_t strcat_s(char* destination, size_t size, const char* source);
errno_t memcpy_s(void* destination, size_t size, const void* source, size_t count);

__time64_t _time64(__time64_t* out);
struct tm* _localtime64(const __time64_t* time);
struct tm* _gmtime64(const __time64_t* time);
char* _ctime64(const __time64_t* time);

// Windows paths (see bo1/win32/paths.h). Text mode does not translate CR LF.
FILE* bo1_fopen(const char* path, const char* mode);
errno_t fopen_s(FILE** file, const char* path, const char* mode);
int _mkdir(const char* path);
int _access(const char* path, int mode);

char* _getcwd(char* buffer, int size);
int _chdir(const char* path);  // the game directory is fixed: only the root itself is accepted

// <io.h> directory search. The handle is a small integer so that code keeping it in an `int` stays correct.
struct _finddata64i32_t {
    unsigned attrib;
    __time64_t time_create, time_access, time_write;
    unsigned int size;
    char name[260];
};
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_SUBDIR 0x10
#define _A_ARCH 0x20
intptr_t _findfirst64i32(const char* pattern, struct _finddata64i32_t* data);
int _findnext64i32(intptr_t handle, struct _finddata64i32_t* data);
int _findclose(intptr_t handle);

void* _aligned_malloc(size_t size, size_t alignment);
void _aligned_free(void* p);

#if !defined(__has_builtin) || !__has_builtin(_byteswap_ulong)
inline unsigned short _byteswap_ushort(unsigned short v) { return __builtin_bswap16(v); }
inline unsigned int _byteswap_ulong(unsigned int v) { return __builtin_bswap32(v); }
inline unsigned long long _byteswap_uint64(unsigned long long v) { return __builtin_bswap64(v); }
#endif

// MSVC's array overloads.
template <size_t N>
inline int sprintf_s(char (&buffer)[N], const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int n = vsprintf_s(buffer, N, format, args);
    va_end(args);
    return n;
}
template <size_t N>
inline int vsprintf_s(char (&buffer)[N], const char* format, va_list args) {
    return vsprintf_s(buffer, N, format, args);
}
template <size_t N>
inline errno_t strcpy_s(char (&destination)[N], const char* source) { return strcpy_s(destination, N, source); }
template <size_t N>
inline errno_t strcat_s(char (&destination)[N], const char* source) { return strcat_s(destination, N, source); }
template <size_t N>
inline errno_t strncpy_s(char (&destination)[N], const char* source, size_t count) {
    return strncpy_s(destination, N, source, count);
}
