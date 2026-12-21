// Physical controller support: Android key codes -> logical GameButton, remappable, plus stick helpers.
// Android key code values are copied from android.view.KeyEvent so this file builds and tests on a host.
#pragma once

#include <map>

#include "touch_input.h"

namespace bo1 {

namespace keycode {
constexpr int DPAD_UP = 19, DPAD_DOWN = 20, DPAD_LEFT = 21, DPAD_RIGHT = 22, DPAD_CENTER = 23;
constexpr int BUTTON_A = 96, BUTTON_B = 97, BUTTON_C = 98, BUTTON_X = 99, BUTTON_Y = 100, BUTTON_Z = 101;
constexpr int BUTTON_L1 = 102, BUTTON_R1 = 103, BUTTON_L2 = 104, BUTTON_R2 = 105;
constexpr int BUTTON_THUMBL = 106, BUTTON_THUMBR = 107, BUTTON_START = 108, BUTTON_SELECT = 109, BUTTON_MODE = 110;
}  // namespace keycode

class GamepadMapper {
public:
    GamepadMapper() { reset(); }

    // Restores the default mapping. This is a sensible default, not a claim about the original game's bindings.
    void reset();
    void set(int androidKeycode, int gameButton);   // gameButton < 0 unbinds the key
    int map(int androidKeycode) const;              // GameButton, or -1 when unmapped

    // Radial deadzone with rescale, same curve as the touch joystick. Outputs are in [-1, 1].
    static void stickWithDeadzone(float x, float y, float deadzone, float& ox, float& oy);
    // Analog trigger (0..1) to pressed/not-pressed with a little hysteresis.
    static bool triggerPressed(float value, bool wasPressed, float press = 0.55f, float release = 0.35f);

private:
    std::map<int, int> map_;
};

}  // namespace bo1
