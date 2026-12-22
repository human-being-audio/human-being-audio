// SPDX-License-Identifier: GPL-3.0-or-later
// How an editor's menus and dialogs look, read by all that draw them: the kit's own menus (hba/ui/menu.h), inside the
// editor, the JUCE menus a desktop plug-in opens in windows of their own (hba/host/juce_menu.h) and the dialogs
// (hba/host/studio_dialog.h).
#pragma once

#include <hba/ui/theme.h>

namespace hba::ui {

// The editor's colours (hba::kit::Context::menuLook). Each menu and dialog keeps its own: one process can hold the
// editors of several products.
struct MenuLook {
    unsigned ground = 0;   // the menu's own
    unsigned ink = 0;      // its names, and fainter, its border and breaks
    unsigned accent = 0;   // the row under the pointer, and the mark
    unsigned onAccent = 0; // what is drawn on that row

    unsigned border() const { return colour::withAlpha(ink, 0.16f); }
    unsigned name() const { return colour::withAlpha(ink, 0.88f); }
    unsigned disabledName() const { return colour::withAlpha(ink, 0.42f); }
    unsigned rule() const { return colour::lerpArgb(ground, ink, 0.14f); }
    unsigned field() const { return colour::scaleRgb(ground, 0.5f); } // where a name is typed
};

// In logical pixels, whatever size the editor is shown at.
struct MenuMeasures {
    float row, font, padding, minWidth;

    // From a row's edge to its highlight, then from there to its name. The padding leaves the mark its column.
    static constexpr float kInset = 4.0f;
    constexpr float nameLeft() const { return kInset + padding; }
    constexpr float markCentre() const { return kInset + padding * 0.5f; }
};
inline constexpr MenuMeasures kPointerMenu{22.0f, 13.0f, 20.0f, 175.0f};

// The mark beside a chosen option, a tick, and beside the submenu that holds it, a dot: from the mark's centre, at
// kPointerMenu's type size.
struct MenuMark {
    struct Point {
        float x, y;
    };
    static constexpr Point kTick[] = {{-3.6f, 0.2f}, {-1.0f, 2.8f}, {3.6f, -2.8f}};
    static constexpr float kTickThickness = 1.5f;
    static constexpr float kDotRadius = 2.0f;
};

} // namespace hba::ui
