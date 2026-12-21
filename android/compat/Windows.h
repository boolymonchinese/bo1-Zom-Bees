// <Windows.h> replacement for the Android build. The DXVK-native "windows" headers supply the base types and
// COM plumbing (HRESULT, GUID, IUnknown, DECLARE_INTERFACE...), which the D3D9 headers also need.
// bo1_win32_api.h adds the Win32 functions the engine actually calls.
#pragma once
#include_next <windows.h>
#include "bo1_win32_api.h"
