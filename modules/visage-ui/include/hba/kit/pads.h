// SPDX-License-Identifier: GPL-3.0-or-later
// More controls: a choice with too many options for a token row (caption, value and a menu), the same for a choice
// kept in the session, and a patch of a display you can take hold of (a wavetable to scrub, a filter curve as an XY
// pad).
#pragma once

#include "controls.h"
#include "learn.h"
#include "mod.h"

#include <hba/core/param_math.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>

namespace hba::kit {

// A choice with too many options for a token row: caption, current value, and a menu on click.
class Chooser final : public ParamFrame {
  public:
    Chooser(Context& context, int id, std::string caption) : ParamFrame(context, id), caption_(std::move(caption)) {}
    template <ParamEnum E>
    Chooser(Context& context, E id, std::string caption) : Chooser(context, static_cast<int>(id), std::move(caption)) {}

    // What picking an option does, where it is more than setting the parameter to it.
    void setPick(std::function<void(int)> pick) { pick_ = std::move(pick); }

    void tick() override {
        if (!isDrawing()) {
            primed_ = false;
            return;
        }
        hover_.target = active() ? 1.0f : 0.0f;
        if (hover_.step(context_.dt, 0.05f))
            redraw();
        presence_.target = relevant() || active() ? 1.0f : kOutOfPlay;
        if (!primed_)
            presence_.value = presence_.target;
        presence_.step(context_.dt, 0.07f);
        if (!primed_ || std::abs(presence_.value - shownPresence_) > 0.004f) {
            shownPresence_ = presence_.value > 0.996f ? 1.0f : presence_.value;
            setAlphaTransparency(shownPresence_);
            redraw();
        }
        primed_ = true;
        ParamFrame::tick();
    }

    // A pointer can also drag a whole number, so its press waits to see whether it moves.
    void mouseDown(const visage::MouseEvent& e) override {
        press_.drop();
        if (context_.touch || !wholeNumber() || e.shouldTriggerPopup() || dragging())
            return ParamFrame::mouseDown(e);
        press_.hold(e);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!context_.touch) {
            if (const auto press = press_.pull(e))
                startDrag(*press);
        }
        ParamFrame::mouseDrag(e);
    }

    // Caption, value and the menu's chevron, `h` high; returns where the chevron ends.
    static float paintChooser(visage::Canvas& canvas, const Context& ctx, const std::string& caption,
                              const std::string& value, float h, float hover) {
        const float cw = caps(canvas, ctx, caption, 0.0f, (h - ctx.px(12.0f)) * 0.5f, ctx.px(12.0f), 0.5f);
        const float x = cw + ctx.px(12.0f);
        const float vw = textWidth(ctx, value, 12.5f, Weight::medium);
        hba::kit::text(canvas, ctx, value, x, 0.0f, vw + ctx.px(6.0f), h, 12.5f, 0.92f + 0.08f * hover, Weight::medium);
        const float cx = x + vw + ctx.px(11.0f), cy = h * 0.5f;
        canvas.setColor(ctx.theme.inkA(0.5f + 0.4f * hover));
        canvas.segment(cx - ctx.px(3.5f), cy - ctx.px(2.0f), cx, cy + ctx.px(2.0f), ctx.px(1.2f), true);
        canvas.segment(cx, cy + ctx.px(2.0f), cx + ctx.px(3.5f), cy - ctx.px(2.0f), ctx.px(1.2f), true);
        return cx + ctx.px(3.5f);
    }

  private:
    bool stepped() const override { return true; }
    void pick(int index) override { pick_ ? pick_(index) : ParamFrame::pick(index); }
    // OCTAVE: its parameter is a number to the host, and its menu lists the steps.
    bool wholeNumber() const { return info().kind == Kind::continuous; }
    void showMenu() override {
        if (!wholeNumber())
            return ParamFrame::showMenu();
        const int least = static_cast<int>(std::lround(info().min)), most = static_cast<int>(std::lround(info().max));
        const int now = static_cast<int>(std::lround(value()));
        visage::PopupMenu menu;
        for (int step = least; step <= most; ++step)
            menu.addOption(step - least, context_.model.format(id(), static_cast<float>(step))).select(step == now);
        menu.onSelection() = [this, least](int index) { commit(static_cast<float>(least + index)); };
        context_.showMenu(menu, *this);
    }

    void paint(visage::Canvas& canvas) override {
        const auto& ctx = context_;
        const float h = height();
        const float end = paintChooser(canvas, ctx, caption_, this->text(), h, hover_.value);
        if (const float mw = learnMarkWidth(ctx, id()); mw > 0.0f)
            drawLearnMark(canvas, ctx, id(), std::min(end + ctx.px(8.5f), width() - mw), 0.0f, h);
    }

    std::string caption_;
    std::function<void(int)> pick_;
    Smooth hover_, presence_;
    float shownPresence_ = 1.0f;
    bool primed_ = false;
};

