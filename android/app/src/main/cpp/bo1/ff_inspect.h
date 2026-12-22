// Read-only check of a BO1 fastfile (.ff) using the layout the engine's loader expects, without the engine.
//
// Mirrors the start of src/database/db_file_load.cpp (DB_LoadXFileInternal) and db_load.cpp:
//   "IWffu100" | u32 version (473) | one zlib stream:
//   XFile { u32 size, externalSize, blockSize[7] }                        (36 bytes)
//   XAssetList { u32 stringCount, strings*, u32 assetCount, assets* }     (16 bytes)
//   u32 string pointer [stringCount], then a NUL-terminated string for every pointer equal to 0xFFFFFFFF
//   XAsset { u32 type, header* } [assetCount]
// All fields are 32-bit little-endian, which is exactly what the Ptr32 structs assume, so running this on real game
// files is a direct check of that assumption. Nothing is written and no asset contents are extracted.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace bo1 {

constexpr int kAssetTypeCount = 43;
extern const char* const kAssetTypeNames[kAssetTypeCount];

struct FastfileReport {
    bool ok = false;           // header, block table and asset list all parsed and were consistent
    std::string error;         // set when !ok
    std::string magic;
    uint32_t version = 0;
    uint32_t size = 0;
    uint32_t externalSize = 0;
    uint32_t blockSize[7] = {};
    uint32_t stringCount = 0;
    uint32_t inlineStrings = 0;
    uint32_t assetCount = 0;
    uint32_t typeHistogram[kAssetTypeCount] = {};
    uint32_t badTypes = 0;

    std::string toText() const;
};

// pread-style: returns bytes read (0 at end of file) or negative on error.
using FastfileReadFn = std::function<int64_t(void* buf, size_t count, int64_t offset)>;

FastfileReport InspectFastfile(const FastfileReadFn& read);

}  // namespace bo1
