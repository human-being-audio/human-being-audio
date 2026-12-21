// SPDX-License-Identifier: GPL-3.0-or-later
// A touch screen's fingers on an editor's frames: the rules an iPad plays by, in one place that the desktop tests drive
// too (hba::kit::Shell::finger). The studio's iOS backend for Visage (cmake/patches/ios) only hands the fingers over.
//
// Each finger presses the control it lands on and keeps it until it lifts, so two controls move at once. A finger
// that lands near a control, within kReach of it and on nothing else that takes a press, presses it: a finger is
// broader than a pointer. A finger that lands on a control already pressed does nothing until it lifts, unless the
// control takes many fingers (TakesFingers: a picture with two handles). A finger held still for kHoldSeconds opens the
// control's menu, as a right-click does. Two taps in quick succession on one control are a double-click, whichever
// fingers make them.
#pragma once

#include <visage/ui.h>

#include <functional>
#include <vector>

namespace hba::ui {

// A control that takes more than one finger at once, each by its number: the router's fingers count from 1, and a
// desktop pointer's press, which comes through the frame's own mouse calls, is the control's to number 0. A finger's
// press, drag and release come here in place of the frame's own mouseDown, mouseDrag and mouseUp; its hover and the
// right-click a held finger makes still come through those.
class TakesFingers {
  public:
    virtual ~TakesFingers() = default;
    // False when the finger finds nothing here to hold: it then does nothing until it lifts.
    virtual bool fingerDown(int finger, const visage::MouseEvent& e) = 0;
    virtual void fingerDrag(int finger, const visage::MouseEvent& e) = 0;
    // On a lift and on a cancelled press (e.isCancelled()).
    virtual void fingerUp(int finger, const visage::MouseEvent& e) = 0;
};

class TouchRouter {
  public:
    // In the window's logical pixels, which on an iPad are points.
    static constexpr float kReach = 22.0f;       // half of the 44-point square Apple asks a touch target to give
    static constexpr float kSlop = 10.0f;        // how far a finger may wander and still be held still, or a tap
    static constexpr double kHoldSeconds = 0.5;  // a finger held still this long opens the control's menu
    static constexpr double kRepeatSeconds = 0.4; // a second tap this soon after the first is a double-click
    static constexpr float kRepeatDistance = 24.0f;

    // The editor's window: every finger lands in it, or on a menu open over it. The window itself takes keys (Tab
    // moves through it) but is no control.
    explicit TouchRouter(visage::Frame& window);
    ~TouchRouter();
    TouchRouter(const TouchRouter&) = delete;
    TouchRouter& operator=(const TouchRouter&) = delete;

    // A finger, named by a number that is its own while it is down, at a point in the window.
    void down(long long finger, visage::Point at);
    void move(long long finger, visage::Point at);
    // Cancelled: the system took the finger (a system gesture, an alert), so its press ends as a cancelled one.
    void up(long long finger, visage::Point at, bool cancelled);
    // The clock, every frame the window draws: a finger held still long enough opens its control's menu here.
    void tick(double seconds);
    // Every finger lifts, cancelled (the window lost the screen).
    void cancelAll();

    bool isDown(long long finger) const;
    // Whether a finger holds this frame pressed.
    bool holds(const visage::Frame* frame) const;
    // What a finger landing here presses: the frame under it where that is a control, else the nearest control
    // within kReach that is on top there, else the frame under it. Null outside the window.
    visage::Frame* target(visage::Point at) const;
    // A frame that takes presses: one that takes keys (every control is a Tab stop) or takes many fingers.
    bool isControl(const visage::Frame& frame) const;

    // A frame pressed by something besides the fingers (the desktop tests' pointer): a finger landing on it does
    // nothing, unless it takes many fingers.
    std::function<bool(const visage::Frame*)> pressedElsewhere;
    // Gives the keyboard to what a finger presses, as a click does: the frame, or the first of its parents, that takes
    // keys, or none (null) where nothing there does. Unset: the frame asks its window for it.
    std::function<void(visage::Frame*)> focus;

  private:
    struct Finger {
        long long id = 0;
        visage::Frame* frame = nullptr; // none: the finger does nothing until it lifts
        int number = 0;                 // for a control that takes many fingers
        visage::Point start, last;
        double downAt = 0.0;
        int clicks = 1;
        bool moved = false, opened = false;
    };
    struct Tap {
        const visage::Frame* frame = nullptr;
        visage::Point at;
        double when = -1.0;
        int clicks = 0;
    };

    Finger* find(long long id);
    const Finger* find(long long id) const;
    bool pressed(const visage::Frame* frame) const;
    int freeNumber(const visage::Frame* frame) const;
    visage::MouseEvent event(const Finger& finger, visage::Point at, visage::MouseButton button, bool down) const;
    void release(Finger& finger, visage::Point at, bool cancelled);
    void openMenu(Finger& finger);
    void forget(visage::Frame* frame);

    visage::Frame& window_;
    visage::Frame& root_; // the window's top frame, where menus open
    std::vector<Finger> fingers_;
    Tap lastTap_;
    double now_ = 0.0;
    std::function<void(visage::Frame*)> previousRemove_;
};

} // namespace hba::ui
