#include "ptr32.h"
#include "ptr32_arena.h"

#include <cstdio>
#include <cstdlib>
#include <iterator>

#if UINTPTR_MAX != 0xFFFFFFFFu

#if defined(__linux__) || defined(__ANDROID__)
#include <sys/mman.h>
#endif

namespace bo1
{
uintptr_t g_ptr32Base = 0;

void *g_handleTable[kHandleCapacity];
static std::mutex g_handleMutex;
static uint32_t g_handleCount = 1; // slot 0 is null
static std::map<const void *, uint32_t> g_handleIndex;

uint32_t Handle32Encode(const void *p)
{
    if (!p)
        return 0;
    std::lock_guard<std::mutex> lock(g_handleMutex);
    auto it = g_handleIndex.find(p);
    if (it != g_handleIndex.end())
        return it->second;
    if (g_handleCount >= kHandleCapacity)
        Ptr32OutOfRange(p, "Handle32 table is full");
    uint32_t idx = g_handleCount++;
    g_handleTable[idx] = const_cast<void *>(p);
    g_handleIndex[p] = idx;
    return idx;
}

[[noreturn]] void Ptr32NonZeroInteger(long long v)
{
    std::fprintf(stderr, "Ptr32: a non-zero integer (%lld) was assigned or compared to a 32-bit pointer slot\n", v);
    std::abort();
}

[[noreturn]] void Ptr32OutOfRange(const void *p, const char *what)
{
    std::fprintf(stderr, "Ptr32: %s (address %p, window base 0x%llx)\n", what, p,
                 static_cast<unsigned long long>(g_ptr32Base));
    std::fflush(stderr);
    std::abort();
}

#if defined(__linux__) || defined(__ANDROID__)

bool Ptr32Arena::reserve(size_t bytes)
{
    std::lock_guard<std::mutex> lock(mu_);
    if (base_)
        return true;
    void *p = mmap(nullptr, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED)
        return false;
    base_ = reinterpret_cast<uintptr_t>(p);
    reservedBytes_ = bytes;
    committedEnd_ = 0;
    top_ = kReservedLow;
    inUse_ = 0;
    freeList_.clear();
    g_ptr32Base = base_;
    return true;
}

void Ptr32Arena::release()
{
    std::lock_guard<std::mutex> lock(mu_);
    if (!base_)
        return;
    munmap(reinterpret_cast<void *>(base_), reservedBytes_);
    if (g_ptr32Base == base_)
        g_ptr32Base = 0;
    base_ = 0;
    reservedBytes_ = 0;
    committedEnd_ = 0;
    freeList_.clear();
}

bool Ptr32Arena::commitUpTo(size_t endOffset)
{
    if (endOffset <= committedEnd_)
        return true;
    if (endOffset > reservedBytes_)
        return false;
    size_t newEnd = (endOffset + kCommitStep - 1) & ~(kCommitStep - 1);
    if (newEnd > reservedBytes_)
        newEnd = reservedBytes_;
    // Offsets below kReservedLow stay PROT_NONE so that a stray offset-0 dereference faults.
    size_t from = committedEnd_ < kReservedLow ? kReservedLow : committedEnd_;
    if (mprotect(reinterpret_cast<void *>(base_ + from), newEnd - from, PROT_READ | PROT_WRITE) != 0)
        return false;
    committedEnd_ = newEnd;
    return true;
}

#else
bool Ptr32Arena::reserve(size_t) { return false; }
void Ptr32Arena::release() {}
bool Ptr32Arena::commitUpTo(size_t) { return false; }
#endif

void *Ptr32Arena::alloc(size_t size, size_t alignment)
{
    if (size == 0)
        size = 1;
    if (alignment < 16)
        alignment = 16;
    std::lock_guard<std::mutex> lock(mu_);
    if (!base_)
        return nullptr;

    auto place = [&](size_t blockStart, size_t blockEnd, size_t &payloadOff) -> bool {
        // payload must be aligned; the header sits immediately before it.
        size_t p = (blockStart + sizeof(Header) + alignment - 1) & ~(alignment - 1);
        if (p + size > blockEnd)
            return false;
        payloadOff = p;
        return true;
    };

    size_t payload = 0;
    size_t blockStart = 0, blockEnd = 0;
    bool found = false;
    for (auto it = freeList_.begin(); it != freeList_.end(); ++it)
    {
        if (place(it->first, it->first + it->second, payload))
        {
            blockStart = it->first;
            blockEnd = it->first + it->second;
            freeList_.erase(it);
            found = true;
            break;
        }
    }
    if (!found)
    {
        blockStart = top_;
        size_t p = (blockStart + sizeof(Header) + alignment - 1) & ~(alignment - 1);
        blockEnd = (p + size + 15) & ~size_t(15); // keep top_ 16-byte aligned so free() can coalesce with it
        if (blockEnd > reservedBytes_ || !commitUpTo(blockEnd))
            return nullptr;
        payload = p;
        top_ = blockEnd;
        // the gap [blockStart, payload - header) is padding: keep it on the free list so it is not leaked
        size_t padEnd = payload - sizeof(Header);
        if (padEnd > blockStart)
            freeList_[blockStart] = padEnd - blockStart;
        blockStart = padEnd;
    }
    else
    {
        // split: leading padding and trailing remainder go back to the free list
        size_t headerOff = payload - sizeof(Header);
        if (headerOff > blockStart)
            freeList_[blockStart] = headerOff - blockStart;
        size_t used = payload + size;
        used = (used + 15) & ~size_t(15);
        if (used < blockEnd)
            freeList_[used] = blockEnd - used;
        else
            used = blockEnd;
        blockEnd = used;
        blockStart = headerOff;
    }

    Header *h = reinterpret_cast<Header *>(base_ + payload - sizeof(Header));
    h->size = size;
    h->magic = kMagic;
    inUse_ += size;
    return reinterpret_cast<void *>(base_ + payload);
}

void Ptr32Arena::free(void *p)
{
    if (!p)
        return;
    std::lock_guard<std::mutex> lock(mu_);
    uintptr_t addr = reinterpret_cast<uintptr_t>(p);
    if (addr < base_ + kReservedLow + sizeof(Header) || addr >= base_ + top_)
        Ptr32OutOfRange(p, "free() of a pointer that is not from the arena");
    Header *h = reinterpret_cast<Header *>(addr - sizeof(Header));
    if (h->magic != kMagic)
        Ptr32OutOfRange(p, "free() of a pointer with a damaged or missing header (double free?)");
    size_t size = h->size;
    h->magic = 0;
    inUse_ -= size;

    size_t start = (addr - base_) - sizeof(Header);
    size_t end = ((addr - base_) + size + 15) & ~size_t(15);

    // coalesce with the following free block
    auto next = freeList_.find(end);
    if (next != freeList_.end())
    {
        end += next->second;
        freeList_.erase(next);
    }
    // coalesce with the preceding free block
    auto it = freeList_.lower_bound(start);
    if (it != freeList_.begin())
    {
        auto prev = std::prev(it);
        if (prev->first + prev->second == start)
        {
            start = prev->first;
            freeList_.erase(prev);
        }
    }
    if (end == top_)
        top_ = start; // give the tail back to the bump region
    else
        freeList_[start] = end - start;
}

size_t Ptr32Arena::allocationSize(const void *p) const
{
    std::lock_guard<std::mutex> lock(mu_);
    uintptr_t addr = reinterpret_cast<uintptr_t>(p);
    if (!base_ || addr < base_ + kReservedLow + sizeof(Header) || addr >= base_ + top_)
        return 0;
    const Header *h = reinterpret_cast<const Header *>(addr - sizeof(Header));
    return h->magic == kMagic ? h->size : 0;
}

bool Ptr32Arena::contains(const void *p) const
{
    uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return base_ && a >= base_ + kReservedLow && a < base_ + reservedBytes_;
}

size_t Ptr32Arena::bytesInUse() const
{
    std::lock_guard<std::mutex> lock(mu_);
    return inUse_;
}
} // namespace bo1

#endif
