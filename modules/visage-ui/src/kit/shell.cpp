// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/mod.h>
#include <hba/kit/shell.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <typeinfo>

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
    };
    context_.editText = [this](visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                               float size, std::function<void(const std::string&)> commit) {
        field_.open(anchor, x, y, w, h, text, size, std::move(commit));
    };
    overlay_ = makeModOverlay(context_);
}

Shell::~Shell() { release(); }

void Shell::release() {
    if (field_.parent() != nullptr)
        field_.parent()->removeChild(&field_);
    context_.editText = nullptr;
    pressed_ = hovered_ = keyed_ = nullptr;
}

void Shell::finish() {
    // The overlay covers the whole design area, placed last so a carried source shows over everything.
    host_.addPlaced(overlay_.get(), {0.0f, 0.0f, designWidth_, designHeight_});
}

void Shell::openOffscreen(int width, int height) {
    auto& window = host_.window();
    window.setWindowDimensions(static_cast<float>(width), static_cast<float>(height));
    // Without a native window, the scale reaches the window and its children but not the top-level frame above it,
    // where a popup menu attaches. A host's window sets both, so give the top level the window's scale here too, or
    // on a Retina display a menu is laid out at half scale: at half the click position and cut to a quarter.
    window.topParentFrame()->setDpiScale(window.dpiScale());
    window.setWindowless(width, height);
    host_.layout();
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
        e.button_id = button;
        e.button_state = phase == Pointer::down || phase == Pointer::drag || phase == Pointer::doubleClick ? button : 0;
        e.is_down = e.button_state != 0;
        e.modifiers = (shift ? visage::kModifierShift : 0) | (alt_ ? visage::kModifierAlt : 0);
        e.repeat_click_count = phase == Pointer::doubleClick ? 2 : 1;
        e.wheel_delta_y = wheel;
        e.precise_wheel_delta_y = wheel;
        return e;
    };
    visage::Frame* target = window.frameAtPoint(at);
    if (target == nullptr)
        target = &window;
    switch (phase) {
    case Pointer::move:
        if (target != hovered_) {
            if (hovered_)
                hovered_->mouseExit(eventFor(hovered_));
            hovered_ = target;
            target->mouseEnter(eventFor(target));
        }
        target->mouseMove(eventFor(target));
        break;
    case Pointer::down:
    case Pointer::doubleClick:
        pressed_ = target;
        keyed_ = target;
        target->mouseDown(eventFor(target));
        break;
    case Pointer::drag:
        if (pressed_)
            pressed_->mouseDrag(eventFor(pressed_));
        break;
    case Pointer::up:
        if (pressed_)
            pressed_->mouseUp(eventFor(pressed_));
        pressed_ = nullptr;
        break;
    case Pointer::wheel:
        target->mouseWheel(eventFor(target));
        break;
    }
}

bool Shell::key(visage::KeyCode code, int modifiers) {
    for (visage::Frame* frame = keyed_; frame != nullptr; frame = frame->parent()) {
        if (frame->acceptsKeystrokes() && frame->keyPress(visage::KeyEvent(code, modifiers, true)))
            return true;
    }
    return false;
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
