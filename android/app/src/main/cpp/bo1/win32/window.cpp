// The one "window" of an Android app, for the engine's mouse and focus code (win_input.cpp).
//
// There is no desktop cursor. The engine's cursor is kept here, in surface pixels; the Android side sets it from touch
// input. Client and screen coordinates are the same because the surface fills the screen.
#include "internal.h"

#include <mutex>

namespace {
std::mutex g_mutex;
POINT g_cursor{0, 0};
int g_showCount = 0;  // Windows keeps a display counter, not a flag
LONG g_width = 0, g_height = 0;
HWND g_focused = nullptr;

LONG Clamp(LONG v, LONG size) {
    if (size <= 0)
        return v;
    return v < 0 ? 0 : v >= size ? size - 1 : v;
}
}  // namespace

void bo1_SetSurfaceSize(int width, int height) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_width = width;
    g_height = height;
    g_cursor = {Clamp(g_cursor.x, g_width), Clamp(g_cursor.y, g_height)};
}

void bo1_SetForegroundWindow(HWND window) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_focused = window;
}

BOOL GetCursorPos(POINT* point) {
    std::lock_guard<std::mutex> lock(g_mutex);
    *point = g_cursor;
    return TRUE;
}

BOOL SetCursorPos(int x, int y) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_cursor = {Clamp(x, g_width), Clamp(y, g_height)};
    return TRUE;
}

int ShowCursor(BOOL show) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return show ? ++g_showCount : --g_showCount;
}

BOOL ClientToScreen(HWND, POINT*) { return TRUE; }
BOOL ScreenToClient(HWND, POINT*) { return TRUE; }

BOOL GetWindowRect(HWND, RECT* rect) {
    std::lock_guard<std::mutex> lock(g_mutex);
    rect->left = 0;
    rect->top = 0;
    rect->right = g_width;
    rect->bottom = g_height;
    return TRUE;
}

HWND GetForegroundWindow() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_focused;
}

// There is no message queue. The engine only posts a synthetic click for its "ClickToContinue" test dvar.
BOOL PostMessageA(HWND, UINT, WPARAM, LPARAM) { return FALSE; }
