// Tests for Ptr32 (32-bit fixed-width pointers into a 4 GiB window) and its arena allocator.
#include "test.h"

#include <universal/ptr32.h>
#include <universal/ptr32_arena.h>

#include <cstring>
#include <random>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

struct Leaf
{
    int value;
};

// A struct shaped like a real asset: on the original 32-bit x86 build this is exactly 16 bytes.
struct MiniAsset
{
    Ptr32<const char> name;   // +0
    unsigned short count;     // +4
    unsigned short flags;     // +6
    Ptr32<Leaf> leaves;       // +8
    Ptr32<Ptr32<Leaf>> table; // +12
};
static_assert(sizeof(MiniAsset) == 16, "MiniAsset must keep the 32-bit layout");
static_assert(offsetof(MiniAsset, leaves) == 8 && offsetof(MiniAsset, table) == 12, "offsets");

union MiniHeader
{
    Ptr32<MiniAsset> asset;
    Ptr32<Leaf> leaf;
    Ptr32<void> data;
};
static_assert(sizeof(MiniHeader) == 4, "union of Ptr32 stays 4 bytes");

struct MiniXAsset
{
    int type;
    MiniHeader header;
};
static_assert(sizeof(MiniXAsset) == 8, "XAsset is 8 bytes in the fastfile");

static bo1::Ptr32Arena g_arena;

static void test_reserve()
{
    CHECK(g_arena.reserve());
    CHECK(bo1::g_ptr32Base == g_arena.base());
    CHECK(g_arena.reserved() > 0xF0000000ull);
}

static void test_roundtrip()
{
    Leaf *a = static_cast<Leaf *>(g_arena.alloc(sizeof(Leaf) * 8));
    for (int i = 0; i < 8; i++)
        a[i].value = 100 + i;

    Ptr32<Leaf> p = a;
    CHECK(p.raw() != 0);
    CHECK(p.get() == a);
    CHECK(p->value == 100);
    CHECK(p[5].value == 105);
    CHECK((*p).value == 100);

    Ptr32<Leaf> n = nullptr;
    CHECK(n.raw() == 0);
    CHECK(n.get() == nullptr);
    CHECK(n == nullptr);
    CHECK(!(p == nullptr));

    // arithmetic on the wrapper
    Ptr32<Leaf> q = p;
    ++q;
    CHECK(q->value == 101);
    q += 3;
    CHECK(q->value == 104);
    q -= 4;
    CHECK(q->value == 100);
    CHECK((p + 2)->value == 102);

    g_arena.free(a);
}

static void test_layout_and_bytes()
{
    // Simulate reading a fastfile: raw 32-bit slots memcpy'd straight into the struct.
    unsigned char file[16] = {};
    char *name = static_cast<char *>(g_arena.alloc(8));
    std::strcpy(name, "mini");
    Leaf *leaves = static_cast<Leaf *>(g_arena.alloc(sizeof(Leaf) * 2));
    leaves[0].value = 7;
    leaves[1].value = 9;

    uint32_t nameOff = Ptr32<const char>(name).raw();
    uint32_t leafOff = Ptr32<Leaf>(leaves).raw();
    std::memcpy(file + 0, &nameOff, 4);
    unsigned short count = 2, flags = 0x55;
    std::memcpy(file + 4, &count, 2);
    std::memcpy(file + 6, &flags, 2);
    std::memcpy(file + 8, &leafOff, 4);

    MiniAsset asset;
    std::memcpy(&asset, file, sizeof(asset));
    CHECK(std::strcmp(asset.name, "mini") == 0);
    CHECK_EQ(asset.count, 2);
    CHECK_EQ(asset.flags, 0x55);
    CHECK_EQ(asset.leaves[1].value, 9);
    CHECK(asset.table == nullptr);

    g_arena.free(name);
    g_arena.free(leaves);
}

