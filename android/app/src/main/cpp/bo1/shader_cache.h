// On-disk cache for compiled/translated GPU blobs (Vulkan pipeline cache data, SPIR-V produced from the game's
// D3D9 shader bytecode, GLSL program binaries). Keys are 64-bit hashes; the cache salt should include the GPU
// renderer string and driver version so that a driver update invalidates old entries.
//
// File layout: [magic "BO1S"][u32 version][u64 key][u64 payload size][u64 FNV-1a of payload][payload]
// Writes go to a temp file and are renamed into place, so a crash never leaves a half-written entry visible.
// A corrupt entry is deleted on read and reported as a miss.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bo1 {

uint64_t Fnv1a64(const void* data, size_t len, uint64_t seed = 0xcbf29ce484222325ULL);

class ShaderCache {
public:
    explicit ShaderCache(std::string directory, uint64_t maxBytes = 256ull * 1024 * 1024);

    // Key from content plus a salt (e.g. GPU renderer + driver version).
    static uint64_t MakeKey(const void* data, size_t len, std::string_view salt);

    bool put(uint64_t key, const void* data, size_t len);
    bool get(uint64_t key, std::vector<uint8_t>& out);
    bool contains(uint64_t key) const;
    void remove(uint64_t key);
    void clear();

    // Deletes the least recently modified entries until the total size is <= maxBytes. Returns bytes freed.
    uint64_t trim();

    struct Stats {
        uint64_t entries = 0;
        uint64_t bytes = 0;
        uint64_t hits = 0;
        uint64_t misses = 0;
        uint64_t corrupt = 0;
    };
    Stats stats() const;

    void setMaxBytes(uint64_t maxBytes) { maxBytes_ = maxBytes; }
    const std::string& directory() const { return dir_; }

private:
    std::string pathFor(uint64_t key) const;
    std::string dir_;
    uint64_t maxBytes_;
    mutable Stats counters_;
};

}  // namespace bo1
