// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum studio kit theme: near-black optical chrome, crisp ink, and Continuum's luminous
// citrine-gold light (OKLCH hue 82°, in the open arc between Livecut 43° and Datum 130°).
#pragma once

#include "cn/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>

namespace cn::ui {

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

inline constexpr float kHue = 82.0f;

// The routing stations along the bottom of the stage; Motion and Library are pages beside them.
enum class Focus { transport = 0, corpus = 1, sculpt = 2, guard = 3, filter = 4, motion = 5, library = 6 };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "The stations are the Focus values before motion");
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::transport;
    Focus beforeLibrary = Focus::transport;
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

} // namespace cn::ui
