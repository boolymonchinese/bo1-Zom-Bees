#include "ff_inspect.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include <zlib.h>

namespace bo1 {

// Same order as g_assetNames in src/database/db_assetnames.cpp (checked by android/tests/test_ff_inspect.cpp).
const char* const kAssetTypeNames[kAssetTypeCount] = {
    "xmodelpieces", "physpreset", "physconstraints", "destructibledef", "xanim", "xmodel", "material", "techset",
    "image", "sound", "sound_patch", "col_map_sp", "col_map_mp", "com_map", "game_map_sp", "game_map_mp",
    "map_ents", "gfx_map", "lightdef", "ui_map", "font", "menufile", "menu", "localize", "weapon", "weapondef",
    "weaponvariant", "snddriverglobals", "fx", "impactfx", "aitype", "mptype", "mpbody", "mphead", "character",
    "xmodelalias", "rawfile", "stringtable", "packindex", "xGlobals", "ddl", "glasses", "emblemset"};

namespace {

constexpr uint32_t kVersion = 473;
constexpr uint32_t kMaxStrings = 1u << 20;
constexpr uint32_t kMaxAssets = 1u << 20;
constexpr size_t kMaxStringLength = 1u << 16;

// Sequential reader over the zlib stream that starts at file offset 12.
class Inflater {
public:
    explicit Inflater(const FastfileReadFn& read) : read_(read), in_(64 * 1024), out_(64 * 1024) {
        std::memset(&z_, 0, sizeof z_);
        ok_ = inflateInit(&z_) == Z_OK;
    }
    ~Inflater() { inflateEnd(&z_); }

    bool get(void* dst, size_t n) {
        uint8_t* d = static_cast<uint8_t*>(dst);
        while (n) {
            if (pos_ == have_ && !refill()) return false;
            size_t take = have_ - pos_ < n ? have_ - pos_ : n;
            std::memcpy(d, out_.data() + pos_, take);
            pos_ += take;
            d += take;
            n -= take;
        }
        return true;
    }
    bool u32(uint32_t& v) {
        uint8_t b[4];
        if (!get(b, 4)) return false;
        v = uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
        return true;
    }
    bool skipString() {
        for (size_t i = 0; i < kMaxStringLength; ++i) {
            char c;
            if (!get(&c, 1)) return false;
            if (!c) return true;
        }
        error_ = "a script string is not terminated";
        return false;
    }
    std::string error() const { return error_.empty() ? "unexpected end of data" : error_; }

private:
    bool refill() {
        if (!ok_ || end_) return false;
        pos_ = have_ = 0;
        z_.next_out = out_.data();
        z_.avail_out = static_cast<uInt>(out_.size());
        while (z_.avail_out == out_.size()) {
            if (z_.avail_in == 0) {
                int64_t n = read_(in_.data(), in_.size(), filePos_);
                if (n <= 0) {
                    error_ = n < 0 ? "read error" : "file is truncated";
                    return false;
                }
                filePos_ += n;
                z_.next_in = in_.data();
                z_.avail_in = static_cast<uInt>(n);
            }
            int rc = inflate(&z_, Z_NO_FLUSH);
            if (rc == Z_STREAM_END) {
                end_ = true;
                break;
            }
            if (rc != Z_OK) {
                error_ = "compressed data is corrupt (zlib error " + std::to_string(rc) + ")";
                ok_ = false;
                return false;
            }
        }
        have_ = out_.size() - z_.avail_out;
        return have_ > 0;
    }

