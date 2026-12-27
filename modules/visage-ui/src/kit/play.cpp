// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/play.h"

#include "hba/ui/held_press.h"

#include <algorithm>
#include <cmath>

namespace hba::kit {

namespace {
constexpr float kGap = 8.0f;       // design px between pads
constexpr float kDragStart = 5.0f; // design px of travel before a press becomes a drag
} // namespace

AuditionPads::AuditionPads(Context& context, std::vector<Pad> pads, std::function<void(int, float)> strike,
                           std::function<void(int)> release, std::function<float(int)> level)
    : context_(context), pads_(std::move(pads)), strike_(std::move(strike)), release_(std::move(release)),
      level_(std::move(level)), shown_(pads_.size(), 0.0f), flash_(pads_.size(), 0.0f), mark_(pads_.size(), 0.0f),
      markAt_(pads_.size(), 0.0f) {
    setName("Audition pads");
    setAcceptsKeystrokes(true);
    context_.live.push_back(this);
}

AuditionPads::~AuditionPads() {
    if (held_ >= 0 && release_)
        release_(held_); // a pad still held when the editor closes is let go
    std::erase(context_.live, static_cast<Live*>(this));
}

float AuditionPads::velocityAt(float y, float height) {
    const float t = height > 0.0f ? std::clamp(y / height, 0.0f, 1.0f) : 0.0f;
    return 1.0f - 0.75f * t;
}

float AuditionPads::padWidth() const {
    const auto n = static_cast<float>(std::max<std::size_t>(pads_.size(), 1));
    return (width() - context_.px(kGap) * (n - 1.0f)) / n;
}

int AuditionPads::padAt(float x) const {
    const float pitch = padWidth() + context_.px(kGap);
    const int i = pitch > 0.0f ? static_cast<int>(std::floor(x / pitch)) : -1;
    if (i < 0 || i >= static_cast<int>(pads_.size()) || x - static_cast<float>(i) * pitch > padWidth())
        return -1; // the gap between two pads is neither
    return i;
}

void AuditionPads::tick() {
    if (!isDrawing())
        return;
    bool moving = false;
    for (std::size_t i = 0; i < pads_.size(); ++i) {
        const float want = level_ ? std::clamp(level_(static_cast<int>(i)), 0.0f, 1.0f) : 0.0f;
        if (std::abs(want - shown_[i]) > 0.01f) {
            shown_[i] = want;
            moving = true;
        }
        if (name_) {
            if (shownName_.size() != pads_.size())
                shownName_.resize(pads_.size());
            std::string n = name_(static_cast<int>(i));
            if (n != shownName_[i]) {
                shownName_[i] = std::move(n);
                moving = true;
            }
        }
        if (detail_) {
            if (shownDetail_.size() != pads_.size())
                shownDetail_.resize(pads_.size());
            std::string d = detail_(static_cast<int>(i));
            if (d != shownDetail_[i]) {
                shownDetail_[i] = std::move(d);
                moving = true;
            }
        }
        if (flash_[i] > 0.0f) {
            flash_[i] = std::max(0.0f, flash_[i] - context_.dt * 4.0f);
            moving = true;
        }
        if (mark_[i] > 0.0f) {
            mark_[i] = std::max(0.0f, mark_[i] - context_.dt * 1.25f);
            moving = true;
        }
    }
    if (moving)
        redraw();
}

void AuditionPads::draw(visage::Canvas& canvas) {
    const auto& ctx = context_;
    const float w = padWidth(), h = height(), r = ctx.px(6.0f);
    for (std::size_t i = 0; i < pads_.size(); ++i) {
        const float x = static_cast<float>(i) * (w + ctx.px(kGap));
        const float light = std::max(shown_[i], flash_[i]);
        const bool hovered = static_cast<int>(i) == hovered_;
        canvas.setColor(ctx.theme.inkA(hovered ? 0.075f : 0.04f));
        canvas.roundedRectangle(x, 0.0f, w, h, r);
        // Struck, it glows hotter where the loud strikes land: the top.
        if (light > 0.0f) {
            canvas.setColor(visage::Brush::vertical(visage::Color(ctx.theme.accentA(0.46f * light)),
                                                    visage::Color(ctx.theme.accentA(0.07f * light))));
            canvas.roundedRectangle(x, 0.0f, w, h, r);
        }
        // Where the last strike landed, fading.
        if (mark_[i] > 0.0f) {
            const float my = markAt_[i] * h;
            canvas.setColor(ctx.theme.accentA(0.9f * mark_[i]));
            canvas.rectangle(x + ctx.px(1.0f), my - ctx.px(1.0f), w - ctx.px(2.0f), std::max(1.0f, ctx.px(2.0f)));
        }
        // Over a pad: the velocity a press here strikes with, as a hairline and its MIDI value.
        if (hovered && pointerY_ >= 0.0f && held_ < 0) {
            canvas.setColor(ctx.theme.inkA(0.32f));
            canvas.rectangle(x + ctx.px(1.0f), pointerY_, w - ctx.px(2.0f), std::max(1.0f, ctx.px(1.0f)));
            const int vel = static_cast<int>(std::lround(127.0f * velocityAt(pointerY_, h)));
            const float ty = std::clamp(pointerY_ - ctx.px(15.0f), ctx.px(3.0f), h - ctx.px(16.0f));
            text(canvas, ctx, "VEL " + std::to_string(vel), x + ctx.px(10.0f), ty, w - ctx.px(20.0f), ctx.px(13.0f),
                 9.0f, 0.6f, Weight::medium, visage::Font::kRight);
        }
        canvas.setColor(static_cast<int>(i) == held_ ? ctx.theme.accent : ctx.theme.inkA(0.22f));
        canvas.roundedRectangleBorder(x, 0.0f, w, h, r, std::max(1.0f, ctx.px(1.0f)));
        // The name low on the pad, its key under it: the top is where the loud strikes land.
        const std::string& name =
            name_ && i < shownName_.size() && !shownName_[i].empty() ? shownName_[i] : pads_[i].name;
        text(canvas, ctx, name, x + ctx.px(10.0f), h - ctx.px(38.0f), w - ctx.px(20.0f), ctx.px(18.0f), 12.5f, 0.92f,
             Weight::medium);
        const std::string& detail = detail_ && i < shownDetail_.size() ? shownDetail_[i] : pads_[i].detail;
        if (!detail.empty())
            caps(canvas, ctx, detail, x + ctx.px(10.0f), h - ctx.px(20.0f), ctx.px(12.0f), 0.45f);
        if (focusCue_.visible && static_cast<int>(i) == selected_) {
            canvas.setColor(ctx.theme.inkA(0.6f));
            canvas.roundedRectangleBorder(x - ctx.px(2.0f), -ctx.px(2.0f), w + ctx.px(4.0f), h + ctx.px(4.0f),
                                          r + ctx.px(2.0f), std::max(1.0f, ctx.px(1.0f)));
        }
    }
}

void AuditionPads::mouseDown(const visage::MouseEvent& e) {
    if (held_ >= 0 || e.isRightButton() || e.shouldTriggerPopup())
        return; // a second button mid-press, or a press during a Return hold, is ignored
    const int pad = padAt(e.position.x);
    if (pad < 0)
        return;
    hba::ui::HeldPress::sounds = release_ != nullptr;
    button_ = e.button_id;
    held_ = selected_ = pad;
    flash_[static_cast<std::size_t>(pad)] = 1.0f;
    mark_[static_cast<std::size_t>(pad)] = 1.0f;
    markAt_[static_cast<std::size_t>(pad)] = height() > 0.0f ? std::clamp(e.position.y / height(), 0.0f, 1.0f) : 0.0f;
    if (strike_)
        strike_(pad, velocityAt(e.position.y, height()));
    redraw();
}

void AuditionPads::mouseUp(const visage::MouseEvent& e) {
    // Only the release of the button that started the hold lets it go (or a cancelled one); a Return hold is
    // the key's to end.
    if (held_ < 0 || keyHeld_ || (e.button_id != button_ && !e.isCancelled()))
        return;
    const int pad = held_;
    held_ = -1;
    button_ = visage::kMouseButtonNone;
    if (release_)
        release_(pad);
    redraw();
}

void AuditionPads::mouseMove(const visage::MouseEvent& e) {
    const int pad = padAt(e.position.x);
    if (pad != hovered_) {
        hovered_ = pad;
        setCursorStyle(pad >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
    }
    pointerY_ = pad >= 0 ? e.position.y : -1.0f;
    redraw();
}

void AuditionPads::mouseExit(const visage::MouseEvent&) {
    hovered_ = -1;
    pointerY_ = -1.0f;
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

bool AuditionPads::keyPress(const visage::KeyEvent& key) {
    if (key.isMainModifier() || pads_.empty())
        return false;
    const int n = static_cast<int>(pads_.size());
    switch (key.keyCode()) {
    case visage::KeyCode::Left:
    case visage::KeyCode::Right:
        selected_ = std::clamp(selected_ + (key.keyCode() == visage::KeyCode::Right ? 1 : -1), 0, n - 1);
        focusCue_.keyboardUsed();
        redraw();
        return true;
    case visage::KeyCode::Return:
        if (focusCue_.byClick)
            return false; // after a click, Return is the host's
        if (!key.isRepeat() && held_ < 0) {
            focusCue_.keyboardUsed();
            held_ = selected_;
            keyHeld_ = true;
            flash_[static_cast<std::size_t>(held_)] = 1.0f;
            if (strike_)
                strike_(held_, 0.8f);
            redraw();
        }
        return true;
    default:
        return false; // Space and letters are the host's
    }
}

bool AuditionPads::keyRelease(const visage::KeyEvent& key) {
    if (key.keyCode() != visage::KeyCode::Return || !keyHeld_ || held_ < 0)
        return false;
    keyHeld_ = false;
    const int pad = held_;
    held_ = -1;
    if (release_)
        release_(pad);
    redraw();
    return true;
}

void AuditionPads::focusChanged(bool focused, bool clicked) {
    focusCue_.changed(focused, clicked);
    if (!focused && keyHeld_ && held_ >= 0) { // focus lost with Return down: no release will come
        keyHeld_ = false;
        const int pad = held_;
        held_ = -1;
        if (release_)
            release_(pad);
    }
    redraw();
}

DragOut::DragOut(Context& context, std::string label, std::function<Status()> status, std::function<void()> render,
                 std::function<void()> drag)
    : context_(context), label_(std::move(label)), status_(std::move(status)), render_(std::move(render)),
      drag_(std::move(drag)) {
    setName("Drag " + label_ + " out");
    setAcceptsKeystrokes(true);
    context_.live.push_back(this);
}

DragOut::~DragOut() { std::erase(context_.live, static_cast<Live*>(this)); }

void DragOut::tick() {
    if (!isDrawing())
        return;
    bool dirty = hover_.step(context_.dt, 0.05f);
    if (status_) {
        Status s = status_();
        if (s.ready != shown_.ready || s.working != shown_.working || s.failed != shown_.failed ||
            s.detail != shown_.detail || s.empty != shown_.empty) {
            shown_ = std::move(s);
            setAcceptsKeystrokes(!shown_.empty);
            if (hover_.target > 0.0f)
                showCursor();
            dirty = true;
        }
    }
    if (dirty)
        redraw();
}

void DragOut::draw(visage::Canvas& canvas) {
    const auto& ctx = context_;
    const float h = height(), r = ctx.px(5.0f);
    const float a = shown_.empty ? 0.2f : (shown_.ready ? lerp(0.55f, 1.0f, hover_.value) : 0.35f);
    canvas.setColor(ctx.theme.inkA(shown_.empty ? 0.1f : 0.22f + 0.2f * hover_.value));
    canvas.roundedRectangleBorder(0.0f, 0.0f, width(), h, r, std::max(1.0f, ctx.px(1.0f)));
    // A down arrow into a tray: "this goes out".
    const float cx = ctx.px(16.0f), cy = h * 0.5f, s = ctx.px(5.0f), t = std::max(1.0f, ctx.px(1.3f));
    canvas.setColor(ctx.theme.inkA(a));
    canvas.segment(cx, cy - s * 1.4f, cx, cy + s * 0.5f, t, true);
    canvas.segment(cx - s * 0.8f, cy - s * 0.2f, cx, cy + s * 0.6f, t, true);
    canvas.segment(cx + s * 0.8f, cy - s * 0.2f, cx, cy + s * 0.6f, t, true);
    canvas.segment(cx - s * 1.3f, cy + s * 1.4f, cx + s * 1.3f, cy + s * 1.4f, t, true);
    const std::string line = shown_.working ? "Rendering"
                             : shown_.failed
                                 ? "Render failed"
                                 : (shown_.detail.empty() ? label_ : label_ + "  \xc2\xb7  " + shown_.detail);
    text(canvas, ctx, line, ctx.px(30.0f), 0.0f, width() - ctx.px(36.0f), h, 11.5f, a, Weight::medium);
    if (focusCue_.visible)
        hba::ui::drawKeyboardFocus(canvas, *this, ctx.scale);
}

void DragOut::mouseDown(const visage::MouseEvent& e) {
    if (pressed_ || shown_.empty || e.isRightButton() || e.shouldTriggerPopup())
        return;
    button_ = e.button_id;
    pressed_ = true;
    dragged_ = false;
    pressAt_ = e.position;
}

void DragOut::mouseDrag(const visage::MouseEvent& e) {
    if (!pressed_ || dragged_ || !shown_.ready || shown_.empty)
        return;
    const float dx = e.position.x - pressAt_.x, dy = e.position.y - pressAt_.y;
    if (std::hypot(dx, dy) < context_.px(kDragStart))
        return;
    // The operating system takes the drag from here, and the release it ends with never reaches this frame
    // (macOS gives it to the host's view): let go now, or the next press would find the corner still held.
    dragged_ = true;
    pressed_ = false;
    button_ = visage::kMouseButtonNone;
    redraw();
#if defined(__linux__)
    hba::ui::releasePointerForFileDrag(*this, e); // Visage's X11 grab would keep the drag from starting
#endif
    if (drag_)
        drag_();
}

void DragOut::mouseUp(const visage::MouseEvent& e) {
    if (!pressed_ || (e.button_id != button_ && !e.isCancelled()))
        return; // only the button that pressed it
    // A click renders again; a press let go somewhere else (a drag that never started) does nothing.
    const bool click = !dragged_ && !e.isCancelled() && localBounds().contains(e.position);
    pressed_ = false;
    button_ = visage::kMouseButtonNone;
    if (click && !shown_.empty && render_)
        render_();
}

void DragOut::showCursor() {
    setCursorStyle(shown_.empty ? visage::MouseCursor::Arrow : visage::MouseCursor::Pointing);
}

void DragOut::mouseEnter(const visage::MouseEvent&) {
    hover_.target = 1.0f;
    showCursor();
    if (hoverAsk_ && !shown_.empty)
        hoverAsk_();
}

void DragOut::mouseExit(const visage::MouseEvent&) {
    hover_.target = 0.0f;
    setCursorStyle(visage::MouseCursor::Arrow);
}

// Return renders again (a file can't be dragged from the keyboard).
bool DragOut::keyPress(const visage::KeyEvent& key) {
    if (shown_.empty || key.isMainModifier() || focusCue_.byClick || key.keyCode() != visage::KeyCode::Return)
        return false;
    if (!key.isRepeat() && render_)
        render_();
    return true;
}

void DragOut::focusChanged(bool focused, bool clicked) {
    focusCue_.changed(focused, clicked);
    redraw();
}

} // namespace hba::kit