static void test_markers()
{
    // The decompiled loader tests slots against (T *)-1 and (T *)-2.
    Ptr32<Leaf> p;
    p.setRaw(0xFFFFFFFFu);
    CHECK(p == reinterpret_cast<Leaf *>(-1));
    CHECK(!(p == reinterpret_cast<Leaf *>(-2)));
    CHECK(p != reinterpret_cast<Leaf *>(-2));
    CHECK(p.raw() == 0xFFFFFFFFu);

    p.setRaw(0xFFFFFFFEu);
    CHECK(p == reinterpret_cast<Leaf *>(-2));
    CHECK(!(p == reinterpret_cast<Leaf *>(-1)));

    // A real pointer still compares as a pointer.
    Leaf *a = static_cast<Leaf *>(g_arena.alloc(sizeof(Leaf)));
    p = a;
    CHECK(p == a);
    CHECK(!(p == reinterpret_cast<Leaf *>(-1)));
    g_arena.free(a);

    // Unsigned view of a marker (what `(unsigned int)*varPtr` meant in the 32-bit code).
    p.setRaw(0x20000005u);
    CHECK(bo1::Ptr32Raw(p) == 0x20000005u);
}

static void test_union_and_converting_ctor()
{
    MiniAsset *m = static_cast<MiniAsset *>(g_arena.alloc(sizeof(MiniAsset)));
    MiniHeader h;
    h.asset = m;
    CHECK(h.asset.get() == m);
    CHECK(h.data.get() == static_cast<void *>(m));
    Ptr32<void> v = Ptr32<MiniAsset>(m); // Ptr32<U> -> Ptr32<void>
    CHECK(v.get() == static_cast<void *>(m));
    CHECK(v.raw() == h.asset.raw());
    g_arena.free(m);
}

static void test_arena_alloc_free()
{
    size_t before = g_arena.bytesInUse();
    std::vector<void *> v;
    for (int i = 0; i < 64; i++)
    {
        size_t sz = 1 + static_cast<size_t>(i) * 37;
        void *p = g_arena.alloc(sz, 16);
        CHECK(p != nullptr);
        CHECK(reinterpret_cast<uintptr_t>(p) % 16 == 0);
        CHECK(g_arena.contains(p));
        CHECK(g_arena.allocationSize(p) == sz);
        std::memset(p, i & 0xFF, sz);
        v.push_back(p);
    }
    // verify contents are intact (no overlap)
    for (int i = 0; i < 64; i++)
    {
        size_t sz = 1 + static_cast<size_t>(i) * 37;
        unsigned char *c = static_cast<unsigned char *>(v[i]);
        bool ok = true;
        for (size_t k = 0; k < sz; k++)
            ok = ok && c[k] == (i & 0xFF);
        CHECK(ok);
    }
    for (void *p : v)
        g_arena.free(p);
    CHECK(g_arena.bytesInUse() == before);

    // after freeing everything the same space is reused, not leaked
    void *a = g_arena.alloc(1000);
    g_arena.free(a);
    void *b = g_arena.alloc(1000);
    CHECK(a == b);
    g_arena.free(b);
}

static void test_arena_alignment_and_large()
{
    void *p = g_arena.alloc(100, 4096);
    CHECK(reinterpret_cast<uintptr_t>(p) % 4096 == 0);
    g_arena.free(p);

    // a 600 MiB block must work (zone blocks are large); touch first and last byte
    size_t big = 600ull * 1024 * 1024;
    unsigned char *q = static_cast<unsigned char *>(g_arena.alloc(big, 4096));
    CHECK(q != nullptr);
    if (q)
    {
        q[0] = 1;
        q[big - 1] = 2;
        CHECK(q[0] == 1 && q[big - 1] == 2);
        // the far end is still addressable through Ptr32 (offset > 512 MiB, < 4 GiB)
        Ptr32<unsigned char> pe = q + big - 1;
        CHECK(*pe == 2);
        g_arena.free(q);
    }

    // exhaustion returns nullptr rather than crashing
    void *too = g_arena.alloc(0x100000000ull);
    CHECK(too == nullptr);
}

