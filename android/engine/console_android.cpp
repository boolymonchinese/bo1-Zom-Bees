// Android build replacement for src/win32/win_syscon.cpp (the Windows console and error box).
//
// Console output goes to the app log (logcat and Diagnostics > Show log). There is no console window and no console
// input.
#include <win32/win_syscon.h>

#include "../app/src/main/cpp/bo1/log.h"

#include <string>

namespace
{
// Drops the ^0..^9 colour codes and carriage returns.
std::string Clean(const char *text)
{
    std::string out;
    for (const char *p = text; p && *p; ++p)
    {
        if (p[0] == '^' && p[1] >= '0' && p[1] <= '9')
            ++p;
        else if (*p != '\r')
            out += *p;
    }
    return out;
}
} // namespace

void __cdecl Sys_CreateConsole(HINSTANCE__ *) {}
void __cdecl Sys_DestroyConsole() {}
void __cdecl Sys_ShowConsole() {}
char *__cdecl Sys_ConsoleInput() { return nullptr; }

void __cdecl Conbuf_AppendText(char *pMsg)
{
    const std::string s = Clean(pMsg);
    if (!s.empty() && s != "\n")
        BO1_LOGI("console", "%s", s.c_str());
}

void __cdecl Conbuf_AppendTextInMainThread(char *msg) { Conbuf_AppendText(msg); }

void __cdecl Sys_SetErrorText(const char *buf)
{
    BO1_LOGE("error", "%s", Clean(buf).c_str());
}
