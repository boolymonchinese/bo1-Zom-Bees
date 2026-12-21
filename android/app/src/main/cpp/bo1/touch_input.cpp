#include "touch_input.h"

#include <algorithm>
#include <cmath>

namespace bo1 {

float TouchControls::minDim() const { return std::min(w_, h_); }

void TouchControls::setViewSize(float width, float height) {
    w_ = width > 1.f ? width : 1.f;
    h_ = height > 1.f ? height : 1.f;
    cancelAll();
}

void TouchControls::setJoystick(const JoystickConfig& cfg) {
    joy_ = cfg;
    joy_.deadzone = std::min(0.9f, std::max(0.f, joy_.deadzone));
    joy_.radius = std::max(0.02f, joy_.radius);
    stickPointer_ = kNone;
    lx_ = ly_ = 0.f;
}

void TouchControls::setButtons(const std::vector<ButtonDef>& buttons) {
    buttons_ = buttons;
    held_.clear();
}

float TouchControls::joystickRadiusPx() const { return joy_.radius * minDim(); }
float TouchControls::buttonRadiusPx(const ButtonDef& b) const { return b.radius * minDim(); }

void TouchControls::pointerDown(int pointerId, float x, float y) {
    // Buttons win over the joystick when they overlap, and each button can be held by one finger at a time.
    for (const ButtonDef& b : buttons_) {
        float dx = x - b.cx * w_;
        float dy = y - b.cy * h_;
        float r = buttonRadiusPx(b);
        if (dx * dx + dy * dy > r * r) continue;
        bool taken = std::any_of(held_.begin(), held_.end(), [&](const Held& h) { return h.button == b.id; });
        if (taken) continue;
        held_.push_back({pointerId, b.id});
        return;
    }

    if (stickPointer_ != kNone) return;
    if (x > joy_.zoneWidth * w_) return;
    if (joy_.floating) {
        baseX_ = x;
        baseY_ = y;
    } else {
        baseX_ = joy_.cx * w_;
        baseY_ = joy_.cy * h_;
        float dx = x - baseX_, dy = y - baseY_;
        float grab = joystickRadiusPx() * 1.5f;
        if (dx * dx + dy * dy > grab * grab) return;
    }
    stickPointer_ = pointerId;
    updateStick(x, y);
}

void TouchControls::pointerMove(int pointerId, float x, float y) {
    if (pointerId == stickPointer_) updateStick(x, y);
    // Held buttons are sticky: they stay pressed until the finger lifts, even if it slides off the button.
}

void TouchControls::pointerUp(int pointerId) {
    held_.erase(std::remove_if(held_.begin(), held_.end(), [&](const Held& h) { return h.pointer == pointerId; }), held_.end());
    if (pointerId == stickPointer_) {
        stickPointer_ = kNone;
        lx_ = ly_ = 0.f;
    }
}

void TouchControls::cancelAll() {
    held_.clear();
    stickPointer_ = kNone;
    lx_ = ly_ = 0.f;
}

void TouchControls::updateStick(float x, float y) {
    float dx = x - baseX_;
    float dy = y - baseY_;
    float len = std::sqrt(dx * dx + dy * dy);
    float radius = joystickRadiusPx();
    float m = std::min(1.f, radius > 0.f ? len / radius : 0.f);

    // Knob position for drawing: clamped to the ring.
    if (len > radius && len > 0.f) {
        knobX_ = baseX_ + dx / len * radius;
        knobY_ = baseY_ + dy / len * radius;
    } else {
        knobX_ = x;
        knobY_ = y;
    }

    if (m <= joy_.deadzone || len <= 0.f) {
        lx_ = ly_ = 0.f;
        return;
    }
    // Radial deadzone, rescaled so the output ramps from 0 at the deadzone edge to 1 at the ring.
    float scaled = (m - joy_.deadzone) / (1.f - joy_.deadzone);
    lx_ = dx / len * scaled;
    ly_ = -dy / len * scaled;
}

TouchControls::State TouchControls::state() const {
    State s;
    s.lx = lx_;
    s.ly = ly_;
    for (const Held& h : held_) s.buttons |= (1u << static_cast<unsigned>(h.button));
    return s;
}

void TouchControls::joystickBase(float& x, float& y) const {
    if (stickPointer_ != kNone) {
        x = baseX_;
        y = baseY_;
    } else {
        x = joy_.cx * w_;
        y = joy_.cy * h_;
    }
}

void TouchControls::joystickKnob(float& x, float& y) const {
    if (stickPointer_ != kNone) {
        x = knobX_;
        y = knobY_;
    } else {
        joystickBase(x, y);
    }
}

bool TouchControls::buttonPressed(int id) const {
    return std::any_of(held_.begin(), held_.end(), [&](const Held& h) { return h.button == id; });
}

}  // namespace bo1
