// The 4 GiB address window that every Ptr32 points into, and an allocator that hands out memory from it.
//
// All memory that a fastfile asset can point at (zone stream blocks, runtime-created assets, strings) must come from
// here. In the engine the existing allocators (PMem_*, Z_Malloc for zone loads, Hunk) are redirected to this arena
// on 64-bit builds; on 32-bit builds this file is not used.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>

#if UINTPTR_MAX != 0xFFFFFFFFu

namespace bo1
{
class Ptr32Arena
{
  public:
    ~Ptr32Arena() { release(); }

    // Reserves `bytes` of address space (default 4 GiB - 64 KiB of usable range) and points g_ptr32Base at it.
    // Memory is committed lazily as allocations grow. Returns false if the OS refuses the reservation.
    bool reserve(size_t bytes = 0xFFFF0000ull);
    void release();

    // Thread-safe first-fit allocator with coalescing. Returns nullptr when the window is exhausted.
    // The first 64 KiB of the window are never handed out so that offset 0 can mean "null".
    void *alloc(size_t size, size_t alignment = 16);
    void free(void *p);
    // Usable size of a live allocation, or 0 if p is not one.
    size_t allocationSize(const void *p) const;

    bool contains(const void *p) const;
    uintptr_t base() const { return base_; }
    size_t reserved() const { return reservedBytes_; }
    size_t committed() const { return committedEnd_; }
    size_t bytesInUse() const;

  private:
    struct Header
    {
        uint64_t size;  // payload size
        uint64_t magic; // detects bad frees
    };
    static constexpr uint64_t kMagic = 0x42314152454E4131ull; // "B1ARENA1"
    static constexpr size_t kReservedLow = 64 * 1024;
    static constexpr size_t kCommitStep = 1u << 20;

    bool commitUpTo(size_t endOffset);

    mutable std::mutex mu_;
    uintptr_t base_ = 0;
    size_t reservedBytes_ = 0;
    size_t committedEnd_ = 0;     // bytes from base_ that are mapped read/write
    size_t top_ = kReservedLow;   // everything below top_ is carved (live or on the free list)
    size_t inUse_ = 0;
    std::map<size_t, size_t> freeList_; // offset -> block size (header included)
};
} // namespace bo1

#endif
