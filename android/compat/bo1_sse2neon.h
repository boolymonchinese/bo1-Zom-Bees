// sse2neon, with its `#define __int64 int64_t` removed again. That macro turns the engine's `unsigned __int64` into
// `unsigned int64_t`, which is not a type. With -fms-extensions `__int64` is already a built-in 64-bit integer type.
#pragma once

#include "sse2neon.h"

#ifdef __int64
#undef __int64
#endif

// MMX intrinsics the engine's CPU skinning uses that sse2neon does not provide. __m64 is int64x1_t there.
#if !defined(_m_punpcklbw)
static inline __attribute__((always_inline)) __m64 _m_punpcklbw(__m64 a, __m64 b)
{
    return vreinterpret_s64_s8(vzip1_s8(vreinterpret_s8_s64(a), vreinterpret_s8_s64(b)));
}
#endif
static inline __attribute__((always_inline)) __m64 _mm_cvtsi32_si64(int a)
{
    return vreinterpret_s64_s32(vset_lane_s32(a, vdup_n_s32(0), 0));
}
static inline __attribute__((always_inline)) __m64 _m_punpcklwd(__m64 a, __m64 b)
{
    return vreinterpret_s64_s16(vzip1_s16(vreinterpret_s16_s64(a), vreinterpret_s16_s64(b)));
}
// packuswb: eight signed 16-bit values (a then b) to eight unsigned bytes, saturating.
static inline __attribute__((always_inline)) __m64 _m_packuswb(__m64 a, __m64 b)
{
    return vreinterpret_s64_u8(vqmovun_s16(vcombine_s16(vreinterpret_s16_s64(a), vreinterpret_s16_s64(b))));
}
static inline __attribute__((always_inline)) __m64 _mm_setzero_si64(void)
{
    return vdup_n_s64(0);
}
