// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/learn.h>
#include <hba/kit/mod.h>
#include <hba/kit/shell.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <typeinfo>
#include <utility>

namespace hba::kit {

Shell::Shell(Context& context, float designWidth, float designHeight)
    : context_(context), designWidth_(designWidth), designHeight_(designHeight), host_(context, designWidth),
      field_(context, "Value") {
    host_.onDrawBackground = [this](visage::Canvas& canvas, float w, float h) {
        canvas.setColor(context_.theme.bg);
        canvas.fill(0, 0, w, h);
    };
    // One clock for every animation in the editor.
    host_.onBeforeLiveTick = [this] {
        const auto now = std::chrono::steady_clock::now();
        const float dt =
            forcedDt_ > 0.0f ? forcedDt_ : (primed_ ? std::chrono::duration<float>(now - last_).count() : 1.0f / 60.0f);
        last_ = now;
        primed_ = true;
        context_.dt = std::clamp(dt, 1.0f / 480.0f, 0.1f);
        context_.now += static_cast<double>(context_.dt);
        if (std::exchange(context_.deckAsked, false) && context_.deckHidden() && onDeckWanted)
            onDeckWanted();
    };
    context_.editText = [this](visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                               float size, std::function<void(const std::string&)> commit, bool commitUnchanged) {
        field_.open(anchor, x, y, w, h, text, size, std::move(commit), commitUnchanged);
    };
    overlay_ = makeModOverlay(context_);
    tipOverlay_ = makeTipOverlay(context_);
    learnOverlay_ = makeLearnOverlay(context_);
    host_.onKeyInput = [this] { context_.hideTip(); };
    host_.touch().pressedElsewhere = [this](const visage::Frame* frame) { return frame == pressed_; };
    // Off screen no window gives the keyboard to the control that asks for it, so the shell does.
    auto& window = host_.window();
    auto& events = *window.eventHandler();
    events.request_keyboard_focus = [this, &window, ask = events.request_keyboard_focus](visage::Frame* frame) {
        if (window.window() != nullptr)
            ask(frame);
        else if (frame != focused_ || !showing(focused_))
            setFocus(frame, false);
    };
    events.keyboard_focused_frame = [this, &window, held = events.keyboard_focused_frame]() -> visage::Frame* {
        if (window.window() != nullptr)
            return held();
        return showing(focused_) ? focused_ : nullptr;
    };
}

Shell::~Shell() { release(); }

void Shell::release() {
    if (field_.parent() != nullptr)
        field_.parent()->removeChild(&field_);
    context_.editText = nullptr;
    pressed_ = hovered_ = focused_ = nullptr;
    auto& events = *host_.window().eventHandler(); // a control going away with the editor asks nothing more
    events.request_keyboard_focus = nullptr;
    events.keyboard_focused_frame = nullptr;
}

void Shell::finish() {
    // The overlays cover the whole design area, placed last so a carried source, the hover text and a control
    // waiting for a MIDI controller show over everything (and the waiting takes the next click).
    host_.addPlaced(overlay_.get(), {0.0f, 0.0f, designWidth_, designHeight_});
    host_.addPlaced(tipOverlay_.get(), {0.0f, 0.0f, designWidth_, designHeight_});
    host_.addPlaced(learnOverlay_.get(), {0.0f, 0.0f, designWidth_, designHeight_});
}

void Shell::showDeck(bool shown) {
    if (deck_ == nullptr)
        return;
    context_.deckAway = !shown;
    host_.putAway(deck_, !shown);
}

float Shell::heightWithoutDeck() const {
    if (deck_ == nullptr)
        return designHeight_;
    for (const auto& [frame, rect] : host_.placed())
        if (frame == deck_)
            return designHeight_ - rect.height;
    return designHeight_;
}

std::optional<TipLayout> Shell::tip() {
    auto& window = host_.window();
    return placeTip(context_, window.width(), window.height());
}

void Shell::openOffscreen(int width, int height) {
    context_.keepMenus = true;
    auto& window = host_.window();
    window.setWindowDimensions(static_cast<float>(width), static_cast<float>(height));
    // With no native window, that gave the window the main screen's scale: the shell's own replaces it.
    window.setDpiScale(displayScale_);
    // Without a native window, the scale reaches the window and its children but not the top-level frame above it,
    // where a popup menu attaches. A host's window sets both, so give the top level the window's scale here too, or
    // on a Retina display a menu is laid out at half scale: at half the click position and cut to a quarter.
    // Then its bounds, as a host's window does: it took the window's pixels at its old scale, and a menu fits and
    // flips within it.
    window.topParentFrame()->setDpiScale(window.dpiScale());
    window.topParentFrame()->setNativeBounds(window.nativeLocalBounds());
    window.setWindowless(width, height);
    host_.layout();
}

void Shell::setTouch(bool touch) {
    context_.touch = touch;
    host_.layout();
}

void Shell::setCornerInset(float logicalPixels) {
    if (context_.cornerInset == logicalPixels)
        return;
    context_.cornerInset = logicalPixels;
    host_.relayoutAll();
}

void Shell::showAt(float scale) {
    openOffscreen(static_cast<int>(std::lround(designWidth_ * scale)),
                  static_cast<int>(std::lround(designHeight_ * scale)));
}

void Shell::advance(int ticks, float dtSeconds) {
    forcedDt_ = dtSeconds;
    for (int i = 0; i < ticks; ++i)
        host_.timerCallback();
    forcedDt_ = 0.0f;
}

bool Shell::typeText(const std::string& text) {
    if (field_.isOpen()) {
        field_.enter(text);
        return true;
    }
    EditField* found = nullptr;
    const std::function<void(visage::Frame&)> walk = [&](visage::Frame& f) {
        for (auto* child : f.children()) {
            if (!child->isVisible() || found != nullptr)
                continue;
            if (auto* field = dynamic_cast<EditField*>(child))
                found = field;
            else
                walk(*child);
        }
    };
    walk(host_.window());
    if (found == nullptr)
        return false;
    found->enter(text);
    return true;
}

void Shell::setPointerState(bool alt, bool rightButton) {
    alt_ = alt;
    right_ = rightButton;
}

void Shell::pointer(Pointer phase, float designX, float designY, bool shift, float wheel) {
    auto& window = host_.window();
    const visage::Point at(designX * context_.scale, designY * context_.scale);
    const auto eventFor = [&](visage::Frame* frame) {
        visage::MouseEvent e;
        e.event_frame = frame;
        e.window_position = at;
        e.position = at - frame->positionInWindow();
        e.relative_position = e.position;
        const visage::MouseButton button = right_ ? visage::kMouseButtonRight : visage::kMouseButtonLeft;
        // Visage names no button when a window loses a drag.
        e.button_id = phase == Pointer::cancel ? visage::kMouseButtonNone : button;
        e.button_state = phase == Pointer::down || phase == Pointer::drag || phase == Pointer::doubleClick ? button : 0;
        e.is_down = e.button_state != 0;
        e.is_cancelled = phase == Pointer::cancel;
        e.modifiers = (shift ? visage::kModifierShift : 0) | (alt_ ? visage::kModifierAlt : 0);
        e.repeat_click_count = phase == Pointer::doubleClick ? 2 : 1;
        e.wheel_delta_y = wheel;
        e.precise_wheel_delta_y = wheel;
        return e;
    };
    visage::Frame* target = window.frameAtPoint(at);
    if (target == nullptr)
        target = &window;
    // Through each frame's event list, as a window delivers them, so what a control adds there runs too.
    switch (phase) {
    case Pointer::move:
        if (target != hovered_) {
            if (hovered_)
                hovered_->onMouseExit().callback(eventFor(hovered_));
            hovered_ = target;
            target->onMouseEnter().callback(eventFor(target));
        }
        target->onMouseMove().callback(eventFor(target));
        break;
    case Pointer::down:
    case Pointer::doubleClick:
        if (host_.touch().holds(target) && dynamic_cast<hba::ui::TakesFingers*>(target) == nullptr)
            break;
        pressed_ = target;
        {
            visage::Frame* takesKeys = target;
            while (takesKeys != nullptr && !takesKeys->acceptsKeystrokes())
                takesKeys = takesKeys->parent();
            setFocus(takesKeys, true);
        }
        target->onMouseDown().callback(eventFor(target));
        break;
    case Pointer::drag:
        if (pressed_)
            pressed_->onMouseDrag().callback(eventFor(pressed_));
        break;
    case Pointer::cancel:
    case Pointer::up:
        if (pressed_)
            pressed_->onMouseUp().callback(eventFor(pressed_));
        pressed_ = nullptr;
        break;
    case Pointer::wheel:
        target->onMouseWheel().callback(eventFor(target));
        break;
    }
}

// As Visage's macOS window reports it: lines of ten points, and the points in 125ths.
void Shell::trackpad(float designX, float designY, float points) {
    auto& window = host_.window();
    const visage::Point at(designX * context_.scale, designY * context_.scale);
    visage::Frame* target = window.frameAtPoint(at);
    if (target == nullptr)
        return;
    visage::MouseEvent e;
    e.event_frame = target;
    e.window_position = at;
    e.position = e.relative_position = at - target->positionInWindow();
    e.wheel_delta_y = points * 0.1f;
    e.precise_wheel_delta_y = points * 0.008f;
    target->onMouseWheel().callback(e);
}

bool Shell::fingerHeld(int finger) const { return host_.touch().isDown(finger); }

// The iPad's own rules (hba/ui/touch_router.h), with the shell's pointer as the mouse beside them.
void Shell::finger(int finger, Pointer phase, float designX, float designY) {
    const visage::Point at(designX * context_.scale, designY * context_.scale);
    auto& touch = host_.touch();
    switch (phase) {
    case Pointer::down:
        touch.down(finger, at);
        break;
    case Pointer::drag:
        touch.move(finger, at);
        break;
    case Pointer::up:
    case Pointer::cancel:
        touch.up(finger, at, phase == Pointer::cancel);
        break;
    case Pointer::move:
    case Pointer::doubleClick:
    case Pointer::wheel:
        break;
    }
}

bool Shell::key(visage::KeyCode code, int modifiers) {
    if (!showing(focused_))
        focused_ = nullptr;
    for (visage::Frame* frame = focused_; frame != nullptr; frame = frame->parent()) {
        if (frame->acceptsKeystrokes() && frame->onKeyPress().callback(visage::KeyEvent(code, modifiers, true)))
            return true;
    }
    return false;
}

// As Visage's window moves the focus: the one losing it hears first, and a control clicked again hears again.
void Shell::setFocus(visage::Frame* frame, bool clicked) {
    visage::Frame* previous = showing(focused_) ? focused_ : nullptr;
    focused_ = frame;
    if (previous != nullptr && previous != frame)
        previous->processFocusChanged(false, clicked);
    if (frame != nullptr)
        frame->processFocusChanged(true, clicked);
}

// Whether a frame is still in the window: one a control removed may since have been deleted.
bool Shell::showing(const visage::Frame* frame) {
    if (frame == nullptr)
        return false;
    const visage::Frame& top = *host_.window().topParentFrame(); // a menu opens beside the window's own frame
    if (frame == &top)
        return true;
    const std::function<bool(const visage::Frame&)> holds = [&](const visage::Frame& f) {
        for (const auto* child : f.children())
            if (child == frame || holds(*child))
                return true;
        return false;
    };
    return holds(top);
}

std::string Shell::focusedName() {
    if (!showing(focused_))
        return {};
    return focused_->name();
}

Shell::TabTurn Shell::turnTabs(int limit) {
    const auto tab = [this]() -> visage::Frame* {
        if (!showing(focused_) || !key(visage::KeyCode::Tab))
            host_.window().onKeyPress().callback(visage::KeyEvent(visage::KeyCode::Tab, visage::kModifierNone, true));
        return showing(focused_) ? focused_ : nullptr;
    };
    TabTurn turn;
    const bool alone = host_.focusOrder().size() < 2;
    visage::Frame* const start = showing(focused_) ? focused_ : nullptr;
    visage::Frame* before = start;
    visage::Frame* first = nullptr;
    while (static_cast<int>(turn.names.size()) < limit) {
        visage::Frame* const at = tab();
        if (at == nullptr)
            break;
        if (at == before && !alone) {
            if (turn.names.empty())
                turn.names.emplace_back(at->name());
            turn.kept = true;
            break;
        }
        if (first == nullptr)
            first = at;
        else if (start == nullptr && at == first) {
            turn.closed = true;
            break;
        }
        turn.names.emplace_back(at->name());
        if (at == start) {
            turn.closed = true;
            break;
        }
        before = at;
    }
    return turn;
}

namespace {
// The option whose name starts with `label`, in submenus too; enabled ones first.
const visage::PopupMenu* findOption(const visage::PopupMenu& menu, const std::string& label, bool enabledOnly) {
    for (const auto& option : menu.options()) {
        if (option.isBreak() || (enabledOnly && !option.enabled()))
            continue;
        if (option.hasOptions()) {
            if (const auto* found = findOption(option, label, enabledOnly))
                return found;
        } else if (option.name().toUtf8().rfind(label, 0) == 0) {
            return &option;
        }
    }
    return nullptr;
}

void collectMarked(const visage::PopupMenu& menu, std::vector<std::string>& names) {
    for (const auto& option : menu.options()) {
        if (option.hasOptions())
            collectMarked(option, names);
        else if (option.selected())
            names.push_back(option.name().toUtf8());
    }
}
} // namespace

bool Shell::learnHoldsKeys() const { return learnOverlay_->acceptsKeystrokes(); }

void Shell::dismiss() {
    context_.shownMenu.reset();
    const auto children = host_.window().topParentFrame()->children(); // a menu that closes leaves the window
    for (auto* child : children) {
        if (auto* menu = dynamic_cast<visage::PopupMenuFrame*>(child)) {
            menu->exit();
            menu->timerCallback(); // no event loop off screen: this gives the keyboard back to what had it
        }
    }
}

std::optional<bool> Shell::offers(const std::string& label) const {
    if (!context_.shownMenu)
        return std::nullopt;
    if (findOption(*context_.shownMenu, label, true) != nullptr)
        return true;
    if (findOption(*context_.shownMenu, label, false) != nullptr)
        return false;
    return std::nullopt;
}

std::vector<std::string> Shell::marked() const {
    std::vector<std::string> names;
    if (context_.shownMenu)
        collectMarked(*context_.shownMenu, names);
    return names;
}

bool Shell::choose(const std::string& label) {
    if (!context_.shownMenu)
        return false;
    visage::PopupMenu menu = std::move(*context_.shownMenu);
    dismiss();
    const auto* option = findOption(menu, label, true);
    if (option == nullptr)
        return false;
    menu.onSelection().callback(option->id());
    return true;
}

void Shell::draw() { host_.window().drawWindow(); }

void Shell::capture(const std::string& path) { screenshot().save(path); }

visage::Screenshot Shell::screenshot() {
    // A windowless canvas renders only when asked: draw the current state, then read it back.
    host_.window().drawWindow();
    return host_.window().takeScreenshot();
}

double Shell::measureFrame(int frames) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        advance(1);
        host_.window().drawWindow();
    }
    const std::chrono::duration<double, std::milli> taken = std::chrono::steady_clock::now() - start;
    return frames > 0 ? taken.count() / static_cast<double>(frames) : 0.0;
}

int Shell::framesRedrawn(int frames, std::vector<std::string>* who) {
    auto* handler = rootFrame().eventHandler();
    if (handler == nullptr) { // with no window to watch, nothing is shown to be at rest
        if (who != nullptr)
            who->push_back("no window");
        return frames;
    }
    const auto original = handler->request_redraw;
    bool asked = false;
    handler->request_redraw = [&](visage::Frame* frame) {
        asked = true;
        if (who != nullptr) {
            std::string name = frame->name().empty() ? typeid(*frame).name() : frame->name();
            if (std::find(who->begin(), who->end(), name) == who->end())
                who->push_back(std::move(name));
        }
        if (original)
            original(frame);
    };
    int redrawn = 0;
    for (int i = 0; i < frames; ++i) {
        asked = false;
        advance(1);
        host_.window().drawWindow();
        redrawn += asked ? 1 : 0;
    }
    handler->request_redraw = original;
    return redrawn;
}

void Shell::renderToPng(const std::string& path, int width, int height) {
    // Lay out first, then let the springs settle and the displays ease in, exactly as a window would.
    openOffscreen(width, height);
    advance(45);
    capture(path);
}

} // namespace hba::kit
