#include "low_window.h"

#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>

#ifdef __ANDROID__
#include <android/dlext.h>
#include <dlfcn.h>
#endif

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

namespace bo1 {
namespace {

constexpr uintptr_t k4G = 0x100000000ull;
constexpr uintptr_t kAlign = 0x10000;

std::string ReadMaps() {
    std::string text;
    if (FILE* f = fopen("/proc/self/maps", "r")) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0)
            text.append(buf, n);
        fclose(f);
    }
    return text;
}

struct StackProbe {
    uintptr_t localAddress = 0;
};
void* StackThread(void* p) {
    // The frame address, not the address of a local: sanitizers may move locals off the real stack.
    static_cast<StackProbe*>(p)->localAddress = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
    return nullptr;
}

}  // namespace

std::vector<Gap> FreeBelow4G(const std::string& maps, uintptr_t floor) {
    std::vector<Gap> used;
    size_t at = 0;
    while (at < maps.size()) {
        size_t eol = maps.find('\n', at);
        if (eol == std::string::npos)
            eol = maps.size();
        unsigned long long a = 0, b = 0;
        if (sscanf(maps.substr(at, eol - at).c_str(), "%llx-%llx", &a, &b) == 2 && b > a)
            used.push_back({static_cast<uintptr_t>(a), static_cast<uintptr_t>(b)});
        at = eol + 1;
    }
    std::sort(used.begin(), used.end(), [](const Gap& x, const Gap& y) { return x.begin < y.begin; });
    std::vector<Gap> gaps;
    uintptr_t cursor = floor;
    auto add = [&](uintptr_t begin, uintptr_t end) {
        begin = (begin + kAlign - 1) & ~(kAlign - 1);
        end &= ~(kAlign - 1);
        if (end > begin)
            gaps.push_back({begin, end});
    };
    for (const Gap& u : used) {
        if (u.begin >= k4G)
            break;
        if (u.begin > cursor)
            add(cursor, u.begin);
        cursor = std::max(cursor, u.end);
    }
    if (cursor < k4G)
        add(cursor, k4G);
    return gaps;
}

uintptr_t ReserveLowWindow(size_t minimum, size_t* size) {
    std::vector<Gap> gaps = FreeBelow4G(ReadMaps());
    std::sort(gaps.begin(), gaps.end(), [](const Gap& x, const Gap& y) { return x.size() > y.size(); });
    for (const Gap& g : gaps) {
        // Keep clear of the edges: neighbouring mappings (thread stacks, heaps) may want to grow.
        const size_t margin = 16u << 20;
        if (g.size() < minimum + 2 * margin)
            break;
        const uintptr_t begin = g.begin + margin;
        const size_t length = g.size() - 2 * margin;
        void* p = mmap(reinterpret_cast<void*>(begin), length, PROT_NONE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == MAP_FAILED)
            continue;
        if (reinterpret_cast<uintptr_t>(p) != begin) {  // old kernels ignore NOREPLACE and use the hint
            munmap(p, length);
            continue;
        }
        *size = length;
        return begin;
    }
    return 0;
}

void ReleaseLowWindow(uintptr_t base, size_t size) {
    if (base)
        munmap(reinterpret_cast<void*>(base), size);
}

