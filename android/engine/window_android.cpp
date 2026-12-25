// Android build replacement for src/win32/win_wndproc.cpp (the Windows window procedure).
//
// There is no window class or keyboard hook. The activity calls VID_AppActivate when it gains or loses focus; input
// reaches the engine from the Android side, not from window messages.
#include <win32/win_wndproc.h>

#include <client/client.h>
#include <client/cl_keys.h>
#include <client_mp/cl_main_mp.h>
#include <universal/com_memory.h>
#include <win32/win_input.h>

WinVars_t g_wv;

void __cdecl Sys_SetBlockSystemHotkeys(int) {}

bool __cdecl Sys_AllowVidRestart()
{
    return CL_GetLocalClientConnectionState(0) == 0;
}

void __cdecl Sys_UpdateHotkeyBlock() {}

void __cdecl VID_AppActivate(unsigned int activeState, int minimize)
{
    g_wv.isMinimized = minimize;
    Key_ClearStates(0);
    g_wv.activeApp = activeState && !g_wv.isMinimized;
    if (g_wv.activeApp)
        Com_TouchMemory();
    IN_Activate(g_wv.activeApp);
}

// win_main.cpp names this when it registers the window class.
int __stdcall MainWndProc(HWND__ *, UINT, signed int, LPARAM) { return 0; }
