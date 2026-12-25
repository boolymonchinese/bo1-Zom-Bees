// Android build replacement for src/universal/assertive.cpp.
//
// The Windows file builds stack traces from linker .map files, shows message boxes and copies to the clipboard. Here a
// failed assertion is written to the app log and then traps, as the Windows build does after logging. Android records
// the native stack in its own crash report.
#include <universal/assertive.h>

#include <universal/dvar.h>

#include "../app/src/main/cpp/bo1/log.h"

#include <cstdarg>
#include <cstdio>

namespace
{
bool shouldQuitOnError;
}

void __cdecl FixWindowsDesktop() {}
int __cdecl Assert_DoStackTrace(char *, int, int, int *) { return 0; }
void __cdecl Assert_ResetAddressInfo() {}

// The test harness in monkey.cpp registers a callback; nothing on Android reports to it.
void __cdecl Assert_SetMonkeyCallbackHandler(void (__cdecl *)(const char *)) {}

bool Assert_MyHandler(const char *filename, int line, int type, const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    BO1_LOGE("assert", "type %d at %s:%d: %s", type, filename ? filename : "<unknown>", line, text);
    __debugbreak();
    return true;
}

void __cdecl RefreshQuitOnErrorCondition()
{
    if (Dvar_IsSystemActive())
        shouldQuitOnError = Dvar_GetBool("QuitOnError") || Dvar_GetInt("r_vc_compile") == 2;
}

bool __cdecl QuitOnError()
{
    RefreshQuitOnErrorCondition();
    return shouldQuitOnError;
}
