// x86 intrinsic header redirect: sse2neon on ARM64, the real header elsewhere.
#pragma once
#if defined(__aarch64__) || defined(__arm__)
#include "bo1_sse2neon.h"
#else
#include_next <smmintrin.h>
#endif
