// SPDX-License-Identifier: GPL-3.0-or-later
// A touch screen's fingers on an editor's frames: the rules an iPad plays by, in one place that the desktop tests drive
// too (hba::kit::Shell::finger). The studio's iOS backend for Visage (cmake/patches/ios) only hands the fingers over.
//
// Each finger presses the control it lands on and keeps it until it lifts, so two controls move at once. A finger is
// broader than a pointer, so a control drawn smaller than kTarget answers in a kSquare square around it, the nearest
// control where two such squares meet, a place drawn on a surface (hba/kit/hotspot.h) before the surface around it,
// and a finger that lands on nothing that takes a press, within kReach of a control, presses that control. A finger
// that lands on a control already pressed does nothing until it lifts, unless the control takes many fingers
// (TakesFingers: a picture with two handles). A finger held still for kHoldSeconds opens the control's menu, as a
// right-click does. Two taps in quick succession on one control are a double-click, whichever fingers make them.
// While a menu is open every new finger is the menu's, and one at a time plays it (hba/ui/menu.h).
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

// A control in a row under or over a surface the player drags: it is pressed from kReach along the row, but above and
// below only in its own square, or the surface would lose its edge to it.
class KeepsToRow {
  public:
    virtual ~KeepsToRow() = default;
};

// A control with places beside it that a finger taps on the surface they share: it is pressed only in its own square,
// or their taps would be its.
class KeepsToSquare {
  public:
    virtual ~KeepsToSquare() = default;
};

// A control with no menu to hold for: a finger that rests on it, or drags it slowly, keeps its press.
class HasNoMenu {
  public:
    virtual ~HasNoMenu() = default;
};

// A control a finger only taps, which acts as the finger lifts (hba::kit::LiftedPress): it has nothing to drag, so
// where the frame under it scrolls (TouchRouter::scrolls) a finger that moves on it scrolls that frame.
class TappedOnly {
  public:
    virtual ~TappedOnly() = default;
};

class TouchRouter {
  public:
    // In the window's logical pixels, which on an iPad are points.
    static constexpr float kTarget = 44.0f;          // the square Apple asks a touch target to give
    static constexpr float kSquare = kTarget + 2.0f; // what a small control answers in: a neighbour's rounding leaves
                                                     // it kTarget
    static constexpr float kReach = kTarget / 2.0f;
    static constexpr float kSlop = 10.0f;         // how far a finger may wander and still be held still, or a tap
    static constexpr double kHoldSeconds = 0.5;   // a finger held still this long opens the control's menu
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
    // What a finger landing here presses, by the rules above, and where: the control's own frame and the point, or,
    // for a place drawn on a surface, the surface and the place's nearest point. Without a control, the frame under
    // the finger. Nothing outside the window.
    struct Aim {
        visage::Frame* frame = nullptr;
        visage::Point at;
        const visage::Frame* control = nullptr; // the control pressed (a drawn place, where it is one)
    };
    Aim aim(visage::Point at) const;
    visage::Frame* target(visage::Point at) const { return aim(at).frame; }
    // A frame that takes presses: one that takes keys (every control is a Tab stop) or takes many fingers.
    bool isControl(const visage::Frame& frame) const;

    // The controls showing now that a finger cannot press anywhere in a square of `side` (in the window's logical
    // pixels, points on an iPad: Apple asks kTarget), read from aim() at every `step` across the window. Each with the
    // largest square it has.
    struct Small {
        const visage::Frame* control = nullptr;
        float largest = 0.0f;
    };
    std::vector<Small> smallTargets(float side, float step = 2.0f) const;

    // A frame pressed by something besides the fingers (the desktop tests' pointer): a finger landing on it does
    // nothing, unless it takes many fingers.
    std::function<bool(const visage::Frame*)> pressedElsewhere;
    // A finger that lands on no control or on a TappedOnly one, on a frame that scrolls (an editor's narrow column,
    // never a menu open over it), presses what it lands on as any finger does, and once it moves further than kSlop it
    // lets go (a cancelled press) and scrolls the frame instead: pan is given how far the finger moved down, in the
    // window's logical pixels.
    std::function<bool(const visage::Frame&)> scrolls;
    std::function<void(float)> pan;

  private:
    struct Finger {
        long long id = 0;
        visage::Frame* frame = nullptr; // none: the finger does nothing until it lifts
        int number = 0;                 // for a control that takes many fingers
        visage::Point start, last;
        visage::Point shift; // from the finger to the point its frame is told of: into a drawn place it aimed at
        double downAt = 0.0;
        int clicks = 1;
        bool moved = false, opened = false;
        bool opens = true;                    // held still, it opens its control's menu
        bool mayPan = false, panning = false; // landed on nothing to drag, where the frame scrolls; now scrolling it
        const visage::Frame* menu = nullptr;  // the open menu it plays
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
    void moveOnMenu(Finger& finger, visage::Point at, float dy);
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