// A choice kept in the session rather than a parameter (no automation, no modulation), drawn as a Chooser: caption,
// value and a menu on click. How many choices it offers, which is chosen and what a pick does come from the product,
// read as it draws; a choice's label is read again only when the chosen one or the number of choices changes. The
// arrows step it; Return and Space open the menu, and a screen reader's press steps to the next choice.
class SessionChooser final : public visage::Frame,
                             public Live,
                             public hba::ui::ActionControl,
                             public hba::ui::HasNoMenu {
  public:
    SessionChooser(Context& context, std::string caption, std::function<int()> count,
                   std::function<std::string(int)> label, std::function<int()> selected, std::function<void(int)> pick,
                   std::string description = {})
        : context_(context), caption_(std::move(caption)), count_(std::move(count)), label_(std::move(label)),
          selected_(std::move(selected)), pick_(std::move(pick)), description_(std::move(description)) {
        setAcceptsKeystrokes(true);
        context_.live.push_back(this);
        sync();
    }
    ~SessionChooser() override {
        context_.leaveTip(*this);
        std::erase(context_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        hover_.target = hovered_ ? 1.0f : 0.0f;
        if (hover_.step(context_.dt, 0.05f))
            redraw();
        if (sync())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        Chooser::paintChooser(canvas, context_, caption_, shown_, height(), hover_.value);
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
    }

    void activate() override { step(1, true); }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        context_.hoverTip(*this, -1, description_);
    }
    void mouseMove(const visage::MouseEvent&) override { context_.hoverTip(*this, -1, description_); }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        context_.leaveTip(*this);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        context_.hideTip();
        if (!e.shouldTriggerPopup() && !press_.keep(context_, e))
            showMenu();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (press_.lift(*this, e))
            showMenu();
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        if (WheelSteps::notches(e) == 0.0f)
            return false;
        context_.hideTip();
        if (const int by = wheel_.step(e); by != 0)
            step(by, false);
        return true;
    }
    bool keyPress(const visage::KeyEvent& key) override {
        context_.hideTip();
        if (key.isMainModifier())
            return false;
        using Key = visage::KeyCode;
        const auto code = key.keyCode();
        if (code == Key::Return || code == Key::Space) {
            keyboardUsed();
            if (!key.isRepeat())
                showMenu();
            return true;
        }
        if (code != Key::Left && code != Key::Right && code != Key::Up && code != Key::Down)
            return false;
        keyboardUsed();
        step(code == Key::Left || code == Key::Down ? -1 : 1, false);
        return true;
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

  private:
    int count() const { return count_ ? std::max(0, count_()) : 0; }

    // Reads the choice; true when what it shows changed.
    bool sync() {
        const int n = count();
        const int at = selected_ ? selected_() : -1;
        if (primed_ && n == syncedCount_ && at == syncedAt_)
            return false;
        primed_ = true;
        syncedCount_ = n;
        syncedAt_ = at;
        std::string text = at >= 0 && at < n && label_ ? label_(at) : std::string();
        if (text == shown_)
            return false;
        shown_ = std::move(text);
        setName(caption_ + ", " + shown_);
        return true;
    }

    // A pick of what it already shows still goes to the product: what is shown can stand for more than one stored
    // value (ON RENDER shows "As live" for any step at or below the live one), and picking it settles which.
    void pick(int index) {
        if (index < 0 || index >= count() || !pick_)
            return;
        pick_(index);
        if (sync())
            redraw();
    }

    void step(int direction, bool wrap) {
        const int n = count();
        if (n == 0)
            return;
        const int at = selected_ ? selected_() : 0;
        const int next = wrap ? (at + direction + n) % n : std::clamp(at + direction, 0, n - 1);
        pick(next);
    }

    void showMenu() {
        sync();
        visage::PopupMenu menu;
        const int at = selected_ ? selected_() : -1;
        for (int i = 0, n = count(); i < n; ++i)
            menu.addOption(i, label_ ? label_(i) : std::string()).select(i == at);
        menu.onSelection() = [this](int index) { pick(index); };
        context_.showMenu(menu, *this, {0.0f, height()});
    }

    void keyboardUsed() {
        if (!focusCue_.visible) {
            focusCue_.keyboardUsed();
            redraw();
        }
    }

    Context& context_;
    LiftedPress press_;
    WheelSteps wheel_{*this};
    std::string caption_;
    std::function<int()> count_;
    std::function<std::string(int)> label_;
    std::function<int()> selected_;
    std::function<void(int)> pick_;
    std::string description_;
    std::string shown_;
    int syncedCount_ = 0, syncedAt_ = -1;
    bool primed_ = false;
    Smooth hover_;
    bool hovered_ = false;
    hba::ui::FocusVisibility focusCue_;
};

// A patch of a display you can take hold of. Sideways and up-down each move a parameter (or both
// move the same one); an axis can instead follow the pointer absolutely, as on a frequency plot.
// It is a control like any other: right-click for its modulation, double-click to reset.
class DragPad final : public visage::Frame {
  public:
    using Pick = std::function<std::optional<int>()>;

