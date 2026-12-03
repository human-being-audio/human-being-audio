// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench studio kit theme: near-black optical chrome, crisp ink, and Bench's Blueprint Cobalt
// accent light (OKLCH hue 238° — centered cleanly in the 50° open arc between Prism Vein 212° and Cutline 262°).
#pragma once

#include "bn/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>

namespace bn::ui {

using hba::kit::caps;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 238.0f;

// Six workbench stations + Motion (Mod 1..6, Matrix, Responses) & Preset Library.
enum class Focus { split = 0, laneA = 1, laneB = 2, laneC = 3, lutLab = 4, master = 5, motion = 6, library = 7 };
inline constexpr int kStationCount = 6;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::split;
    Focus beforeLibrary = Focus::split;
    int motionTab = 0; // 0..5 = Mod 1..6, 6 = Matrix, 7 = Responses

    void setFocus(Focus f) { focus = f; }

    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }

    void setMotion(int tab) {
        motionTab = tab;
        focus = Focus::motion;
    }
};

} // namespace bn::ui
