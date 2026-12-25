// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/ui/touch_router.h"

#include "hba/ui/controls.h"
#include "hba/ui/held_press.h"
#include "hba/ui/menu.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace hba::ui {

namespace {

float distance(visage::Point a, visage::Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool inside(const visage::Frame* frame, const visage::Frame* ancestor) {
    for (; frame != nullptr; frame = frame->parent())
        if (frame == ancestor)
            return true;
    return false;
}

static_assert(Menu::kFingerRow >= TouchRouter::kTarget, "A menu's row must be as tall as a finger's target.");

// How far from a control a finger can still press it: no rule reaches further.
constexpr float kFar = std::max(TouchRouter::kSquare * 0.5f, TouchRouter::kReach);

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

std::vector<TouchRouter::Place> TouchRouter::places() const {
    std::vector<Place> places;
    const auto visit = [&](auto& self, const visage::Frame& parent, visage::Point parentAt) -> void {
        for (visage::Frame* child : parent.children()) {
            if (!child->isVisible() || child->width() <= 0.0f || child->height() <= 0.0f)
                continue;
            const visage::Point origin{parentAt.x + child->x(), parentAt.y + child->y()};
            if (isControl(*child))
                places.push_back({child, origin, child->width(), child->height()});
            self(self, *child, origin);
        }
    };
    visit(visit, root_, root_.positionInWindow());
    return places;
}

TouchRouter::Aim TouchRouter::aim(visage::Point at, const std::vector<Place>& places) const {
    visage::Frame* hit = root_.frameAtPoint(at);
    if (hit == nullptr)
        return {};
    bool onControl = false;
    for (const visage::Frame* frame = hit; frame != nullptr && frame != &root_; frame = frame->parent())
        onControl = onControl || isControl(*frame);

    // A control's own square beats another's reach; within each, the nearest wins.
    visage::Frame* best = nullptr;
    float bestDistance = 0.0f;
    bool bestOwn = false;
    for (const auto& [frame, origin, width, height] : places) { // what is out of every rule's reach first
        if (at.x < origin.x - kFar || at.y < origin.y - kFar || at.x > origin.x + width + kFar ||
            at.y > origin.y + height + kFar)
            continue;
        const visage::Point nearest{std::clamp(at.x, origin.x, origin.x + std::max(0.0f, width - 0.5f)),
                                    std::clamp(at.y, origin.y, origin.y + std::max(0.0f, height - 0.5f))};
        const float d = distance(at, nearest);
        const float growX = std::max(0.0f, (kSquare - width) / 2.0f);
        const float growY = std::max(0.0f, (kSquare - height) / 2.0f);
        const bool inSquare = std::abs(at.x - nearest.x) <= growX && std::abs(at.y - nearest.y) <= growY;
        const bool own = d == 0.0f || inSquare;
        const bool near = !own && !onControl && d <= kReach && dynamic_cast<const KeepsToSquare*>(frame) == nullptr &&
                          (std::abs(at.y - nearest.y) <= growY || dynamic_cast<const KeepsToRow*>(frame) == nullptr);
        if (!own && !near)
            continue;
        // A drawn place is pressed by the surface under it.
        const visage::Frame* receiver = frame;
        while (receiver != nullptr && receiver->ignoresMouseEvents())
            receiver = receiver->parent();
        // It counts only where it is on top at its point nearest the finger, so nothing under an overlay is pressed
        // through it. Sampled a pixel inside its edge, which a frame's bounds round to.
        const visage::Point probe{
            std::clamp(at.x, origin.x + std::min(1.0f, width * 0.5f), origin.x + std::max(width * 0.5f, width - 1.0f)),
            std::clamp(at.y, origin.y + std::min(1.0f, height * 0.5f),
                       origin.y + std::max(height * 0.5f, height - 1.0f))};
        if (receiver == nullptr || !inside(root_.frameAtPoint(probe), receiver))
            continue;
        if (best == nullptr || inside(frame, best) ||
            (!inside(best, frame) && ((own && !bestOwn) || (own == bestOwn && d <= bestDistance)))) {
            best = frame;
            bestDistance = d;
            bestOwn = own;
        }
    }
    if (best == nullptr)
        return {.frame = hit, .at = at};
    if (best->ignoresMouseEvents()) {
        visage::Frame* receiver = best;
        while (receiver->ignoresMouseEvents())
            receiver = receiver->parent();
        const visage::Point origin = best->positionInWindow();
        return {.frame = receiver,
                .at = {std::clamp(at.x, origin.x + 0.5f, origin.x + std::max(0.5f, best->width() - 1.0f)),
                       std::clamp(at.y, origin.y + 0.5f, origin.y + std::max(0.5f, best->height() - 1.0f))},
                .control = best};
    }
    return {.frame = inside(hit, best) ? hit : best, .at = at, .control = best};
}

std::vector<TouchRouter::Small> TouchRouter::smallTargets(float side, float step) const {
    std::vector<const visage::Frame*> controls;
    // A frame wholly under a later sibling that takes presses (a page's cover, such as the shape browser) is not
    // showing, and neither is anything in it.
    const auto covered = [](const std::vector<visage::Frame*>& siblings, std::size_t i) {
        const visage::Frame& under = *siblings[i];
        for (std::size_t j = i + 1; j < siblings.size(); ++j) {
            const visage::Frame& over = *siblings[j];
            if (over.isVisible() && !over.ignoresMouseEvents() && over.x() <= under.x() && over.y() <= under.y() &&
                over.x() + over.width() >= under.x() + under.width() &&
                over.y() + over.height() >= under.y() + under.height())
                return true;
        }
        return false;
    };
    const auto visit = [&](auto& self, const visage::Frame& parent) -> void {
        const auto& children = parent.children();
        for (std::size_t i = 0; i < children.size(); ++i) {
            const visage::Frame* child = children[i];
            if (!child->isVisible() || child->width() <= 0.0f || child->height() <= 0.0f || covered(children, i))
                continue;
            if (isControl(*child))
                controls.push_back(child);
            self(self, *child);
        }
    };
    visit(visit, window_);

    const int columns = std::max(1, static_cast<int>(window_.width() / step));
    const int rows = std::max(1, static_cast<int>(window_.height() / step));
    const visage::Point origin = window_.positionInWindow();
    std::vector<const visage::Frame*> hit(static_cast<std::size_t>(columns * rows));
    const auto standing = places(); // read once: nothing moves while the window is measured
    std::vector<Place> level;       // those a finger on this row can reach
    for (int r = 0; r < rows; ++r) {
        const float y = origin.y + (static_cast<float>(r) + 0.5f) * step;
        level.clear();
        std::copy_if(standing.begin(), standing.end(), std::back_inserter(level), [y](const Place& place) {
            return y >= place.at.y - kFar && y <= place.at.y + place.height + kFar;
        });
        for (int c = 0; c < columns; ++c)
            hit[static_cast<std::size_t>(r * columns + c)] =
                aim({origin.x + (static_cast<float>(c) + 0.5f) * step, y}, level).control;
    }

    // The largest square of samples each control fills: a sample's square is the smallest of its three earlier
    // neighbours' plus one.
    std::vector<int> run(hit.size(), 0);
    std::vector<int> largest(controls.size(), 0);
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c) {
            const auto i = static_cast<std::size_t>(r * columns + c);
            const visage::Frame* frame = hit[i];
            if (frame == nullptr)
                continue;
            int n = 1;
            if (r > 0 && c > 0) {
                const auto up = i - static_cast<std::size_t>(columns), left = i - 1, diagonal = up - 1;
                if (hit[up] == frame && hit[left] == frame && hit[diagonal] == frame)
                    n = 1 + std::min({run[up], run[left], run[diagonal]});
            }
            run[i] = n;
            const auto it = std::find(controls.begin(), controls.end(), frame);
            if (it != controls.end()) {
                auto& best = largest[static_cast<std::size_t>(it - controls.begin())];
                best = std::max(best, n);
            }
        }

    std::vector<Small> small;
    for (std::size_t i = 0; i < controls.size(); ++i)
        if (static_cast<float>(largest[i] + 1) * step <= side)
            small.push_back({controls[i], static_cast<float>(largest[i]) * step});
    return small;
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
    e.window_position = at + finger.shift;
    e.position = e.window_position - finger.frame->positionInWindow();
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

    if (Menu* menu = Menu::over(root_)) {
        const bool played = std::ranges::any_of(fingers_, [menu](const Finger& f) { return f.menu == menu; });
        fingers_.push_back(
            {.id = id, .start = at, .last = at, .shift = {}, .downAt = now_, .menu = played ? nullptr : menu});
        lastTap_ = {};
        if (played)
            return;
        if (menu->listAt(at) != nullptr)
            menu->highlight(at);
        else
            menu->dismiss();
        return;
    }

    const Aim aimed = aim(at);
    Finger finger{.id = id, .frame = aimed.frame, .start = at, .last = at, .shift = aimed.at - at, .downAt = now_};
    auto* takes = dynamic_cast<TakesFingers*>(finger.frame);
    if (finger.frame != nullptr && takes == nullptr && pressed(finger.frame))
        finger.frame = nullptr;
    finger.opens = dynamic_cast<const HasNoMenu*>(aimed.control) == nullptr;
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
    // The root takes no keys, so asking for it takes the keyboard from whatever had it.
    FocusVisibility::pressing = true;
    (takesKeys != nullptr ? *takesKeys : root_).requestKeyboardFocus();
    FocusVisibility::pressing = false;

    // A finger has no hover, so its control is entered just before the press.
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr)
        f->frame->processMouseEnter(event(*f, at, visage::kMouseButtonNone, false));
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr)
        f->frame->processMouseMove(event(*f, at, visage::kMouseButtonNone, false));
    if (Finger* f = find(id); f != nullptr && f->frame != nullptr) {
        const visage::MouseEvent e = event(*f, at, visage::kMouseButtonLeft, true);
        HeldPress::sounds = false;
        if (auto* many = dynamic_cast<TakesFingers*>(f->frame)) {
            const int number = f->number;
            if (!many->fingerDown(number, e))
                if (Finger* again = find(id))
                    again->frame = nullptr;
        } else {
            f->frame->processMouseDown(e);
        }
        if (Finger* again = find(id); again != nullptr && HeldPress::sounds)
            again->opens = false;
    }
}