namespace {

std::string CheckOnce(const char* probeLibrary) {
    char line[256];
    std::vector<Gap> gaps = FreeBelow4G(ReadMaps());
    std::sort(gaps.begin(), gaps.end(), [](const Gap& x, const Gap& y) { return x.size() > y.size(); });
    size_t total = 0;
    for (const Gap& g : gaps)
        total += g.size();
    snprintf(line, sizeof line, "free below 4 GiB: %zu MiB in total\n", total >> 20);
    std::string details = line;
    for (size_t i = 0; i < gaps.size() && i < 4; ++i) {
        snprintf(line, sizeof line, "  block 0x%llx, %zu MiB\n", static_cast<unsigned long long>(gaps[i].begin),
                 gaps[i].size() >> 20);
        details += line;
    }
    auto fail = [&](const std::string& what) { return "LOW MEMORY RESULT: FAILED - " + what + "\n" + details; };

    const size_t minimum = 768u << 20;
    size_t size = 0;
    const uintptr_t base = ReserveLowWindow(minimum, &size);
    if (!base)
        return fail("could not reserve 768 MiB below 4 GiB");
    snprintf(line, sizeof line, "reserved %zu MiB at 0x%llx\n", size >> 20, static_cast<unsigned long long>(base));
    details += line;

    // 1. The library with its static data goes at the start of the block.
    size_t libraryRoom = 0;
#ifdef __ANDROID__
    libraryRoom = 384u << 20;
    android_dlextinfo info{};
    info.flags = ANDROID_DLEXT_RESERVED_ADDRESS;
    info.reserved_addr = reinterpret_cast<void*>(base);
    info.reserved_size = libraryRoom;
    void* handle = android_dlopen_ext(probeLibrary, RTLD_NOW | RTLD_LOCAL, &info);
    if (!handle) {
        const char* error = dlerror();
        ReleaseLowWindow(base, size);
        return fail(std::string("loading a library there failed: ") + (error ? error : "unknown error"));
    }
    // From here on the first libraryRoom bytes belong to the linker and must stay mapped.
#else
    (void)probeLibrary;
#endif
    // 2. A heap above it: usable memory, untouched pages cost nothing. 3. A thread whose stack is in the block.
    const uintptr_t heap = base + libraryRoom;
    const size_t heapBytes = 256u << 20, stackBytes = 4u << 20;
    auto releaseRest = [&] { ReleaseLowWindow(heap, size - libraryRoom); };

#ifdef __ANDROID__
    const auto address = reinterpret_cast<uintptr_t>(dlsym(handle, "bo1_probe_global"));
    if (!address || address < base || address >= heap) {
        releaseRest();
        return fail("the library was not loaded inside the block");
    }
    *reinterpret_cast<volatile int*>(address) += 1;
    snprintf(line, sizeof line, "library static data at 0x%llx\n", static_cast<unsigned long long>(address));
    details += line;
#else
    details += "library load: not tested (Android only)\n";
#endif

    if (mprotect(reinterpret_cast<void*>(heap), heapBytes + stackBytes, PROT_READ | PROT_WRITE) != 0) {
        releaseRest();
        return fail(std::string("could not make memory in the block usable: ") + std::strerror(errno));
    }
    *reinterpret_cast<volatile char*>(heap) = 1;
    *reinterpret_cast<volatile char*>(heap + heapBytes - 1) = 1;

    StackProbe probe;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstack(&attr, reinterpret_cast<void*>(heap + heapBytes), stackBytes);
    pthread_t thread;
    const int rc = pthread_create(&thread, &attr, StackThread, &probe);
    pthread_attr_destroy(&attr);
    if (rc == 0)
        pthread_join(thread, nullptr);
    releaseRest();
    if (rc != 0 || probe.localAddress < heap + heapBytes || probe.localAddress >= heap + heapBytes + stackBytes)
        return fail("could not run a thread with its stack in the block (error " + std::to_string(rc) + ")");
    snprintf(line, sizeof line, "thread stack at 0x%llx\n", static_cast<unsigned long long>(probe.localAddress));
    details += line;

    return "LOW MEMORY RESULT: OK - a library, heap and thread stack all work below 4 GiB\n" + details;
}

}  // namespace

std::string RunLowWindowCheck(const char* probeLibrary) {
    static std::mutex mu;
    static std::string cached;  // the loaded library stays where it is, so this can only run once per process
    std::lock_guard<std::mutex> lock(mu);
    if (cached.empty())
        cached = CheckOnce(probeLibrary);
    return cached;
}

}  // namespace bo1