    const FastfileReadFn& read_;
    std::vector<uint8_t> in_, out_;
    z_stream z_;
    int64_t filePos_ = 12;
    size_t pos_ = 0, have_ = 0;
    bool ok_ = false, end_ = false;
    std::string error_;
};

}  // namespace

FastfileReport InspectFastfile(const FastfileReadFn& read) {
    FastfileReport r;
    uint8_t head[12];
    if (read(head, sizeof head, 0) != static_cast<int64_t>(sizeof head)) {
        r.error = "file is shorter than a fastfile header";
        return r;
    }
    r.magic.assign(reinterpret_cast<const char*>(head), 8);
    for (char& c : r.magic)
        if (c < 32 || c > 126) c = '?';
    r.version = uint32_t(head[8]) | uint32_t(head[9]) << 8 | uint32_t(head[10]) << 16 | uint32_t(head[11]) << 24;
    if (std::memcmp(head, "IWff0100", 8) == 0) {
        r.error = "signed fastfile (IWff0100): the engine rejects these (\"authenticated file not supported\")";
        return r;
    }
    if (std::memcmp(head, "IWffu100", 8) != 0) {
        r.error = "not a fastfile (magic is '" + r.magic + "')";
        return r;
    }
    if (r.version != kVersion) {
        r.error = "fastfile version " + std::to_string(r.version) + ", the engine needs " + std::to_string(kVersion) +
                  " (PC Black Ops)";
        return r;
    }

    Inflater in(read);
    auto fail = [&](const char* what) {
        r.error = std::string(what) + ": " + in.error();
        return r;
    };
    if (!in.u32(r.size) || !in.u32(r.externalSize)) return fail("XFile header");
    for (uint32_t& b : r.blockSize)
        if (!in.u32(b)) return fail("XFile header");

    uint32_t stringsPtr = 0, assetsPtr = 0;
    if (!in.u32(r.stringCount) || !in.u32(stringsPtr) || !in.u32(r.assetCount) || !in.u32(assetsPtr))
        return fail("asset list");
    if (r.stringCount > kMaxStrings || r.assetCount > kMaxAssets) {
        r.error = "implausible counts (strings " + std::to_string(r.stringCount) + ", assets " +
                  std::to_string(r.assetCount) + ")";
        return r;
    }

    if (stringsPtr) {
        std::vector<uint32_t> ptrs(r.stringCount);
        for (uint32_t& p : ptrs)
            if (!in.u32(p)) return fail("script string table");
        for (uint32_t p : ptrs) {
            if (p != 0xFFFFFFFFu) continue;
            if (!in.skipString()) return fail("script strings");
            ++r.inlineStrings;
        }
    }
    if (assetsPtr) {
        for (uint32_t i = 0; i < r.assetCount; ++i) {
            uint32_t type = 0, header = 0;
            if (!in.u32(type) || !in.u32(header)) return fail("asset table");
            if (type < static_cast<uint32_t>(kAssetTypeCount))
                ++r.typeHistogram[type];
            else
                ++r.badTypes;
        }
    }
    if (r.badTypes) {
        r.error = std::to_string(r.badTypes) + " assets have an unknown type: the layout assumption does not hold for this file";
        return r;
    }
    r.ok = true;
    return r;
}

std::string FastfileReport::toText() const {
    std::string s;
    char line[160];
    std::snprintf(line, sizeof line, "magic: %s, version: %u\n", magic.c_str(), version);
    s += line;
    if (!error.empty()) s += "RESULT: FAILED - " + error + "\n";
    if (size) {
        std::snprintf(line, sizeof line, "size: %u, external: %u\n", size, externalSize);
        s += line;
        unsigned long long total = 0;
        s += "block sizes:";
        for (uint32_t b : blockSize) {
            std::snprintf(line, sizeof line, " %u", b);
            s += line;
            total += b;
        }
        std::snprintf(line, sizeof line, "\nmemory for blocks: %.1f MiB\n", static_cast<double>(total) / 1048576.0);
        s += line;
        std::snprintf(line, sizeof line, "script strings: %u (%u stored in file), assets: %u\n", stringCount, inlineStrings,
                      assetCount);
        s += line;
        for (int i = 0; i < kAssetTypeCount; ++i) {
            if (!typeHistogram[i]) continue;
            std::snprintf(line, sizeof line, "  %-18s %u\n", kAssetTypeNames[i], typeHistogram[i]);
            s += line;
        }
    }
    if (ok) s += "RESULT: OK - header and asset table match the expected 32-bit layout\n";
    return s;
}

}  // namespace bo1