void TouchRouter::letGoOfHidden() {
    std::vector<long long> hidden;
    for (const Finger& finger : fingers_)
        if (finger.frame != nullptr && !finger.frame->isDrawing())
            hidden.push_back(finger.id);
    for (long long id : hidden)
        if (Finger* finger = find(id); finger != nullptr && finger->frame != nullptr) {
            release(*finger, finger->last, true);
            if (Finger* still = find(id))
                still->frame = nullptr;
        }
}

void TouchRouter::move(long long id, visage::Point at) {
    letGoOfHidden();
    Finger* finger = find(id);
    if (finger == nullptr)
        return;
    const float dy = at.y - finger->last.y;
    finger->last = at;
    if (distance(at, finger->start) > kSlop)
        finger->moved = true;
    if (finger->menu != nullptr) {
        moveOnMenu(*finger, at, dy);
        return;
    }
    if (finger->frame == nullptr || finger->opened)
        return;

    const visage::MouseEvent e = event(*finger, at, visage::kMouseButtonLeft, true);
    if (auto* many = dynamic_cast<TakesFingers*>(finger->frame))
        many->fingerDrag(finger->number, e);
    else
        finger->frame->processMouseDrag(e);
}

void TouchRouter::moveOnMenu(Finger& finger, visage::Point at, float dy) {
    Menu* menu = Menu::over(root_);
    if (menu == nullptr || menu != finger.menu)
        return;
    auto* list = menu->listAt(finger.start);
    if (list == nullptr || !Menu::scrolls(*list)) {
        menu->highlight(at);
        return;
    }
    if (!finger.moved)
        return;
    if (!finger.scrolling)
        menu->highlightNone();
    Menu::scroll(*list, -(finger.scrolling ? dy : at.y - finger.start.y));
    finger.scrolling = true;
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
    letGoOfHidden();
    Finger* finger = find(id);
    if (finger == nullptr)
        return;
    finger->last = at;
    if (finger->menu != nullptr) {
        const Finger lifted = *finger;
        std::erase_if(fingers_, [id](const Finger& f) { return f.id == id; });
        // The option may open another menu or rebuild the editor, so nothing here follows the pick.
        if (Menu* menu = Menu::over(root_); menu != nullptr && menu == lifted.menu && !lifted.scrolling) {
            if (cancelled)
                menu->highlightNone();
            else
                menu->pick(at);
        }
        return;
    }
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
    letGoOfHidden();
    std::vector<long long> due;
    for (const Finger& finger : fingers_)
        if (finger.frame != nullptr && finger.opens && !finger.moved && !finger.opened &&
            now_ - finger.downAt >= kHoldSeconds)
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
    for (Finger& finger : fingers_) {
        if (finger.frame == frame)
            finger.frame = nullptr;
        if (finger.menu == frame)
            finger.menu = nullptr;
    }
    if (lastTap_.frame == frame)
        lastTap_ = {};
}

} // namespace hba::ui
