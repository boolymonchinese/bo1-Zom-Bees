#include "shader_cache.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace bo1 {

namespace {
constexpr char kMagic[4] = {'B', 'O', '1', 'S'};
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 4 + 4 + 8 + 8 + 8;

void putU32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
void putU64(uint8_t* p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t getU32(const uint8_t* p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}
uint64_t getU64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= static_cast<uint64_t>(p[i]) << (8 * i);
    return v;
}
}  // namespace

uint64_t Fnv1a64(const void* data, size_t len, uint64_t seed) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

ShaderCache::ShaderCache(std::string directory, uint64_t maxBytes) : dir_(std::move(directory)), maxBytes_(maxBytes) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
}

uint64_t ShaderCache::MakeKey(const void* data, size_t len, std::string_view salt) {
    uint64_t h = Fnv1a64(salt.data(), salt.size());
    return Fnv1a64(data, len, h);
}

std::string ShaderCache::pathFor(uint64_t key) const {
    char name[40];
    std::snprintf(name, sizeof(name), "%016llx.bin", static_cast<unsigned long long>(key));
    return (fs::path(dir_) / name).string();
}

bool ShaderCache::put(uint64_t key, const void* data, size_t len) {
    if (len == 0 || data == nullptr) return false;
    uint8_t header[kHeaderSize];
    std::memcpy(header, kMagic, 4);
    putU32(header + 4, kVersion);
    putU64(header + 8, key);
    putU64(header + 16, static_cast<uint64_t>(len));
    putU64(header + 24, Fnv1a64(data, len));

    std::string finalPath = pathFor(key);
    std::string tmpPath = finalPath + ".tmp";
    {
        std::ofstream f(tmpPath, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(header), static_cast<std::streamsize>(kHeaderSize));
        f.write(static_cast<const char*>(data), static_cast<std::streamsize>(len));
        f.flush();
        if (!f) {
            f.close();
            std::error_code ec;
            fs::remove(tmpPath, ec);
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmpPath, finalPath, ec);
    if (ec) {
        fs::remove(tmpPath, ec);
        return false;
    }
    return true;
}

bool ShaderCache::get(uint64_t key, std::vector<uint8_t>& out) {
    std::string path = pathFor(key);
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        counters_.misses++;
        return false;
    }
    uint8_t header[kHeaderSize];
    f.read(reinterpret_cast<char*>(header), static_cast<std::streamsize>(kHeaderSize));
    bool ok = f.gcount() == static_cast<std::streamsize>(kHeaderSize) && std::memcmp(header, kMagic, 4) == 0 &&
              getU32(header + 4) == kVersion && getU64(header + 8) == key;
    uint64_t size = ok ? getU64(header + 16) : 0;
    std::vector<uint8_t> payload;
    if (ok) {
        std::error_code ec;
        uint64_t fileSize = static_cast<uint64_t>(fs::file_size(path, ec));
        ok = !ec && fileSize == kHeaderSize + size && size > 0;
    }
    if (ok) {
        payload.resize(static_cast<size_t>(size));
        f.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(size));
        ok = f.gcount() == static_cast<std::streamsize>(size) && Fnv1a64(payload.data(), payload.size()) == getU64(header + 24);
    }
    f.close();
    if (!ok) {
        counters_.corrupt++;
        counters_.misses++;
        std::error_code ec;
        fs::remove(path, ec);
        return false;
    }
    counters_.hits++;
    out = std::move(payload);
    // Touch the file so trim() treats it as recently used.
    std::error_code ec;
    fs::last_write_time(path, fs::file_time_type::clock::now(), ec);
    return true;
}

bool ShaderCache::contains(uint64_t key) const {
    std::error_code ec;
    return fs::exists(pathFor(key), ec);
}

void ShaderCache::remove(uint64_t key) {
    std::error_code ec;
    fs::remove(pathFor(key), ec);
}

void ShaderCache::clear() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir_, ec)) {
        if (e.path().extension() == ".bin" || e.path().extension() == ".tmp") {
            std::error_code ec2;
            fs::remove(e.path(), ec2);
        }
    }
}

uint64_t ShaderCache::trim() {
    struct Item {
        fs::path path;
        fs::file_time_type time;
        uint64_t size;
    };
    std::vector<Item> items;
    uint64_t total = 0;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir_, ec)) {
        if (e.path().extension() != ".bin") continue;
        std::error_code ec2;
        uint64_t sz = static_cast<uint64_t>(e.file_size(ec2));
        if (ec2) continue;
        auto t = e.last_write_time(ec2);
        if (ec2) continue;
        items.push_back({e.path(), t, sz});
        total += sz;
    }
    if (total <= maxBytes_) return 0;
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.time < b.time; });
    uint64_t freed = 0;
    for (const Item& it : items) {
        if (total - freed <= maxBytes_) break;
        std::error_code ec3;
        if (fs::remove(it.path, ec3)) freed += it.size;
    }
    return freed;
}

ShaderCache::Stats ShaderCache::stats() const {
    Stats s = counters_;
    s.entries = 0;
    s.bytes = 0;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir_, ec)) {
        if (e.path().extension() != ".bin") continue;
        std::error_code ec2;
        uint64_t sz = static_cast<uint64_t>(e.file_size(ec2));
        if (ec2) continue;
        s.entries++;
        s.bytes += sz;
    }
    return s;
}

}  // namespace bo1