static void test_arena_stress()
{
    std::mt19937 rng(1234);
    struct Live { unsigned char *p; size_t n; unsigned char tag; };
    std::vector<Live> live;
    size_t before = g_arena.bytesInUse();
    for (int iter = 0; iter < 20000; iter++)
    {
        if (live.empty() || (rng() % 3) != 0)
        {
            size_t n = 1 + rng() % 5000;
            unsigned char *p = static_cast<unsigned char *>(g_arena.alloc(n, (rng() % 4 == 0) ? 64 : 16));
            if (!p) { CHECK(false); break; }
            unsigned char tag = static_cast<unsigned char>(rng());
            std::memset(p, tag, n);
            live.push_back({p, n, tag});
        }
        else
        {
            size_t i = rng() % live.size();
            Live l = live[i];
            bool ok = true;
            for (size_t k = 0; k < l.n; k++) ok = ok && l.p[k] == l.tag;
            CHECK(ok);
            g_arena.free(l.p);
            live[i] = live.back();
            live.pop_back();
        }
    }
    for (Live &l : live)
        g_arena.free(l.p);
    CHECK(g_arena.bytesInUse() == before);
}

static void test_out_of_range_aborts()
{
    // Storing a pointer that is not inside the window must abort, never truncate silently.
    pid_t pid = fork();
    if (pid == 0)
    {
        int local = 0;
        Ptr32<int> p;
        p = &local; // stack address: outside the arena
        _exit(0);   // not reached
    }
    int status = 0;
    waitpid(pid, &status, 0);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
}

static void test_casts_and_sentinels()
{
    Leaf *l = static_cast<Leaf *>(g_arena.alloc(sizeof(Leaf)));
    Ptr32<Leaf> p = l;
    Ptr32<const void> c = l;
    CHECK((unsigned char *)p == reinterpret_cast<unsigned char *>(l));
    CHECK((unsigned int *)c == reinterpret_cast<unsigned int *>(l)); // casts away const, as on 32-bit
    CHECK((void *)p == static_cast<void *>(l));
    CHECK((unsigned int)p == static_cast<unsigned int>(reinterpret_cast<uintptr_t>(l)));
    CHECK((unsigned short)p == static_cast<unsigned short>(reinterpret_cast<uintptr_t>(l)));
    CHECK(static_cast<bool>(p));

    // INVALID_HANDLE_VALUE-style sentinels survive a round trip through a 4-byte slot.
    Ptr32<void> h = reinterpret_cast<void *>(-1);
    CHECK(h.raw() == 0xFFFFFFFFu);
    CHECK(h.get() == reinterpret_cast<void *>(-1));
    CHECK((int)h == -1);
    g_arena.free(l);
}

static void test_null_literals()
{
    // NULL is `long` on LP64 clang, 0 is `int`: both must work in assignment, construction and comparison.
    Ptr32<Leaf> p;
    Leaf *l = static_cast<Leaf *>(g_arena.alloc(sizeof(Leaf)));   // Ptr32 targets must live in the window
    p = l;
    CHECK(p != NULL);
    CHECK(p != 0);
    CHECK(!(p == NULL));
    p = NULL;
    CHECK(p == NULL && p == 0 && NULL == p && 0 == p);
    CHECK(p.raw() == 0);
    p = l;
    p = 0;
    CHECK(p == nullptr && p.raw() == 0);
    Ptr32<Leaf> q = 0;
    Ptr32<Leaf> r = NULL;
    Ptr32<Leaf> s = nullptr;
    CHECK(q.raw() == 0 && r.raw() == 0 && s.raw() == 0);
    MiniXAsset a;
    a.header.data = NULL;                          // the XAssetHeader() constructor does exactly this
    CHECK(a.header.data == NULL);
    g_arena.free(l);
}

int main()
{
    RUN(test_reserve);
    RUN(test_roundtrip);
    RUN(test_layout_and_bytes);
    RUN(test_markers);
    RUN(test_union_and_converting_ctor);
    RUN(test_arena_alloc_free);
    RUN(test_arena_alignment_and_large);
    RUN(test_arena_stress);
    RUN(test_out_of_range_aborts);
    RUN(test_null_literals);
    RUN(test_casts_and_sentinels);
    TEST_MAIN_END();
}
