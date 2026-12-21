#include "gamepad_map.h"

#include <algorithm>
#include <cmath>

namespace bo1 {

void GamepadMapper::reset() {
    map_.clear();
    map_[keycode::BUTTON_R2] = BTN_FIRE;
    map_[keycode::BUTTON_L2] = BTN_AIM;
    map_[keycode::BUTTON_A] = BTN_JUMP;
    map_[keycode::BUTTON_B] = BTN_CROUCH;
    map_[keycode::BUTTON_X] = BTN_RELOAD;
    map_[keycode::BUTTON_Y] = BTN_SWITCH;
    map_[keycode::BUTTON_R1] = BTN_GRENADE;
    map_[keycode::BUTTON_L1] = BTN_USE;
    map_[keycode::BUTTON_THUMBR] = BTN_MELEE;
    map_[keycode::BUTTON_THUMBL] = BTN_SPRINT;
    map_[keycode::BUTTON_START] = BTN_PAUSE;
}

void GamepadMapper::set(int androidKeycode, int gameButton) {
    if (gameButton < 0 || gameButton >= BTN_COUNT) {
        map_.erase(androidKeycode);
        return;
    }
    map_[androidKeycode] = gameButton;
}

int GamepadMapper::map(int androidKeycode) const {
    auto it = map_.find(androidKeycode);
    return it == map_.end() ? -1 : it->second;
}

void GamepadMapper::stickWithDeadzone(float x, float y, float deadzone, float& ox, float& oy) {
    deadzone = std::min(0.9f, std::max(0.f, deadzone));
    float len = std::sqrt(x * x + y * y);
    if (len <= deadzone || len <= 0.f) {
        ox = oy = 0.f;
        return;
    }
    float m = std::min(1.f, len);
    float scaled = (m - deadzone) / (1.f - deadzone);
    ox = x / len * scaled;
    oy = y / len * scaled;
}

bool GamepadMapper::triggerPressed(float value, bool wasPressed, float press, float release) {
    return wasPressed ? value > release : value >= press;
}

}  // namespace bo1
