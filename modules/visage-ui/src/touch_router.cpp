// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/ui/touch_router.h"

#include <algorithm>
#include <cmath>

namespace hba::ui {

namespace {

float distance(visage::Point a, visage::Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool inside(const visage::Frame* frame, const visage::Frame* ancestor) {
    for (; frame != nullptr; frame = frame->parent())
        if (frame == ancestor)
            return true;
    return false;
}

} // namespace

TouchRouter::TouchRouter(visage::Frame& window)
    : window_(window), root_(window.topParentFrame() != nullptr ? *window.topParentFrame() : window) {
    // A frame leaving the window takes its fingers' presses with it: they then do nothing until they lift.
    if (auto* handler = root_.eventHandler()) {
        previousRemove_ = handler->remove_from_hierarchy;
        handler->remove_from_hierarchy = [this](visage::Frame* frame) {
            forget(frame);
            if (previousRemove_)
                previousRemove_(frame);
        };
    }
}

TouchRouter::~TouchRouter() {
    if (auto* handler = root_.eventHandler())
        handler->remove_from_hierarchy = previousRemove_;
}

bool TouchRouter::isControl(const visage::Frame& frame) const {
    if (&frame == &window_ || &frame == &root_)
        return false;
    return frame.acceptsKeystrokes() || dynamic_cast<const TakesFingers*>(&frame) != nullptr;
}

visage::Frame* TouchRouter::target(visage::Point at) const {
    visage::Frame* hit = root_.frameAtPoint(at);
    if (hit == nullptr)
        return nullptr;
    for (const visage::Frame* frame = hit; frame != nullptr && frame != &root_; frame = frame->parent())
        if (isControl(*frame))
            return hit;

    // A control within reach, nearest first. It counts only where it is on top at its point nearest the finger, so
    // nothing under an overlay is pressed through it.
    visage::Frame* best = nullptr;
    float bestDistance = kReach;
    const auto visit = [&](auto& self, visage::Frame& parent) -> void {
        for (visage::Frame* child : parent.children()) {
            if (!child->isVisible())
                continue;
            if (isControl(*child)) {
                const visage::Point origin = child->positionInWindow();
                const visage::Point nearest{std::clamp(at.x, origin.x, origin.x + std::max(0.0f, child->width() - 0.5f)),
                                            std::clamp(at.y, origin.y, origin.y + std::max(0.0f, child->height() - 0.5f))};
                const float d = distance(at, nearest);
                if (d <= bestDistance && inside(root_.frameAtPoint(nearest), child)) {
                    best = child;
                    bestDistance = d;
                }
            }
            self(self, *child);
        }
    };
    visit(visit, root_);
    return best != nullptr ? best : hit;
}

TouchRouter::Finger* TouchRouter::find(long long id) {
    const auto it = std::find_if(fingers_.begin(), fingers_.end(), [id](const Finger& f) { return f.id == id; });
    return it == fingers_.end() ? nullptr : &*it;
}

const TouchRouter::Finger* TouchRouter::find(long long id) const {
    const auto it = std::find_if(fingers_.begin(), fingers_.end(), [id](const Finger& f) { return f.id == id; });
    return it == fingers_.end() ? nullptr : &*it;
}

bool TouchRouter::isDown(long long finger) const { return find(finger) != nullptr; }

bool TouchRouter::holds(const visage::Frame* frame) const {
    return frame != nullptr &&
           std::any_of(fingers_.begin(), fingers_.end(), [frame](const Finger& f) { return f.frame == frame; });
}

bool TouchRouter::pressed(const visage::Frame* frame) const {
    return holds(frame) || (pressedElsewhere && pressedElsewhere(frame));
}

int TouchRouter::freeNumber(const visage::Frame* frame) const {
    int number = 1;
    while (std::any_of(fingers_.begin(), fingers_.end(),
                       [&](const Finger& f) { return f.frame == frame && f.number == number; }))
        ++number;
    return number;
}

visage::MouseEvent TouchRouter::event(const Finger& finger, visage::Point at, visage::MouseButton button,
                                      bool down) const {
    visage::MouseEvent e;
    e.event_frame = finger.frame;
    e.window_position = at;
    e.position = at - finger.frame->positionInWindow();
    e.relative_position = e.position;
    e.button_id = button;
    e.button_state = (down ? button : visage::kMouseButtonNone) | visage::kMouseButtonTouch;
    e.is_down = down;
    e.repeat_click_count = finger.clicks;
    return e;
}

// A control can leave the window in any of its own callbacks, so a finger's control is read again before each.
void TouchRouter::down(long long id, visage::Point at) {
    if (find(id) != nullptr)
        return;

    Finger finger{.id = id, .frame = target(at), .start = at, .last = at, .downAt = now_};
    auto* takes = dynamic_cast<TakesFingers*>(finger.frame);
    if (finger.frame != nullptr && takes == nullptr && pressed(finger.frame))
        finger.frame = nullptr;
    if (finger.frame == nullptr) {
        fingers_.push_back(finger);
        return;
    }

    if (lastTap_.frame == finger.frame && now_ - lastTap_.when <= kRepeatSeconds &&
        distance(at, lastTap_.at) <= kRepeatDistance)
        finger.clicks = lastTap_.clicks + 1;
    if (takes != nullptr)
        finger.number = freeNumber(finger.frame);
    fingers_.push_back(finger);

    visage::Frame* takesKeys = finger.frame;
    while (takesKeys != nullptr && !takesKeys->acceptsKeystrokes())
        takesKeys = takesKeys->parent();
    if (focus)
        focus(takesKeys);
    else // the root takes no keys, so asking for it takes the keyboard from whatever had it
        (takesKeys != nullptr ? *takesKeys : root_).requestKeyboardFocus();

    // A finger has no hover, so its control is entered just before the press.
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr)
        f->frame->processMouseEnter(event(*f, at, visage::kMouseButtonNone, false));
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr)
        f->frame->processMouseMove(event(*f, at, visage::kMouseButtonNone, false));
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr) {
        const visage::MouseEvent e = event(*f, at, visage::kMouseButtonLeft, true);
        if (auto* many = dynamic_cast<TakesFingers*>(f->frame)) {
            const int number = f->number;
            if (!many->fingerDown(number, e))
                if (Finger* again = find(id))
                    again->frame = nullptr;
        }
        else {
            f->frame->processMouseDown(e);
        }
    }
}

