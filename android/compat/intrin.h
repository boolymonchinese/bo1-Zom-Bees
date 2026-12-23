// MSVC <intrin.h> replacement for the Android (ARM64) build.
//
// clang with -fms-extensions already provides the MSVC intrinsics as compiler builtins (_Interlocked*, _BitScan*,
// _byteswap_*, _rotl, __debugbreak, _ReadWriteBarrier ...), so they are NOT redefined here. This header adds only
// what is still missing:
//   * SSE/SSE2/SSSE3/SSE4.1 intrinsics on ARM64 -> sse2neon (a NEON implementation of the same API)
//   * Win32 names for the interlocked builtins (InterlockedIncrement -> _InterlockedIncrement ...)
//   * MemoryBarrier, __rdtsc on ARM64
#pragma once

#include <stdint.h>
#include <stddef.h>

#if defined(__aarch64__) || defined(__arm__)
#include "bo1_sse2neon.h"
#else
#include_next <immintrin.h>
#endif

#ifdef __cplusplus

#define InterlockedExchangeAdd _InterlockedExchangeAdd
#define InterlockedExchange _InterlockedExchange
#define InterlockedIncrement _InterlockedIncrement
#define InterlockedDecrement _InterlockedDecrement
#define InterlockedCompareExchange _InterlockedCompareExchange
#define InterlockedCompareExchange64 _InterlockedCompareExchange64
#define InterlockedOr _InterlockedOr
#define InterlockedAnd _InterlockedAnd
#define InterlockedXor _InterlockedXor

static inline void MemoryBarrier() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

#if !defined(__x86_64__) && !defined(__i386__)
// Time stamp counter. On ARM64 this is the generic timer (cntvct_el0), which ticks at cntfrq_el0 (typically
// 19.2 MHz), NOT at the CPU clock. Code that treats it as CPU cycles must scale with __rdtsc_hz().
static inline uint64_t __rdtsc()
{
    uint64_t v;
    __asm__ __volatile__("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
}
static inline uint64_t __rdtsc_hz()
{
    uint64_t f;
    __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(f));
    return f;
}
#endif

#endif
