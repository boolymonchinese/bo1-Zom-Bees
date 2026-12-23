// sse2neon, with its `#define __int64 int64_t` removed again. That macro turns the engine's `unsigned __int64` into
// `unsigned int64_t`, which is not a type. With -fms-extensions `__int64` is already a built-in 64-bit integer type.
#pragma once

#include "sse2neon.h"

#ifdef __int64
#undef __int64
#endif
