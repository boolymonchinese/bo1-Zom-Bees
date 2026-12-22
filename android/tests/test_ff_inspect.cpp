// Fastfile inspector tests on synthetic files (no game data), plus a check that its asset-name table matches the engine.
#include "test.h"

#include <bo1/ff_inspect.h>

#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <zlib.h>

using namespace bo1;

static void put32(std::vector<uint8_t>& v, uint32_t x)
{
    for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i)));
}

struct Spec
{
    std::string magic = "IWffu100";
    uint32_t version = 473;
    uint32_t stringCount = 3;
    std::vector<uint32_t> types = {24, 24, 36};   // two weapons, one rawfile
    size_t truncateTo = 0;
    bool corrupt = false;
};

static std::vector<uint8_t> Build(const Spec& s)
{
    std::vector<uint8_t> body;
    put32(body, 1234); put32(body, 99);                       // size, externalSize
    for (int i = 0; i < 7; ++i) put32(body, 1024u * (i + 1));  // blocks
    put32(body, s.stringCount);
    put32(body, 0xFFFFFFFFu);                                  // strings follow
    put32(body, uint32_t(s.types.size()));
    put32(body, 0xFFFFFFFFu);                                  // assets follow
    for (uint32_t i = 0; i < s.stringCount; ++i) put32(body, i == 0 ? 0u : 0xFFFFFFFFu);
    for (uint32_t i = 1; i < s.stringCount; ++i)
    {
        std::string str = "string_" + std::to_string(i);
        body.insert(body.end(), str.begin(), str.end());
        body.push_back(0);
    }
    for (uint32_t t : s.types) { put32(body, t); put32(body, 0xFFFFFFFFu); }
    body.insert(body.end(), 5000, 0xAB);                       // asset bodies (ignored)

    std::vector<uint8_t> file(s.magic.begin(), s.magic.end());
    put32(file, s.version);
    uLongf n = compressBound(body.size());
    std::vector<uint8_t> comp(n);
    CHECK(compress2(comp.data(), &n, body.data(), body.size(), 9) == Z_OK);
    comp.resize(n);
    if (s.corrupt) for (size_t i = 2; i < comp.size(); ++i) comp[i] ^= 0x5A;
    file.insert(file.end(), comp.begin(), comp.end());
    if (s.truncateTo) file.resize(s.truncateTo);
    return file;
}

static FastfileReport Run(const std::vector<uint8_t>& file, size_t maxChunk = 0)
{
    return InspectFastfile([&](void* buf, size_t count, int64_t off) -> int64_t {
        if (off >= int64_t(file.size())) return 0;
        size_t n = std::min(count, file.size() - size_t(off));
        if (maxChunk && n > maxChunk && off >= 12) n = maxChunk;     // short reads are legal
        std::memcpy(buf, file.data() + off, n);
        return int64_t(n);
    });
}

static void test_valid()
{
    FastfileReport r = Run(Build(Spec()));
    CHECK(r.ok);
    CHECK(r.error.empty());
    CHECK_EQ(r.version, 473u);
    CHECK_EQ(r.size, 1234u);
    CHECK_EQ(r.externalSize, 99u);
    CHECK_EQ(r.blockSize[6], 7168u);
    CHECK_EQ(r.stringCount, 3u);
    CHECK_EQ(r.inlineStrings, 2u);
    CHECK_EQ(r.assetCount, 3u);
    CHECK_EQ(r.typeHistogram[24], 2u);
    CHECK_EQ(r.typeHistogram[36], 1u);
    CHECK(r.toText().find("RESULT: OK") != std::string::npos);
    CHECK(r.toText().find("weapon") != std::string::npos);
    CHECK(Run(Build(Spec()), 7).ok);                          // 7-byte reads
}

static void test_rejects()
{
    Spec s;
    s.magic = "IWff0100";
    CHECK(!Run(Build(s)).ok);
    CHECK(Run(Build(s)).error.find("signed") != std::string::npos);
    s = Spec(); s.magic = "PK\x03\x04zipX";
    CHECK(Run(Build(s)).error.find("not a fastfile") != std::string::npos);
    s = Spec(); s.version = 470;
    CHECK(Run(Build(s)).error.find("470") != std::string::npos);
    s = Spec(); s.truncateTo = 8;
    CHECK(!Run(Build(s)).ok);
    s = Spec(); s.truncateTo = 30;
    CHECK(!Run(Build(s)).ok);
    s = Spec(); s.corrupt = true;
    CHECK(!Run(Build(s)).ok);
    s = Spec(); s.stringCount = 0x7FFFFFFF;                    // absurd count must not allocate gigabytes
    std::vector<uint8_t> f;
    {
        Spec base;
        base.stringCount = 3;
        std::vector<uint8_t> body;
        put32(body, 1); put32(body, 0);
        for (int i = 0; i < 7; ++i) put32(body, 0);
        put32(body, 0x7FFFFFFFu); put32(body, 0xFFFFFFFFu); put32(body, 1); put32(body, 0xFFFFFFFFu);
        f.assign({'I', 'W', 'f', 'f', 'u', '1', '0', '0'});
        put32(f, 473);
        uLongf n = compressBound(body.size());
        std::vector<uint8_t> comp(n);
        compress2(comp.data(), &n, body.data(), body.size(), 9);
        f.insert(f.end(), comp.begin(), comp.begin() + n);
    }
    CHECK(Run(f).error.find("implausible") != std::string::npos);
    s = Spec(); s.types = {24, 99};
    CHECK(Run(Build(s)).error.find("unknown type") != std::string::npos);
}

static void test_names_match_engine()
{
    std::ifstream in(BO1_ENGINE_ASSETNAMES);
    CHECK(in.good());
    std::stringstream ss;
    ss << in.rdbuf();
    std::string src = ss.str();
    size_t start = src.find("g_assetNames[43] =");
    CHECK(start != std::string::npos);
    size_t end = src.find("};", start);
    std::vector<std::string> names;
    for (size_t p = src.find('"', start); p != std::string::npos && p < end;)
    {
        size_t q = src.find('"', p + 1);
        names.push_back(src.substr(p + 1, q - p - 1));
        p = src.find('"', q + 1);
    }
    CHECK_EQ(names.size(), size_t(kAssetTypeCount));
    for (size_t i = 0; i < names.size() && i < size_t(kAssetTypeCount); ++i) CHECK(names[i] == kAssetTypeNames[i]);
}

int main()
{
    RUN(test_valid);
    RUN(test_rejects);
    RUN(test_names_match_engine);
    TEST_MAIN_END();
}
