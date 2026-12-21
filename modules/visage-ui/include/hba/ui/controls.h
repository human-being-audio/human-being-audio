// SPDX-License-Identifier: GPL-3.0-or-later
// Shared Visage control pieces: the keyboard focus cue, meter dB conversion and the Linux file-drag pointer release.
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
// the control, Tab reaching it included, brings the cue back.
struct FocusVisibility {
    bool visible = false;
    bool byClick = false;
    void changed(bool focused, bool clicked) {
        if (focused && (clicked || pressing))
            byClick = true;
        else if (focused && tabbing)
            byClick = false;
        visible = focused && !byClick;
    }
    // True only while the editor's window moves the focus on Tab: Visage tells the control it reaches exactly as it
    // tells one whose window came back to the front.
    static inline bool tabbing = false;
    // True only while a finger's press moves it, for the same reason.
    static inline bool pressing = false;
    void keyboardUsed() {
        byClick = false;
        visible = true;
    }
};

} // namespace hba::ui
