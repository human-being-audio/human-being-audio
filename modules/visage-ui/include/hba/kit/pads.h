// SPDX-License-Identifier: GPL-3.0-or-later
// Two more controls: a choice with too many options for a token row (caption, value and a menu), and
// a patch of a display you can take hold of (a wavetable to scrub, a filter curve as an XY pad).
#pragma once

#include "controls.h"
#include "learn.h"
#include "mod.h"

#include <hba/core/param_math.h>

#include <optional>

namespace hba::kit {

// A choice with too many options for a token row: caption, current value, and a menu on click.
class Chooser final : public ParamFrame {
  public:
    Chooser(Context& context, int id, std::string caption) : ParamFrame(context, id), caption_(std::move(caption)) {}
    template <ParamEnum E>
    Chooser(Context& context, E id, std::string caption) : Chooser(context, static_cast<int>(id), std::move(caption)) {}

    // When this returns false the choice recedes: nothing is reading it right now.
    void setRelevant(std::function<bool()> provider) { relevant_ = std::move(provider); }

    void tick() override {
        hover_.target = active() ? 1.0f : 0.0f;
        if (hover_.step(context_.dt, 0.05f))
            redraw();
        if (relevant_) {
            presence_.target = relevant_() || active() ? 1.0f : 0.3f;
            if (!primed_)
                presence_.value = presence_.target;
            presence_.step(context_.dt, 0.07f);
            if (!primed_ || std::abs(presence_.value - shownPresence_) > 0.004f) {
                shownPresence_ = presence_.value > 0.996f ? 1.0f : presence_.value;
                setAlphaTransparency(shownPresence_);
                redraw();
            }
            primed_ = true;
        }
        ParamFrame::tick();
    }

  private:
    void paint(visage::Canvas& canvas) override {
        const auto& ctx = context_;
        const float h = height();
        const float cw = caps(canvas, ctx, caption_, 0.0f, (h - ctx.px(12.0f)) * 0.5f, ctx.px(12.0f), 0.5f);
        const float x = cw + ctx.px(12.0f);
        const std::string value = this->text();
        const float vw = textWidth(ctx, value, 12.5f, Weight::medium);
        hba::kit::text(canvas, ctx, value, x, 0.0f, vw + ctx.px(6.0f), h, 12.5f, 0.92f + 0.08f * hover_.value,
                       Weight::medium);
        const float cx = x + vw + ctx.px(11.0f), cy = h * 0.5f;
        canvas.setColor(ctx.theme.inkA(0.5f + 0.4f * hover_.value));
        canvas.segment(cx - ctx.px(3.5f), cy - ctx.px(2.0f), cx, cy + ctx.px(2.0f), ctx.px(1.2f), true);
        canvas.segment(cx, cy + ctx.px(2.0f), cx + ctx.px(3.5f), cy - ctx.px(2.0f), ctx.px(1.2f), true);
        if (const float mw = learnMarkWidth(ctx, id()); mw > 0.0f)
            drawLearnMark(canvas, ctx, id(), std::min(cx + ctx.px(12.0f), width() - mw), 0.0f, h);
    }

    std::string caption_;
    std::function<bool()> relevant_;
    Smooth hover_, presence_;
    float shownPresence_ = 1.0f;
    bool primed_ = false;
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
        const auto id = primary();
        if (!id)
            return;
        if (e.shouldTriggerPopup()) {
            showControlMenu(ctx_, *this, *id, e.position);
            return;
        }
        x_ = pickX_ ? pickX_() : std::nullopt;
        y_ = pickY_ ? pickY_() : std::nullopt;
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
        if (x_ && absoluteX_) {
            m.set(*x_, absoluteX_(std::clamp(e.position.x / std::max(1.0f, width()), 0.0f, 1.0f)));
            jumped_ = true;
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!open_)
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
                m.set(*x_, absoluteX_(std::clamp(e.position.x / std::max(1.0f, width()), 0.0f, 1.0f)));
            else
                nudge(*x_, dx * xSign_ - (both_ ? dy * ySign_ : 0.0f));
        }
        if (y_)
            nudge(*y_, -dy * ySign_);
    }

    void mouseUp(const visage::MouseEvent&) override { finish(); }

  private:
    std::optional<int> primary() const {
        if (auto id = pickX_ ? pickX_() : std::nullopt)
            return id;
        return pickY_ ? pickY_() : std::nullopt;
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
    bool jumped_ = false; // the last press set a value absolutely (see the double-click reset)
    float lastX_ = 0.0f, lastY_ = 0.0f;
};

} // namespace hba::kit
