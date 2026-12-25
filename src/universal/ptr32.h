// Ptr32<T>: a fixed-width, 32-bit pointer for data that is stored in fastfiles.
//
// WHY: Black Ops fastfiles serialise asset structs byte-for-byte in their 32-bit x86 layout (4-byte pointers).
// On ARM64 a plain `T *` is 8 bytes, so every asset struct would change size and the file could no longer be read
// by "copy N bytes from the stream into the struct". Converting each pointer member of those structs to
// Ptr32<T> keeps sizeof/offsetof identical to the original 32-bit layout (checked by static_assert in the
// headers, which carry the original sizes from the decompilation), while the rest of the engine keeps using
// ordinary 64-bit pointers.
//
// HOW: a Ptr32 stores a 32-bit OFFSET into one 4 GiB virtual window (bo1::g_ptr32Base). Offset 0 is null.
// Every object that can be pointed to by a Ptr32 must therefore be allocated inside that window
// (see ptr32_arena.h); storing an address outside the window aborts instead of silently truncating.
// Reading converts back with one add, so `model->parts[i].name` keeps compiling unchanged.
//
// FASTFILE MARKERS: while loading, pointer slots temporarily hold stream markers instead of addresses:
//   0xFFFFFFFF "data follows in the stream", 0xFFFFFFFE "follows and register as alias target",
//   otherwise (block<<29 | offset)+1 meaning "alias of data already loaded". These are raw 32-bit values, not
//   addresses, so use raw()/setRaw() for them. Comparing a Ptr32 with a marker-looking pointer constant
//   (`ptr == (T *)-1`, which the decompiled loader does everywhere) compares raw values.
//
// On a 32-bit build (the original Windows/x86 build) Ptr32<T> is simply `T *`, so these headers still compile
// there unchanged.
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

#if UINTPTR_MAX == 0xFFFFFFFFu

template <class T> using Ptr32 = T *;
template <class T> using Handle32 = T *;
namespace bo1
{
template <class T> inline uint32_t Ptr32Raw(T *p) { return (uint32_t)(uintptr_t)p; }
template <class T> inline T **PtrOut(void *slot) { return static_cast<T **>(slot); }
template <class T> inline T **HandleOut(void *slot) { return static_cast<T **>(slot); }
} // namespace bo1

#else

namespace bo1
{
// Base address of the 4 GiB window. Set once by Ptr32Arena::reserve() (or by tests) before any Ptr32 is used.
extern uintptr_t g_ptr32Base;
// Called when an address cannot be represented. Prints a diagnostic and aborts; never returns.
[[noreturn]] void Ptr32OutOfRange(const void *p, const char *what);

// Addresses -1..-16 are sentinels in the original code (INVALID_HANDLE_VALUE, loader markers), never objects.
// They keep their 32-bit value in the slot and sign-extend back.
constexpr uint32_t kPtr32Sentinel = 0xFFFFFFF0u;

inline uint32_t Ptr32Encode(const volatile void *p)
{
    if (!p)
        return 0;
    if (reinterpret_cast<uintptr_t>(p) >= static_cast<uintptr_t>(-16))
        return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
    uintptr_t d = reinterpret_cast<uintptr_t>(p) - g_ptr32Base;
    if (d == 0 || d > 0xFFFFFFFFull)
        Ptr32OutOfRange(const_cast<const void *>(p), "address outside the Ptr32 window");
    return static_cast<uint32_t>(d);
}
[[noreturn]] void Ptr32NonZeroInteger(long long v); // ptr32_arena.cpp
inline void *Ptr32Decode(uint32_t off)
{
    if (!off)
        return nullptr;
    if (off >= kPtr32Sentinel)
        return reinterpret_cast<void *>(static_cast<intptr_t>(static_cast<int32_t>(off)));
    return reinterpret_cast<void *>(g_ptr32Base + off);
}
} // namespace bo1

