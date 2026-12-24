// DirectDraw: the engine only uses it to ask for the video memory size, through ddraw.dll loaded at run time.
// There is no such DLL on Android (LoadLibraryA fails), so these declarations exist only to compile that code.
#pragma once
#include <windows.h>

typedef struct _DDSCAPS2 {
    DWORD dwCaps, dwCaps2, dwCaps3, dwCaps4;
} DDSCAPS2, *LPDDSCAPS2;

#define DDSCAPS_VIDEOMEMORY 0x00004000
#define DDSCAPS_LOCALVIDMEM 0x10000000

struct IDirectDraw7 : public IUnknown {
    virtual HRESULT GetAvailableVidMem(DDSCAPS2 *caps, DWORD *total, DWORD *free) = 0;
    virtual HRESULT SetCooperativeLevel(HWND window, DWORD flags) = 0;
};

inline constexpr GUID IID_IDirectDraw7 = {0x15e65ec0, 0x3b9c, 0x11d2, {0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
