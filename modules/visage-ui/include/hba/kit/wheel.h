// SPDX-License-Identifier: GPL-3.0-or-later
// What one wheel event is worth, for every control that steps or nudges by it. A mouse sends an event a notch; a
// trackpad sends a stream of small ones, so a control that moved one step an event ran through its whole list in one
// swipe. Needs no Visage: an event is anything with wheel_delta_y and precise_wheel_delta_y.
#pragma once

#include <algorithm>
#include <cmath>

namespace hba::kit {

class WheelSteps {
  public:
    // macOS reports a slow notch of a mouse as a tenth of a line and always tells a trackpad apart, so there an event
    // that is no trackpad's is a whole notch. Elsewhere a fraction is a trackpad's or a free wheel's.
    static constexpr bool kMouseSendsNotches =
#ifdef __APPLE__
        true;
#else
        false;
#endif

    WheelSteps() = default;
    // Of a frame that owns it: the part of a step left over goes when the pointer leaves.
    template <class Frame> explicit WheelSteps(Frame& frame) {
        frame.onMouseExit() += [this](const auto&) { drop(); };
    }
    WheelSteps(const WheelSteps&) = delete;
    WheelSteps& operator=(const WheelSteps&) = delete;

    // How far the wheel turned, in notches: a trackpad's points at four to the unit Visage scales them to (31 points a
    // notch), a mouse's lines as they are.
    static float turned(float wheel, float precise) {
        return isPrecise(wheel, precise) ? precise * kNotchesPerPrecise : wheel;
    }
    template <class Event> static float turned(const Event& e) {
        return turned(e.wheel_delta_y, e.precise_wheel_delta_y);
    }

    // What the event moves a continuous value by: one notch for a mouse's, however fast it spins, a trackpad's in
    // proportion. 0 for one that does not turn the wheel up or down.
    static float notches(float wheel, float precise, bool mouseSendsNotches = kMouseSendsNotches) {
        const float t = turned(wheel, precise);
        if (t == 0.0f || isPrecise(wheel, precise))
            return t;
        return mouseSendsNotches ? std::copysign(1.0f, t) : std::clamp(t, -1.0f, 1.0f);
    }
    template <class Event> static float notches(const Event& e) {
        return notches(e.wheel_delta_y, e.precise_wheel_delta_y);
    }

    // The step the event moves a choice or a list by: -1, 0 or 1.
    int step(float wheel, float precise, bool mouseSendsNotches = kMouseSendsNotches) {
        return std::clamp(add(notches(wheel, precise, mouseSendsNotches)), -1, 1);
    }
    template <class Event> int step(const Event& e) { return step(e.wheel_delta_y, e.precise_wheel_delta_y); }

    // The whole steps `turn` completes with what was left over, which a turn the other way drops.
    int add(float turn) {
        if (turn * left_ < 0.0f)
            left_ = 0.0f;
        left_ += turn;
        const float whole = std::trunc(left_);
        left_ -= whole;
        return static_cast<int>(whole);
    }
    void drop() { left_ = 0.0f; }

  private:
    static constexpr float kNotchesPerPrecise = 4.0f;
    static bool isPrecise(float wheel, float precise) { return precise != 0.0f && precise != wheel; }

    float left_ = 0.0f;
};

} // namespace hba::kit