    DragPad(Context& ctx, Pick x, Pick y, float xSign = 1.0f, float ySign = 1.0f)
        : ctx_(ctx), pickX_(std::move(x)), pickY_(std::move(y)), xSign_(xSign), ySign_(ySign) {}
    ~DragPad() override { finish(); }

    // Maps a position across the pad (0..1) straight to a value of the sideways parameter.
    void setAbsoluteX(std::function<float(float)> map) { absoluteX_ = std::move(map); }
    void setCursor(visage::MouseCursor cursor) { cursor_ = cursor; }

    void mouseEnter(const visage::MouseEvent&) override {
        const auto id = primary();
        ctx_.hoverParam = id ? static_cast<int>(*id) : -1;
        setCursorStyle(id ? cursor_ : visage::MouseCursor::Arrow);
    }
    void mouseExit(const visage::MouseEvent&) override {
        ctx_.hoverParam = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (open_)
            return;
        x_ = pickX_ ? pickX_() : std::nullopt;
        y_ = pickY_ ? pickY_() : std::nullopt;
        if (!x_ && !y_)
            return;
        if (e.shouldTriggerPopup()) {
            showAxesMenu(ctx_, *this, x_.value_or(-1), y_.value_or(-1), e.position);
            return;
        }
        if (x_ && y_ && *x_ == *y_)
            y_.reset();                        // one parameter on both axes
        both_ = pickX_ && pickY_ && !y_ && x_; // ... in which case up-down moves it too
        auto& m = ctx_.model;
        const bool afterJump = jumped_;
        jumped_ = false;
        for (const auto& p : {x_, y_}) {
            if (p)
                ctx_.settle(*p); // a scale still gliding on this parameter lets go first
        }
        if (e.repeatClickCount() >= 2) {
            // One step for the whole reset. If the first click of this double-click already
            // jumped the value, the reset joins that step instead of adding another.
            if (afterJump) {
                for (const auto& p : {x_, y_}) {
                    if (p)
                        m.beginJoined(*p);
                }
            } else if (x_ && y_) {
                m.beginPair(*x_, *y_);
            } else {
                m.begin(x_ ? *x_ : *y_);
            }
            for (const auto& p : {x_, y_}) {
                if (p)
                    m.set(*p, m.param(*p).def);
            }
            if (x_ && y_)
                m.endPair(*x_, *y_);
            else
                m.end(x_ ? *x_ : *y_);
            return;
        }
        if (x_ && y_)
            m.beginPair(*x_, *y_);
        else
            m.begin(x_ ? *x_ : *y_);
        open_ = true;
        lastX_ = e.position.x;
        lastY_ = e.position.y;
        if (x_ && absoluteX_ && !jump_.keep(ctx_, e.position))
            jumpTo(e.position.x);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!open_ || jump_.rests(e.position))
            return;
        const float fine = e.isShiftDown() ? 0.1f : 1.0f;
        const float dx = (e.position.x - lastX_) / std::max(1.0f, width()) * fine;
        const float dy = (e.position.y - lastY_) / std::max(1.0f, height()) * fine;
        lastX_ = e.position.x;
        lastY_ = e.position.y;
        auto& m = ctx_.model;
        const auto nudge = [&m](int id, float delta) {
            const auto& s = m.param(id);
            const float n = hba::core::toNormalisedLogSkew(m.get(id), s.min, s.max, s.def, s.skew, true);
            m.set(id, hba::core::fromNormalisedLogSkew(std::clamp(n + delta, 0.0f, 1.0f), s.min, s.max, s.def, s.skew,
                                                       true));
        };
        if (x_) {
            if (absoluteX_)
                jumpTo(e.position.x);
            else
                nudge(*x_, dx * xSign_ - (both_ ? dy * ySign_ : 0.0f));
        }
        if (y_)
            nudge(*y_, -dy * ySign_);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (jump_.lift(e.isCancelled()) && open_)
            jumpTo(jump_.from().x);
        finish();
    }

  private:
    std::optional<int> primary() const {
        if (auto id = pickX_ ? pickX_() : std::nullopt)
            return id;
        return pickY_ ? pickY_() : std::nullopt;
    }

    void jumpTo(float x) {
        ctx_.model.set(*x_, absoluteX_(std::clamp(x / std::max(1.0f, width()), 0.0f, 1.0f)));
        jumped_ = true;
    }

    void finish() {
        if (!open_)
            return;
        open_ = false;
        if (x_ && y_)
            ctx_.model.endPair(*x_, *y_);
        else
            ctx_.model.end(x_ ? *x_ : *y_);
    }

    Context& ctx_;
    Pick pickX_, pickY_;
    float xSign_, ySign_;
    std::function<float(float)> absoluteX_;
    visage::MouseCursor cursor_ = visage::MouseCursor::Dragging;
    std::optional<int> x_, y_;
    bool open_ = false, both_ = false;
    JumpPress jump_;
    bool jumped_ = false; // the last press set a value absolutely (see the double-click reset)
    float lastX_ = 0.0f, lastY_ = 0.0f;
};

} // namespace hba::kit