void TouchRouter::move(long long id, visage::Point at) {
    Finger* finger = find(id);
    if (finger == nullptr)
        return;
    finger->last = at;
    if (distance(at, finger->start) > kSlop)
        finger->moved = true;
    if (finger->frame == nullptr || finger->opened)
        return;

    const visage::MouseEvent e = event(*finger, at, visage::kMouseButtonLeft, true);
    if (auto* many = dynamic_cast<TakesFingers*>(finger->frame))
        many->fingerDrag(finger->number, e);
    else
        finger->frame->processMouseDrag(e);
}

void TouchRouter::release(Finger& finger, visage::Point at, bool cancelled) {
    const long long id = finger.id;
    if (!finger.opened) {
        visage::MouseEvent e = event(finger, at, visage::kMouseButtonLeft, false);
        e.is_cancelled = cancelled;
        if (auto* many = dynamic_cast<TakesFingers*>(finger.frame))
            many->fingerUp(finger.number, e);
        else
            finger.frame->processMouseUp(e);
    }
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr)
        f->frame->processMouseExit(event(*f, at, visage::kMouseButtonNone, false));
}

void TouchRouter::up(long long id, visage::Point at, bool cancelled) {
    Finger* finger = find(id);
    if (finger == nullptr)
        return;
    finger->last = at;
    if (finger->frame != nullptr) {
        if (!cancelled && !finger->moved && !finger->opened)
            lastTap_ = {.frame = finger->frame, .at = finger->start, .when = finger->downAt, .clicks = finger->clicks};
        release(*finger, at, cancelled);
    }
    fingers_.erase(std::remove_if(fingers_.begin(), fingers_.end(), [id](const Finger& f) { return f.id == id; }),
                   fingers_.end());
}

// The menu a right-click opens. The press the finger made ends first, as a cancelled one, so a control held to read
// its menu is left as it was.
void TouchRouter::openMenu(Finger& finger) {
    const long long id = finger.id;
    finger.opened = true;
    {
        visage::MouseEvent e = event(finger, finger.start, visage::kMouseButtonLeft, false);
        e.is_cancelled = true;
        if (auto* many = dynamic_cast<TakesFingers*>(finger.frame))
            many->fingerUp(finger.number, e);
        else
            finger.frame->processMouseUp(e);
    }
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr) {
        Finger right = *f;
        right.clicks = 1;
        f->frame->processMouseDown(event(right, f->start, visage::kMouseButtonRight, true));
    }
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr) {
        Finger right = *f;
        right.clicks = 1;
        f->frame->processMouseUp(event(right, f->start, visage::kMouseButtonRight, false));
    }
}

void TouchRouter::tick(double seconds) {
    now_ = seconds;
    std::vector<long long> due;
    for (const Finger& finger : fingers_)
        if (finger.frame != nullptr && !finger.moved && !finger.opened && now_ - finger.downAt >= kHoldSeconds)
            due.push_back(finger.id);
    for (long long id : due)
        if (Finger* finger = find(id); finger != nullptr && finger->frame != nullptr && !finger->opened)
            openMenu(*finger);
}

void TouchRouter::cancelAll() {
    while (!fingers_.empty())
        up(fingers_.back().id, fingers_.back().last, true);
}

void TouchRouter::forget(visage::Frame* frame) {
    for (Finger& finger : fingers_)
        if (finger.frame == frame)
            finger.frame = nullptr;
    if (lastTap_.frame == frame)
        lastTap_ = {};
}

} // namespace hba::ui
