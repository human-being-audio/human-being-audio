// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage 2.0 studio kit theme: near-black chrome, crisp ink, and Lineage's own mineral emerald
// light (OKLCH hue 166°), plus five harmonious XY world accents.
#pragma once

#include "ln/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <functional>

namespace ln::ui {

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::Spring;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 166.0f;

// World accents for the 5 living XY canvases: harmonized with the 166° studio kit obsidian palette.
namespace worldColour {
inline constexpr unsigned sculpt = 0xfff0a242u;   // Molten Amber (Filter/Drive terrain)
inline constexpr unsigned reese = 0xff3ee0c4u;    // Lineage Mineral Sea-Emerald (166° flagship)
inline constexpr unsigned strata = 0xffe860b8u;   // Phosphor Strata Magenta (Multi-gen print)
inline constexpr unsigned disperse = 0xff4ad6e8u; // Refractive Glacial Cyan (Allpass caustics)
inline constexpr unsigned abyss = 0xff9d7cf8u;    // Sub-Harmonic Deep Violet (Gravitational core)
inline constexpr unsigned sub = 0xff3ee5a0u;      // Phase-Locked Sub Emerald

inline unsigned forProgram(int prog) {
    static constexpr std::array<unsigned, kPadProgramCount> kCols{sculpt, reese, strata, disperse, abyss};
    return kCols[static_cast<std::size_t>(std::clamp(prog, 0, kPadProgramCount - 1))];
}
} // namespace worldColour

// The 8 routing stations along the bottom of the stage, plus Motion (Mod 1..6, Matrix, Responses) & Library.
enum class Focus { play, core, filt1, drive, filt2, strata, sub, space, motion, library };
inline constexpr int kStationCount = 8;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::strata;
    Focus beforeLibrary = Focus::strata;
    int motionTab = 0; // 0..5 = Mod 1..6, 6 = Matrix, 7 = Responses
    std::function<void()> onFocusChanged;

    void setFocus(Focus f) {
        if (f == focus)
            return;
        focus = f;
        if (onFocusChanged)
            onFocusChanged();
    }

    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }

    void setMotion(int tab) {
        if (focus == Focus::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = Focus::motion;
        if (onFocusChanged)
            onFocusChanged();
    }
};

} // namespace ln::ui
