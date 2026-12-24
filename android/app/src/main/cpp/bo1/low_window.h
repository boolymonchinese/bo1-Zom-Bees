// Can the engine live below 4 GiB on this device?
//
// The decompiled engine keeps addresses in 32-bit integers ((unsigned int)pointer arithmetic, size/offset tables).
// That is only lossless if its code, static data, heap and thread stacks all have addresses under 4 GiB. Android
// has no setting for that: a block has to be reserved there, the engine library loaded into it
// (android_dlopen_ext, ANDROID_DLEXT_RESERVED_ADDRESS) and its allocator and stacks placed in the rest.
// RunLowWindowCheck() tries exactly those steps and reports what the device allowed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bo1 {

struct Gap {
    uintptr_t begin, end;
    size_t size() const { return end - begin; }
};

// Unmapped ranges of [floor, 4 GiB) according to the text of /proc/<pid>/maps (ascending).
std::vector<Gap> FreeBelow4G(const std::string& maps, uintptr_t floor = 0x10000);

// Reserves (no access, no memory used) the largest block it can below 4 GiB that is at least `minimum` bytes.
// Returns its address and stores the size, or returns 0.
uintptr_t ReserveLowWindow(size_t minimum, size_t* size);
void ReleaseLowWindow(uintptr_t base, size_t size);

// Text for the Diagnostics screen. `probeLibrary` is a small .so to load into the block (Android only).
std::string RunLowWindowCheck(const char* probeLibrary);

}  // namespace bo1
