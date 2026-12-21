// Touch-screen controls: one virtual joystick plus configurable buttons, with multi-touch.
//
// Pure logic with no Android dependency (the Java view only draws and forwards pointer events), so it can be
// unit-tested on a host. Coordinates are view pixels, origin top-left. Joystick output uses "up is positive" for
// ly, i.e. pushing the stick up gives ly > 0 regardless of the screen's downward y axis.
#pragma once

#include <cstdint>
#include <vector>

namespace bo1 {

// Logical game buttons. The numeric values are part of the Java <-> native contract (see ControlsLayout.java).
enum GameButton : int {
    BTN_FIRE = 0,
    BTN_AIM = 1,
    BTN_JUMP = 2,
    BTN_CROUCH = 3,
    BTN_RELOAD = 4,
    BTN_MELEE = 5,
    BTN_GRENADE = 6,
    BTN_USE = 7,
    BTN_SWITCH = 8,
    BTN_SPRINT = 9,
    BTN_PAUSE = 10,
    BTN_COUNT = 11
};

struct ButtonDef {
    int id = 0;          // GameButton
    float cx = 0.5f;     // centre, fraction of view width
    float cy = 0.5f;     // centre, fraction of view height
    float radius = 0.08f;  // fraction of min(view width, view height)
};

struct JoystickConfig {
    float cx = 0.15f;       // fixed-mode centre, fraction of view width
    float cy = 0.72f;       // fixed-mode centre, fraction of view height
    float radius = 0.16f;   // fraction of min(view width, view height)
    float deadzone = 0.12f; // 0..0.9, fraction of radius
    bool floating = true;   // true: the stick centres where the thumb lands
    float zoneWidth = 0.45f;  // joystick may only start in the left part of the screen (fraction of width)
};

class TouchControls {
public:
    struct State {
        float lx = 0.f;  // -1 (left) .. 1 (right)
        float ly = 0.f;  // -1 (down) .. 1 (up)
        uint32_t buttons = 0;  // bit (1 << GameButton)
    };

    void setViewSize(float width, float height);
    void setJoystick(const JoystickConfig& cfg);
    void setButtons(const std::vector<ButtonDef>& buttons);

    void pointerDown(int pointerId, float x, float y);
    void pointerMove(int pointerId, float x, float y);
    void pointerUp(int pointerId);
    void cancelAll();

    State state() const;

    // For drawing.
    bool joystickActive() const { return stickPointer_ != kNone; }
    void joystickBase(float& x, float& y) const;
    void joystickKnob(float& x, float& y) const;
    float joystickRadiusPx() const;
    float buttonRadiusPx(const ButtonDef& b) const;
    const std::vector<ButtonDef>& buttons() const { return buttons_; }
    bool buttonPressed(int id) const;

private:
    static constexpr int kNone = -1000000;
    struct Held {
        int pointer;
        int button;
    };
    float minDim() const;
    void updateStick(float x, float y);

    float w_ = 1.f, h_ = 1.f;
    JoystickConfig joy_;
    std::vector<ButtonDef> buttons_;
    std::vector<Held> held_;
    int stickPointer_ = kNone;
    float baseX_ = 0.f, baseY_ = 0.f, knobX_ = 0.f, knobY_ = 0.f;
    float lx_ = 0.f, ly_ = 0.f;
};

}  // namespace bo1