template <class T> class Ptr32
{
  public:
    using element_type = T;

    Ptr32() = default; // trivial: Ptr32 members stay valid in unions and can be memcpy'd from fastfile bytes
    Ptr32(std::nullptr_t) : off_(0) {}
    Ptr32(T *p) : off_(bo1::Ptr32Encode(p)) {}
    // `NULL` and `0` are integer literals (NULL is `long` on LP64 clang), which would be ambiguous between T* and
    // nullptr_t. An exact-match integral overload picks them; any value other than 0 is a bug and aborts.
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> Ptr32(I zero) : off_(0) { mustBeZero(zero); }
    template <class U, class = std::enable_if_t<std::is_convertible_v<U *, T *> && !std::is_same_v<U, T>>>
    Ptr32(const Ptr32<U> &o) : off_(bo1::Ptr32Encode(static_cast<T *>(o.get())))
    {
    }

    Ptr32 &operator=(T *p)
    {
        off_ = bo1::Ptr32Encode(p);
        return *this;
    }
    Ptr32 &operator=(std::nullptr_t)
    {
        off_ = 0;
        return *this;
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> Ptr32 &operator=(I zero)
    {
        mustBeZero(zero);
        off_ = 0;
        return *this;
    }

    // Ptr32<const X> = Ptr32<X> (and derived to base): an exact match, so it is not ambiguous with T *.
    template <class U, class = std::enable_if_t<std::is_convertible_v<U *, T *> && !std::is_same_v<U, T>>>
    Ptr32 &operator=(const Ptr32<U> &o)
    {
        off_ = bo1::Ptr32Encode(static_cast<T *>(o.get()));
        return *this;
    }

    T *get() const { return static_cast<T *>(bo1::Ptr32Decode(off_)); }
    operator T *() const { return get(); }
    // C-style casts to another pointer type or to an integer, which the decompiled code does everywhere:
    // (unsigned char *)model->verts, (unsigned short)asset->name. Explicit, so overload resolution is unchanged.
    template <class U, class = std::enable_if_t<!std::is_same_v<U, T>>> explicit operator U *() const
    {
        return (U *)get();
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I> && !std::is_same_v<I, bool>>>
    explicit operator I() const
    {
        return static_cast<I>(reinterpret_cast<uintptr_t>(get()));
    }
    typename std::add_lvalue_reference<T>::type operator*() const { return *get(); }
    T *operator->() const { return get(); }
    template <class I> typename std::add_lvalue_reference<T>::type operator[](I i) const { return get()[i]; }

    Ptr32 &operator++()
    {
        *this = get() + 1;
        return *this;
    }
    Ptr32 operator++(int)
    {
        Ptr32 t = *this;
        ++*this;
        return t;
    }
    Ptr32 &operator--()
    {
        *this = get() - 1;
        return *this;
    }
    template <class I> Ptr32 &operator+=(I n)
    {
        *this = get() + n;
        return *this;
    }
    template <class I> Ptr32 &operator-=(I n)
    {
        *this = get() - n;
        return *this;
    }

    // Raw 32-bit slot value (offset, or a fastfile stream marker while loading).
    uint32_t raw() const { return off_; }
    void setRaw(uint32_t v) { off_ = v; }
    static Ptr32 fromRaw(uint32_t v)
    {
        Ptr32 p;
        p.off_ = v;
        return p;
    }

    // Comparison against a pointer. The decompiled loader writes `ptr == (T *)-1` / `-2` to test for stream
    // markers; those constants are not addresses, so compare them as raw 32-bit values.
    friend bool operator==(const Ptr32 &a, T *b)
    {
        if (isMarkerConstant(b))
            return a.off_ == static_cast<uint32_t>(reinterpret_cast<uintptr_t>(b));
        return a.get() == b;
    }
    friend bool operator!=(const Ptr32 &a, T *b) { return !(a == b); }
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> friend bool operator==(const Ptr32 &a, I zero)
    {
        mustBeZero(zero);
        return a.off_ == 0;
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> friend bool operator!=(const Ptr32 &a, I zero)
    {
        mustBeZero(zero);
        return a.off_ != 0;
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> friend bool operator==(I zero, const Ptr32 &a)
    {
        mustBeZero(zero);
        return a.off_ == 0;
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> friend bool operator!=(I zero, const Ptr32 &a)
    {
        mustBeZero(zero);
        return a.off_ != 0;
    }
    friend bool operator==(const Ptr32 &a, const Ptr32 &b) { return a.off_ == b.off_; }
    friend bool operator!=(const Ptr32 &a, const Ptr32 &b) { return a.off_ != b.off_; }

  private:
    template <class I> static void mustBeZero(I v)
    {
        if (v != 0)
            bo1::Ptr32NonZeroInteger(static_cast<long long>(v));
    }
    static bool isMarkerConstant(const T *p) { return reinterpret_cast<uintptr_t>(p) >= static_cast<uintptr_t>(-16); }
    uint32_t off_;
};

// Comparing two slots of related but different types (Ptr32<const X> with Ptr32<X>).
template <class T, class U>
inline std::enable_if_t<!std::is_same_v<T, U> && (std::is_convertible_v<T *, U *> || std::is_convertible_v<U *, T *>),
                        bool>
operator==(const Ptr32<T> &a, const Ptr32<U> &b)
{
    return a.get() == b.get();
}
template <class T, class U>
inline std::enable_if_t<!std::is_same_v<T, U> && (std::is_convertible_v<T *, U *> || std::is_convertible_v<U *, T *>),
                        bool>
operator!=(const Ptr32<T> &a, const Ptr32<U> &b)
{
    return a.get() != b.get();
}

namespace bo1
{
template <class T> inline uint32_t Ptr32Raw(const Ptr32<T> &p) { return p.raw(); }
} // namespace bo1


// Handle32<T>: a 32-bit slot that refers to an object which is NOT inside the Ptr32 window, e.g. a Direct3D/DXVK COM
// object. The fastfile structs reserve 4 bytes for these slots (the loader leaves them 0 and the renderer fills them in
// after creating the GPU object), so the slot holds an index into a process-wide table of real 64-bit pointers.
// Indexes are interned per address, never recycled for a different address, and 0 means null.
namespace bo1
{
constexpr uint32_t kHandleCapacity = 1u << 20;
extern void *g_handleTable[kHandleCapacity];
uint32_t Handle32Encode(const void *p); // thread-safe; aborts if the table is full
} // namespace bo1

template <class T> class Handle32
{
  public:
    using element_type = T;
    Handle32() = default;
    Handle32(std::nullptr_t) : idx_(0) {}
    Handle32(T *p) : idx_(bo1::Handle32Encode(p)) {}
    // `0` and NULL, as for Ptr32; any other integer aborts.
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> Handle32(I zero) : idx_(0)
    {
        if (zero != 0)
            bo1::Ptr32NonZeroInteger(static_cast<long long>(zero));
    }
    Handle32 &operator=(T *p)
    {
        idx_ = bo1::Handle32Encode(p);
        return *this;
    }
    Handle32 &operator=(std::nullptr_t)
    {
        idx_ = 0;
        return *this;
    }
    T *get() const { return static_cast<T *>(bo1::g_handleTable[idx_]); }
    operator T *() const { return get(); }
    template <class U, class = std::enable_if_t<!std::is_same_v<U, T>>> explicit operator U *() const
    {
        return (U *)get();
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I> && !std::is_same_v<I, bool>>>
    explicit operator I() const
    {
        return static_cast<I>(reinterpret_cast<uintptr_t>(get()));
    }
    template <class I, class = std::enable_if_t<std::is_integral_v<I>>> Handle32 &operator=(I zero)
    {
        if (zero != 0)
            bo1::Ptr32NonZeroInteger(static_cast<long long>(zero));
        idx_ = 0;
        return *this;
    }
    T *operator->() const { return get(); }
    uint32_t raw() const { return idx_; }
    void setRaw(uint32_t v) { idx_ = v; }
    friend bool operator==(const Handle32 &a, T *b) { return a.get() == b; }
    friend bool operator!=(const Handle32 &a, T *b) { return a.get() != b; }

  private:
    uint32_t idx_;
};
static_assert(sizeof(Handle32<int>) == 4, "Handle32 must be a fixed 4-byte field");

static_assert(sizeof(Ptr32<int>) == 4 && alignof(Ptr32<int>) == 4, "Ptr32 must be a fixed 4-byte field");
static_assert(std::is_trivially_copyable_v<Ptr32<int>>, "Ptr32 must be memcpy-able from fastfile bytes");
static_assert(std::is_trivially_default_constructible_v<Ptr32<int>>, "Ptr32 must be usable in unions");

// For a function that reads or writes through `T **` when the pointer lives in a 4-byte slot:
//     device->CreateTexture(..., bo1::HandleOut<IDirect3DTexture9>(&image->texture), 0);
// The pointer goes through a temporary and is stored back at the end of the full-expression, so this is only for
// callees that do not keep the address.
namespace bo1
{
template <class T, class Slot> class SlotOut
{
  public:
    explicit SlotOut(void *slot) : slot_(static_cast<Slot *>(slot)), value_(slot_->get()) {}
    SlotOut(const SlotOut &) = delete;
    ~SlotOut() { *slot_ = value_; }
    operator T **() { return &value_; }

  private:
    Slot *slot_;
    T *value_;
};
template <class T> inline SlotOut<T, Ptr32<T>> PtrOut(void *slot) { return SlotOut<T, Ptr32<T>>(slot); }
template <class T> inline SlotOut<T, Handle32<T>> HandleOut(void *slot) { return SlotOut<T, Handle32<T>>(slot); }
} // namespace bo1

#endif
