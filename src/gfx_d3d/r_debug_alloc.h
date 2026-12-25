#pragma once

#include "universal/ptr32.h"

void __cdecl R_DebugAlloc(void **memPtr, int size, const char *name);
void __cdecl R_DebugFree(void **dataPtr);

// Typed forms. Writing through a (void **) cast would store 8 bytes into a 4-byte Ptr32 field on 64-bit.
template <class T> inline void R_DebugAlloc(T **memPtr, int size, const char *name)
{
    void *p = *memPtr;
    R_DebugAlloc(&p, size, name);
    *memPtr = static_cast<T *>(p);
}
template <class T> inline void R_DebugFree(T **dataPtr)
{
    void *p = *dataPtr;
    R_DebugFree(&p);
    *dataPtr = static_cast<T *>(p);
}
#if UINTPTR_MAX != 0xFFFFFFFFu
template <class T> inline void R_DebugAlloc(Ptr32<T> *memPtr, int size, const char *name)
{
    void *p = memPtr->get();
    R_DebugAlloc(&p, size, name);
    *memPtr = static_cast<T *>(p);
}
template <class T> inline void R_DebugFree(Ptr32<T> *dataPtr)
{
    void *p = dataPtr->get();
    R_DebugFree(&p);
    *dataPtr = static_cast<T *>(p);
}
#endif
