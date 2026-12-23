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
    constexpr bool operator==(const EditorExtent&) const = default;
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

// The design at the largest scale that fits `area` whole. iOS gives an editor an area of the host's own shape, and
// the design is shown inside it.
constexpr EditorExtent fittedExtent(EditorExtent design, EditorExtent area) {
    if (design.width <= 0 || design.height <= 0 || area.width <= 0 || area.height <= 0)
        return {};
    const long long byWidth = static_cast<long long>(area.width) * design.height;
    const long long byHeight = static_cast<long long>(area.height) * design.width;
    if (byWidth <= byHeight)
        return {area.width, static_cast<int>(byWidth / design.width)};
    return {static_cast<int>(byHeight / design.height), area.height};
}

// An editor narrower than this, in points, with fingers (an iPad app in Split View or Slide Over, or a Stage Manager
// window), shows its product's narrow layout where it has one: one column, kNarrowColumn design pixels across at a
// scale of 1, shown at the window's width between kNarrowMinScale and kNarrowMaxScale.
inline constexpr float kNarrowBelow = 700.0f;
inline constexpr float kNarrowColumn = 440.0f;
inline constexpr float kNarrowMinScale = 0.75f;
inline constexpr float kNarrowMaxScale = 1.25f;
// A window shorter than this (a phone on its side) draws the column no larger than at 1: more of it shows at a time.
inline constexpr float kShortBelow = 400.0f;

constexpr float narrowScale(float width, float height) {
    const float scale = width / kNarrowColumn;
    const float most = height < kShortBelow ? 1.0f : kNarrowMaxScale;
    return scale < kNarrowMinScale ? kNarrowMinScale : (scale > most ? most : scale);
}

// A third of an 11-inch iPad's screen (320 pt), Slide Over (375 pt) and half the screen (590 pt).
static_assert(narrowScale(320.0f, 700.0f) == kNarrowMinScale);
static_assert(narrowScale(375.0f, 700.0f) > 0.85f && narrowScale(375.0f, 381.0f) < 0.86f);
static_assert(narrowScale(590.0f, 820.0f) == kNarrowMaxScale && narrowScale(699.0f, 321.0f) == 1.0f);

// With fingers, a deck's rows stand a finger apart whatever the scale, so the smaller the design is shown the more of
// it they take. Under this scale the last of them end up beneath the macro bar.
inline constexpr float kDeckMinScale = 0.78f;

// How many design pixels taller a deck is with fingers, which the stage above it gives up: enough at an iPad mini's
// scale on its side and above. Below that, also what the rows in its left column gain on the design, less the room the
// last one had to spare, down to the scale where the stage has no more to give.
constexpr float touchDeckGrowth(float scale) {
    constexpr float kLeast = 110.0f, kEnoughFrom = 0.885f, kRows = 4.0f, kFinger = 46.0f;
    if (scale >= kEnoughFrom || scale < kDeckMinScale)
        return kLeast;
    return kLeast + kRows * kFinger * (1.0f / scale - 1.0f / kEnoughFrom);
}
static_assert(touchDeckGrowth(1.0f) == 110.0f && touchDeckGrowth(1133.0f / 1280.0f) == 110.0f);
static_assert(touchDeckGrowth(1024.0f / 1280.0f) > 130.0f && touchDeckGrowth(834.0f / 1280.0f) == 110.0f);

// What an area shows of an editor, and how big: the design whole in it, or the editor's narrow column, where it has one
// and the design would be narrower than `least`, for want of width or of height (a phone on its side). `shown` is the
// design as it is shown there, with its deck away or not. The column has the area's whole height and scrolls. In an
// area wide but short it stands as wide as a column gets, since the window it is drawn in tells by its width alone.
struct EditorPart {
    bool column = false;
    EditorExtent extent;
};
constexpr EditorPart partShown(EditorExtent shown, EditorExtent area, bool hasColumn, float least = kNarrowBelow) {
    const auto whole = fittedExtent(shown, area);
    if (!hasColumn || whole.width <= 0 || static_cast<float>(whole.width) >= least)
        return {false, whole};
    const int widest = static_cast<int>(kNarrowBelow) - 1;
    return {true, {area.width < widest ? area.width : widest, area.height}};
}

// An iPad mini either way up shows the design with its deck away, Split View and a phone upright the column.
static_assert(!partShown({1280, 800}, {744, 1113}, true).column && !partShown({1280, 800}, {1133, 724}, true).column);
static_assert(partShown({1280, 800}, {590, 814}, true).column);
static_assert(partShown({1280, 800}, {402, 778}, true).extent == EditorExtent{402, 778});
// A phone on its side shows the column; an unfolded one upright too, and on its side the design, there with its deck
// away over an app's keys.
static_assert(partShown({1280, 800}, {750, 381}, true).extent == EditorExtent{699, 381});
static_assert(partShown({1280, 800}, {669, 917}, true).column && !partShown({1280, 800}, {951, 635}, true).column);
static_assert(!partShown({1280, 531}, {951, 386}, true).column);
// With its deck and fingers, an unfolded phone on its side is too small for the design, and an iPad mini on its is not.
static_assert(partShown({1280, 800}, {951, 575}, true, kDeckMinScale * 1280).extent == EditorExtent{699, 575});
static_assert(!partShown({1280, 800}, {1133, 640}, true, kDeckMinScale * 1280).column);
// Nor is it for an 11-inch iPad upright, which has the height for the column; a 13-inch one is wide enough.
static_assert(partShown({1280, 800}, {834, 1110}, true, kDeckMinScale * 1280).extent == EditorExtent{699, 1110});
static_assert(!partShown({1280, 800}, {1024, 1260}, true, kDeckMinScale * 1280).column);
// An editor without a column shows its design however small.
static_assert(partShown({1280, 800}, {402, 778}, false).extent == EditorExtent{402, 251});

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

// The kit frame on an 11-inch iPad Pro held upright (834 x 1210 pt), and in a wide strip such as a host's plug-in
// drawer (1024 x 335 pt).
static_assert(fittedExtent({1280, 800}, {834, 1210}).width == 834 &&
              fittedExtent({1280, 800}, {834, 1210}).height == 521);
static_assert(fittedExtent({1280, 800}, {1024, 335}).width == 536 &&
              fittedExtent({1280, 800}, {1024, 335}).height == 335);
static_assert(fittedExtent({1280, 800}, {0, 335}).width == 0);

} // namespace hba::ui
