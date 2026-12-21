// MSVC <intrin.h> replacement for the Android (ARM64) build.
//  * SSE/SSE2/SSSE3/SSE4.1 intrinsics -> sse2neon (NEON implementation of the same API).
//  * Interlocked*/barriers/bit-scan/rdtsc/__debugbreak -> compiler builtins.
// Note: Windows `long` is 32-bit. The *_Interlocked* functions here therefore take `volatile long *` like the
// MSVC prototypes (so existing engine code compiles), but operate on the low 32 bits only when the engine
// passes a 32-bit variable. Engine variables of type `long` in shared structs must be converted to int32_t
// (tools/android/ -> see docs/ANDROID_PORT_STATUS.md "long").
#pragma once

#include <stdint.h>
#include <stddef.h>

#if defined(__aarch64__) || defined(__arm__)
#include "sse2neon.h"
#else
#include_next <immintrin.h>
#endif

#ifdef __cplusplus
extern "C++" {

#define __debugbreak() __builtin_trap()
#define DebugBreak() __builtin_trap()

// --- 32-bit interlocked ops. `long` in engine code is a 32-bit quantity on MSVC; accept int32_t and long* both. ---
static inline int32_t _InterlockedExchangeAdd(volatile int32_t *p, int32_t v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
static inline int32_t _InterlockedExchange(volatile int32_t *p, int32_t v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline int32_t _InterlockedIncrement(volatile int32_t *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline int32_t _InterlockedDecrement(volatile int32_t *p) { return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline int32_t _InterlockedOr(volatile int32_t *p, int32_t v) { return __atomic_fetch_or(p, v, __ATOMIC_SEQ_CST); }
static inline int32_t _InterlockedAnd(volatile int32_t *p, int32_t v) { return __atomic_fetch_and(p, v, __ATOMIC_SEQ_CST); }
static inline int32_t _InterlockedXor(volatile int32_t *p, int32_t v) { return __atomic_fetch_xor(p, v, __ATOMIC_SEQ_CST); }
// MSVC: _InterlockedCompareExchange(dest, exchange, comparand) returns the initial value of *dest.
static inline int32_t _InterlockedCompareExchange(volatile int32_t *p, int32_t exchange, int32_t comparand)
{
    __atomic_compare_exchange_n(p, &comparand, exchange, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comparand;
}
static inline int64_t _InterlockedCompareExchange64(volatile int64_t *p, int64_t exchange, int64_t comparand)
{
    __atomic_compare_exchange_n(p, &comparand, exchange, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return comparand;
}
static inline int64_t _InterlockedExchange64(volatile int64_t *p, int64_t v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline int64_t _InterlockedExchangeAdd64(volatile int64_t *p, int64_t v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
static inline int64_t _InterlockedIncrement64(volatile int64_t *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }

// The Win32 (non-underscore) names are the same operations.
#define InterlockedExchangeAdd _InterlockedExchangeAdd
#define InterlockedExchange _InterlockedExchange
#define InterlockedIncrement _InterlockedIncrement
#define InterlockedDecrement _InterlockedDecrement
#define InterlockedCompareExchange _InterlockedCompareExchange
#define InterlockedCompareExchange64 _InterlockedCompareExchange64
#define InterlockedOr _InterlockedOr
#define InterlockedAnd _InterlockedAnd

// `long*` overloads: on LP64 `long` is 8 bytes, so a long* must NOT be treated as an int32_t*. Fail loudly instead
// of corrupting memory: any engine code still passing `long*` has to be changed to int32_t (see status doc).
template <class T> int32_t _InterlockedExchangeAdd(T *, int32_t) = delete;

static inline void _ReadWriteBarrier() { __asm__ __volatile__("" ::: "memory"); }
static inline void _ReadBarrier() { __asm__ __volatile__("" ::: "memory"); }
static inline void _WriteBarrier() { __asm__ __volatile__("" ::: "memory"); }
static inline void MemoryBarrier() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

// Bit scans: return 0 if the mask is zero, else 1 and the index in *index.
static inline unsigned char _BitScanForward(uint32_t *index, uint32_t mask)
{
    if (!mask) return 0;
    *index = (uint32_t)__builtin_ctz(mask);
    return 1;
}
static inline unsigned char _BitScanReverse(uint32_t *index, uint32_t mask)
{
    if (!mask) return 0;
    *index = 31u - (uint32_t)__builtin_clz(mask);
    return 1;
}
static inline uint16_t _byteswap_ushort(uint16_t v) { return __builtin_bswap16(v); }
static inline uint32_t _byteswap_ulong(uint32_t v) { return __builtin_bswap32(v); }
static inline uint64_t _byteswap_uint64(uint64_t v) { return __builtin_bswap64(v); }
static inline uint32_t _rotl(uint32_t v, int s) { return (v << (s & 31)) | (v >> ((32 - s) & 31)); }
static inline uint32_t _rotr(uint32_t v, int s) { return (v >> (s & 31)) | (v << ((32 - s) & 31)); }

// Time stamp counter. On ARM64 this is the generic timer (cntvct_el0), which ticks at cntfrq_el0 (typically
// 19.2 MHz), not at the CPU clock. Engine code that treats it as CPU cycles must use __rdtsc_hz() instead.
static inline uint64_t __rdtsc()
{
#if defined(__aarch64__)
    uint64_t v;
    __asm__ __volatile__("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
#else
    return __builtin_ia32_rdtsc();
#endif
}
static inline uint64_t __rdtsc_hz()
{
#if defined(__aarch64__)
    uint64_t f;
    __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(f));
    return f;
#else
    return 0;
#endif
}

} // extern "C++"
#endif
