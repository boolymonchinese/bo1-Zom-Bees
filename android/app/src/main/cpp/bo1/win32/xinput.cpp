#include <XInput.h>

#include <string.h>

#include <mutex>

namespace {
std::mutex g_lock;
XINPUT_STATE g_state{};
XINPUT_VIBRATION g_rumble{};
bool g_connected = false;
}  // namespace

namespace bo1::win32 {
void SetGamepad(const XINPUT_GAMEPAD& pad, bool connected) {
    std::lock_guard<std::mutex> g(g_lock);
    // The packet number changes exactly when the state does, as XInput promises.
    if (connected != g_connected || memcmp(&pad, &g_state.Gamepad, sizeof(pad)) != 0)
        ++g_state.dwPacketNumber;
    g_connected = connected;
    g_state.Gamepad = pad;
}
XINPUT_VIBRATION Rumble() {
    std::lock_guard<std::mutex> g(g_lock);
    return g_rumble;
}
}  // namespace bo1::win32

DWORD XInputGetState(DWORD user, XINPUT_STATE* state) {
    std::lock_guard<std::mutex> g(g_lock);
    if (user != 0 || !g_connected)
        return ERROR_DEVICE_NOT_CONNECTED;
    *state = g_state;
    return ERROR_SUCCESS;
}

DWORD XInputSetState(DWORD user, XINPUT_VIBRATION* vibration) {
    std::lock_guard<std::mutex> g(g_lock);
    if (user != 0 || !g_connected)
        return ERROR_DEVICE_NOT_CONNECTED;
    g_rumble = *vibration;
    return ERROR_SUCCESS;
}

DWORD XInputGetCapabilities(DWORD user, DWORD, XINPUT_CAPABILITIES* capabilities) {
    std::lock_guard<std::mutex> g(g_lock);
    if (user != 0 || !g_connected)
        return ERROR_DEVICE_NOT_CONNECTED;
    memset(capabilities, 0, sizeof(*capabilities));
    capabilities->Type = XINPUT_DEVTYPE_GAMEPAD;
    capabilities->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
    capabilities->Gamepad.wButtons = 0xF3FF;
    capabilities->Gamepad.bLeftTrigger = capabilities->Gamepad.bRightTrigger = 0xFF;
    capabilities->Gamepad.sThumbLX = capabilities->Gamepad.sThumbLY = -64;
    capabilities->Gamepad.sThumbRX = capabilities->Gamepad.sThumbRY = -64;
    return ERROR_SUCCESS;
}
