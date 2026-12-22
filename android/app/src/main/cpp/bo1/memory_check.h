// Runs the engine's 64-bit memory scheme (src/universal/ptr32*) on the device: reserve the 4 GiB window, allocate
// from it and round-trip 32-bit pointers. This is the part of the asset loader that depends on the phone's kernel.
#pragma once

#include <string>

namespace bo1 {

// Returns a multi-line report; the first line starts with "RESULT: OK" or "RESULT: FAILED". Safe to call repeatedly.
std::string RunMemoryCheck();

}  // namespace bo1
