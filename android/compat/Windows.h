// <Windows.h> replacement for the Android build. The DXVK-native "windows" headers supply the base types and
// COM plumbing (HRESULT, GUID, IUnknown, DECLARE_INTERFACE...), which the D3D9 headers also need.
// bo1_win32_api.h adds the Win32 functions the engine actually calls.
#pragma once
// DXVK's own <windows.h> is just these two headers. (#include_next cannot be used: windows.h includes this file.)
// DXVK declares a two-field MEMORYSTATUS; the full one is in bo1_win32_api.h.
#define MEMORYSTATUS bo1_dxvk_MEMORYSTATUS
#include <windows_base.h>
#include <unknwn.h>
#undef MEMORYSTATUS
#include "bo1_win32_api.h"
#include "bo1_winsock.h"
