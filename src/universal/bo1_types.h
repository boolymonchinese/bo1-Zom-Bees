// bo1_long / bo1_ulong: MSVC's 32-bit `long`, on every compiler.
//
// The game was decompiled from a 32-bit MSVC build, where `long` is 4 bytes. On Android (LP64) it is 8, which would
// change structure layouts and make the engine's `(volatile long *)&someInt` Interlocked casts write past the
// variable. Engine code therefore says bo1_long (see tools/android/long_convert.py).
//
// Force-included by both builds: /FI in CMakeLists.txt for MSVC, android/compat/bo1_prelude.h for Android.
#pragma once

#if defined(__SIZEOF_LONG__) && __SIZEOF_LONG__ == 8
typedef int bo1_long;
typedef unsigned int bo1_ulong;
#else
typedef long bo1_long; /* MSVC and every ILP32 target: exactly the original type */
typedef unsigned long bo1_ulong;
#endif

#ifdef __cplusplus
static_assert(sizeof(bo1_long) == 4 && sizeof(bo1_ulong) == 4, "bo1_long must be 32 bits");
#endif
