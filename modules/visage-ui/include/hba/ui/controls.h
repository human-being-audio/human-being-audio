// SPDX-License-Identifier: GPL-3.0-or-later
// Shared Visage control pieces: the keyboard focus cue, the action button base, meter dB conversion and the
// Linux file-drag pointer release.
#pragma once

#include <hba/ui/accessible_controls.h>

#include <hba/ui/theme.h>
#include <visage/ui.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>

namespace hba::ui {

#if defined(__linux__)
void releasePointerForFileDrag(visage::Frame& source, const visage::MouseEvent& event);
#endif

inline constexpr float kUiPi = 3.14159265f;

inline constexpr float kMeterSilenceDb = -100.0f;

// Linear peak to dB for meters: anything at or below 1e-5 (and non-finite input) reads -100 dB.
inline float linearToDb(float linear) noexcept {
    return std::isfinite(linear) && linear > 1.0e-5f ? 20.0f * std::log10(linear) : kMeterSilenceDb;
}

// The keyboard focus cue: a quiet hairline, so it marks the control without hiding what it shows.
inline void drawKeyboardFocus(visage::Canvas& canvas, const visage::Frame& control, float scale) {
    if (!control.hasKeyboardFocus())
        return;
    canvas.setColor(colour::withAlpha(colour::text, 0.42f));
    canvas.roundedRectangleBorder(0, 0, control.width(), control.height(), 4 * scale, std::max(1.0f, 1.0f * scale));
}

// Focus reached from the keyboard shows the cue; focus taken by a click does not, as with
// :focus-visible on the web. A control that was clicked also leaves Return and Space to the host
// (Space is a DAW's transport), keeping only its own arrow nudges. A click is remembered across the
// window losing and regaining focus (which hands focus back without a click); using the keyboard on
// the control brings the cue back.
struct FocusVisibility {
    bool visible = false;
    bool byClick = false;
    void changed(bool focused, bool clicked) {
        if (focused && clicked)
            byClick = true;
        visible = focused && !byClick;
    }
    void keyboardUsed() {
        byClick = false;
        visible = true;
    }
};

template <typename ContextT> class ActionButtonBase : public visage::Frame, public ActionControl {
  public:
    ActionButtonBase(ContextT& ctx, std::string label, std::function<void()> onClick = {})
        : context_(ctx), label_(std::move(label)), onClick_(std::move(onClick)) {
        setName(label_);
        setAcceptsKeystrokes(true);
        onDraw() += [this](visage::Canvas& canvas) {
            if (focusCue_.visible)
                drawKeyboardFocus(canvas, *this, context_.scale);
        };
    }

    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

    void setEnabledState(bool enabled) {
        if (enabled_ == enabled)
            return;
        enabled_ = enabled;
        if (!enabled)
            pressed_ = hovered_ = false;
        setAcceptsKeystrokes(enabled);
        redraw();
    }

    void activate() override {
        if (enabled_ && onClick_)
            onClick_();
    }
    void setAccessibilityPrefix(std::string prefix) {
        accessibilityPrefix_ = std::move(prefix);
        updateAccessibleName();
    }
    void updateAccessibleName() {
        setName(accessibilityPrefix_.empty() ? label_ : accessibilityPrefix_ + " " + label_);
    }

    void setDragReady(bool ready) { dragReady_ = ready; }
    void setAlternateAction(std::function<void()> fn) { alternate_ = std::move(fn); }

    bool keyPress(const visage::KeyEvent& key) override {
        if (!enabled_ || key.isMainModifier() || focusCue_.byClick) // after a click, Space is the host's
            return false;
        if (key.keyCode() != visage::KeyCode::Return && key.keyCode() != visage::KeyCode::Space)
            return false;
        if (!key.isRepeat()) {
            if (key.isShiftDown() && alternate_)
                alternate_();
            else
                activate();
        }
        return true;
    }

    void setLabel(std::string next) {
        if (label_ != next) {
            label_ = std::move(next);
            updateAccessibleName();
            redraw();
        }
    }

    void setAccent(unsigned argb) {
        if (accent_ != argb) {
            accent_ = argb;
            redraw();
        }
    }

    void setActive(bool on) {
        if (active_ != on) {
            active_ = on;
            redraw();
        }
    }

    void setOnRightClick(std::function<void()> cb) { onRightClick_ = std::move(cb); }
    void setOnDragOut(std::function<void()> cb) { onDragOut_ = std::move(cb); }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = enabled_;
        redraw();
    }

    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!enabled_)
            return;
        // No requestKeyboardFocus() here: Visage focuses a clicked frame that takes keystrokes, and
        // says it was a click, so the cue stays hidden and Space stays with the host.
        if (e.shouldTriggerPopup()) {
            if (onRightClick_)
                onRightClick_();
            return;
        }
        pressed_ = true;
        draggedOut_ = false;
        pressPos_ = e.position;
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_ || !dragReady_ || draggedOut_ || !onDragOut_)
            return;
        const float dx = e.position.x - pressPos_.x;
        const float dy = e.position.y - pressPos_.y;
        const float thresh = context_.px(5.0f);
        if (dx * dx + dy * dy >= thresh * thresh) {
            draggedOut_ = true;
            pressed_ = false;
            redraw();
#if defined(__linux__)
            releasePointerForFileDrag(*this, e);
#endif
            onDragOut_();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        const bool fire = enabled_ && pressed_ && !draggedOut_ && localBounds().contains(e.position);
        pressed_ = false;
        draggedOut_ = false;
        redraw();
        if (fire && onClick_)
            onClick_();
    }

  protected:
    ContextT& context_;
    std::string label_;
    unsigned accent_ = colour::text;
    bool enabled_ = true;
    std::string accessibilityPrefix_;
    bool dragReady_ = true;
    bool active_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    bool draggedOut_ = false;
    FocusVisibility focusCue_;
    visage::Point pressPos_{};
    std::function<void()> alternate_;
    std::function<void()> onClick_;
    std::function<void()> onRightClick_;
    std::function<void()> onDragOut_;
};

} // namespace hba::ui
