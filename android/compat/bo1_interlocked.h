// MSVC's Interlocked family for the Android build.
//
// The engine calls these on int, unsigned, bo1_long and __int64 variables. clang's MS builtins only accept
// `volatile int *` (and reject unsigned) on LP64, so they are replaced by templates that take any 4- or 8-byte
// integer. An 8-byte `long` cannot slip through as a 4-byte value: the operand size is always the pointee's.
// All are sequentially consistent, like x86 LOCK instructions.
#pragma once

#ifdef __cplusplus
#include <type_traits>

template <class T>
using bo1_interlocked_t = std::enable_if_t<std::is_integral_v<T> && (sizeof(T) == 4 || sizeof(T) == 8), T>;

template <class T, class V>
inline bo1_interlocked_t<T> bo1_InterlockedExchangeAdd(volatile T *p, V value)
{
    return __atomic_fetch_add(p, static_cast<T>(value), __ATOMIC_SEQ_CST);
}
template <class T, class V>
inline bo1_interlocked_t<T> bo1_InterlockedExchange(volatile T *p, V value)
{
    return __atomic_exchange_n(p, static_cast<T>(value), __ATOMIC_SEQ_CST);
}
template <class T>
inline bo1_interlocked_t<T> bo1_InterlockedIncrement(volatile T *p)
{
    return __atomic_add_fetch(p, static_cast<T>(1), __ATOMIC_SEQ_CST);
}
template <class T>
inline bo1_interlocked_t<T> bo1_InterlockedDecrement(volatile T *p)
{
    return __atomic_sub_fetch(p, static_cast<T>(1), __ATOMIC_SEQ_CST);
}
// Returns the value that was there before, whether or not the exchange happened.
template <class T, class X, class C>
inline bo1_interlocked_t<T> bo1_InterlockedCompareExchange(volatile T *p, X exchange, C comparand)
{
    T expected = static_cast<T>(comparand);
    __atomic_compare_exchange_n(p, &expected, static_cast<T>(exchange), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
template <class T, class V>
inline bo1_interlocked_t<T> bo1_InterlockedOr(volatile T *p, V value)
{
    return __atomic_fetch_or(p, static_cast<T>(value), __ATOMIC_SEQ_CST);
}
template <class T, class V>
inline bo1_interlocked_t<T> bo1_InterlockedAnd(volatile T *p, V value)
{
    return __atomic_fetch_and(p, static_cast<T>(value), __ATOMIC_SEQ_CST);
}
template <class T, class V>
inline bo1_interlocked_t<T> bo1_InterlockedXor(volatile T *p, V value)
{
    return __atomic_fetch_xor(p, static_cast<T>(value), __ATOMIC_SEQ_CST);
}
template <class T, class X>
inline T *bo1_InterlockedExchangePointer(T *volatile *p, X exchange)
{
    return __atomic_exchange_n(p, static_cast<T *>(exchange), __ATOMIC_SEQ_CST);
}
template <class T, class X, class C>
inline T *bo1_InterlockedCompareExchangePointer(T *volatile *p, X exchange, C comparand)
{
    T *expected = static_cast<T *>(comparand);
    __atomic_compare_exchange_n(p, &expected, static_cast<T *>(exchange), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

// Both spellings (the compiler builtins and the Win32 names) go to the templates.
#define _InterlockedExchangeAdd bo1_InterlockedExchangeAdd
#define _InterlockedExchange bo1_InterlockedExchange
#define _InterlockedIncrement bo1_InterlockedIncrement
#define _InterlockedDecrement bo1_InterlockedDecrement
#define _InterlockedCompareExchange bo1_InterlockedCompareExchange
#define _InterlockedCompareExchange64 bo1_InterlockedCompareExchange
#define _InterlockedOr bo1_InterlockedOr
#define _InterlockedAnd bo1_InterlockedAnd
#define _InterlockedXor bo1_InterlockedXor
#define InterlockedExchangeAdd bo1_InterlockedExchangeAdd
#define InterlockedExchange bo1_InterlockedExchange
#define InterlockedExchange64 bo1_InterlockedExchange
#define InterlockedIncrement bo1_InterlockedIncrement
#define InterlockedDecrement bo1_InterlockedDecrement
#define InterlockedCompareExchange bo1_InterlockedCompareExchange
#define InterlockedCompareExchange64 bo1_InterlockedCompareExchange
#define InterlockedOr bo1_InterlockedOr
#define InterlockedAnd bo1_InterlockedAnd
#define InterlockedXor bo1_InterlockedXor
#define InterlockedExchangePointer bo1_InterlockedExchangePointer
#define InterlockedCompareExchangePointer bo1_InterlockedCompareExchangePointer
#define _InterlockedExchangePointer bo1_InterlockedExchangePointer
#define _InterlockedCompareExchangePointer bo1_InterlockedCompareExchangePointer
#endif
