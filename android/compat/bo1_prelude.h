// Force-included (-include) into every engine translation unit of the Android build.
// Purpose: absorb MSVC/Windows-isms that would otherwise need edits in ~1,000 files. Anything that is a real
// behaviour change belongs in bo1_win32_api.h or in the engine source itself, not here.
#pragma once

#ifdef __cplusplus
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <ctime>
#include <cctype>
#include <climits>
#include <cfloat>
#include <cwchar>
#include <cassert>
#include <new>
#include <algorithm>
#include <utility>
#include <type_traits>
#endif

// bionic/glibc declare `long random(void)` in <stdlib.h>; the engine defines `double random()` (com_math.h).
// Rename the engine's symbol so both can coexist. Must come after the system headers above.
#define random bo1_random
