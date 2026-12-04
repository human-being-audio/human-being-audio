// SPDX-License-Identifier: AGPL-3.0-or-later
// Conduit studio kit theme: near-black optical chrome, crisp ink, and Conduit's Magnetic Emerald
// accent light (OKLCH hue 148° — phosphor acoustic force-field green).
#pragma once

#include "cd/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>

namespace cd::ui {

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

inline constexpr float kHue = 148.0f;

// Six Force-Field stations + Motion (Mod 1..6, Matrix, Responses) & Preset Library.
enum class Focus {
    field = 0,
    parting = 1,
    subPhase = 2,
    stnGlue = 3,
    peerBus = 4,
    master = 5,
    motion = 6,
    library = 7
};
inline constexpr int kStationCount = 6;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::field;
    Focus beforeLibrary = Focus::field;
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

} // namespace cd::ui
