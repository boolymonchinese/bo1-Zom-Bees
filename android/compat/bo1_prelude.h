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

// MSVC `long` is 32 bits (see the header).
#include <universal/bo1_types.h>

// Win32 types/functions and the MSVC intrinsics the decompiled code expects to find without including them.
// libstdc++'s <math.h> wrapper does `using std::lerp;` (C++20) which conflicts with the engine's `double lerp(float,float,float)`
// (r_scene.h). MSVC's headers don't. Rename the engine's symbol after the standard headers are in.
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

// Winsock-style types come from windows.h on MSVC; the engine includes none of them explicitly.
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define lerp bo1_lerp

#include "Windows.h"
#include "intrin.h"
// MSVC declares these in <stdio.h>/<string.h>/<stdlib.h>/<io.h>.
#include "bo1_crt.h"
