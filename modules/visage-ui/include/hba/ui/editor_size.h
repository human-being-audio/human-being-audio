// SPDX-License-Identifier: GPL-3.0-or-later
// How big a studio editor is shown. It is drawn at its design size (the kit frame is 1280 x 800) and shown at a
// scale: one of the size menu's steps, or wherever a corner drag left it. It opens at the largest step up to 100 %
// that fits the screen it opens on with the DAW's frame around it, and the smallest screen it must open on whole
// is a 1366 x 768 laptop.
#pragma once

#include <array>

namespace hba::ui {

struct EditorExtent {
    int width = 0;
    int height = 0;
};

// The size menu's steps, in percent.
inline constexpr std::array<int, 8> kEditorScalePercents{70, 80, 90, 100, 125, 150, 175, 200};
inline constexpr double kMinEditorScale = kEditorScalePercents.front() / 100.0;
inline constexpr double kMaxEditorScale = kEditorScalePercents.back() / 100.0;

inline constexpr EditorExtent kSmallestScreen{1366, 768};
// What the system keeps of that screen: the Windows taskbar, taller than the macOS menu bar.
inline constexpr EditorExtent kSystemBars{0, 40};
// What a DAW puts around a plug-in's editor: a title bar and a toolbar row above it, and its borders.
inline constexpr EditorExtent kHostFrame{16, 72};
inline constexpr EditorExtent kSmallestWorkArea{kSmallestScreen.width - kSystemBars.width,
                                                kSmallestScreen.height - kSystemBars.height};

constexpr EditorExtent scaledExtent(EditorExtent design, double scale) {
    return {static_cast<int>(design.width * scale + 0.5), static_cast<int>(design.height * scale + 0.5)};
}

// Whether an editor this big opens whole, host frame and all, on a screen whose work area (the screen less its
// system bars) is `workArea`.
constexpr bool fitsWorkArea(EditorExtent editor, EditorExtent workArea) {
    return editor.width + kHostFrame.width <= workArea.width && editor.height + kHostFrame.height <= workArea.height;
}

// The largest step up to 100 % at which the editor fits the work area; the smallest step if none does.
constexpr int openingPercent(EditorExtent design, EditorExtent workArea) {
    int best = kEditorScalePercents.front();
    for (const int percent : kEditorScalePercents)
        if (percent <= 100 && fitsWorkArea(scaledExtent(design, percent / 100.0), workArea))
            best = percent;
    return best;
}

// A scale read back from a session or a settings file; anything else (a damaged file, NaN) is not one.
constexpr bool isEditorScale(double scale) {
    return scale >= kMinEditorScale - 1e-9 && scale <= kMaxEditorScale + 1e-9;
}

namespace detail {
// Reaching this while a design size is checked at compile time is the error: see EditorDesign.
inline void editorMustOpenWholeOnA1366x768Screen() {}
} // namespace detail

// A product's design size, checked where it is written: at the step it opens at on a 1366 x 768 screen, the
// editor fits that screen with the DAW's frame around it. A design that does not fails to compile.
struct EditorDesign {
    EditorExtent extent;

    consteval EditorDesign(int width, int height) : extent{width, height} {
        if (!fitsWorkArea(scaledExtent(extent, openingPercent(extent, kSmallestWorkArea) / 100.0), kSmallestWorkArea))
            detail::editorMustOpenWholeOnA1366x768Screen();
    }
};

// The kit frame (1280 x 800) on a 1366 x 768 laptop and a 1280 x 800 MacBook, a 1440 x 900 MacBook Air and a
// 1920 x 1080 monitor, each less its system bars.
static_assert(openingPercent({1280, 800}, kSmallestWorkArea) == 80);
static_assert(openingPercent({1280, 800}, {1280, 775}) == 80);
static_assert(openingPercent({1280, 800}, {1440, 875}) == 100);
static_assert(openingPercent({1280, 800}, {1920, 1040}) == 100);

} // namespace hba::ui
