#include "memory_check.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <unistd.h>

#include "ptr32.h"
#include "ptr32_arena.h"

namespace bo1 {

std::string RunMemoryCheck() {
#if UINTPTR_MAX == 0xFFFFFFFFu
    return "RESULT: FAILED - this is a 32-bit process";
#else
    static std::mutex mu;
    static Ptr32Arena arena;  // one window per process; kept for later runs
    std::lock_guard<std::mutex> lock(mu);
    char line[200];
    std::snprintf(line, sizeof line, "page size %ld bytes, pointer size %zu\n", sysconf(_SC_PAGESIZE), sizeof(void*));
    std::string info = line;

    if (!arena.reserve())
        return std::string("RESULT: FAILED - could not reserve the 4 GiB window: ") + std::strerror(errno) + "\n" + info;

    struct Node {
        Ptr32<Node> next;
        uint32_t value;
    };
    static_assert(sizeof(Node) == 8, "two 32-bit fields");

    Node* head = nullptr;
    for (uint32_t i = 0; i < 1000; ++i) {
        Node* n = static_cast<Node*>(arena.alloc(sizeof(Node)));
        if (!n) return "RESULT: FAILED - small allocation failed\n" + info;
        n->next = head;
        n->value = i;
        head = n;
    }
    uint64_t sum = 0;
    for (Node* n = head; n; n = n->next) sum += n->value;
    for (Node* n = head; n;) {
        Node* next = n->next;
        arena.free(n);
        n = next;
    }
    if (sum != 999u * 1000u / 2u) return "RESULT: FAILED - 32-bit pointer round trip returned wrong data\n" + info;

    // A zone-sized block: only the pages that are touched use physical memory.
    const size_t big = 512u << 20;
    unsigned char* block = static_cast<unsigned char*>(arena.alloc(big, 4096));
    if (!block) return std::string("RESULT: FAILED - could not commit 512 MiB: ") + std::strerror(errno) + "\n" + info;
    block[0] = 1;
    block[big - 1] = 2;
    Ptr32<unsigned char> last = block + big - 1;
    bool ok = *last == 2;
    arena.free(block);
    if (!ok) return "RESULT: FAILED - large block pointer mismatch\n" + info;

    std::snprintf(line, sizeof line, "window base %p, reserved %llu MiB, committed %llu MiB\n",
                  reinterpret_cast<void*>(arena.base()), static_cast<unsigned long long>(arena.reserved() >> 20),
                  static_cast<unsigned long long>(arena.committed() >> 20));
    return "RESULT: OK - 4 GiB window, 32-bit pointers and a 512 MiB block work on this device\n" + info + line;
#endif
}

}  // namespace bo1
