// SPDX-License-Identifier: AGPL-3.0-or-later
// Datum's look: the studio's ink on near-black and one light, Datum's own hue (OKLCH 130). The editor's
// context adds the deck's focus and each station's tab to the kit's.
#pragma once

#include "dt/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>

#include <algorithm>
#include <array>
#include <functional>

namespace dt::ui {

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 130.0f;

// The stations, in the order a kick is made: play and tune it, its core, its attack, its shape, its master and
// the bass it sits on, then the arrangement. Then the pages beyond them.
enum class Focus { play, core, impact, shape, master, compose, motion, library };
inline constexpr int kStationCount = 6;
// Each station's tabs.
inline constexpr std::array<int, kStationCount> kStationTabs{1, 3, 2, 3, 2, 1};
// The motion tabs: a modulator's page (Env 1, Env 2, LFO), the matrix, the responses.
inline constexpr int kMatrixTab = kModulatorCount;
inline constexpr int kResponsesTab = kModulatorCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::env1); // what Alt-drag sets until another is picked
    }

    Model& model;
    Focus focus = Focus::core;
    Focus beforeLibrary = Focus::core;
    std::array<int, kStationCount> tabs{};
    int motionTab = 0;
    std::function<void()> onFocusChanged;

    int tab(Focus f) const {
        const auto i = static_cast<std::size_t>(f);
        return i < tabs.size() ? tabs[i] : 0;
    }

    void setFocus(Focus f) {
        if (f == focus)
            return;
        focus = f;
        if (onFocusChanged)
            onFocusChanged();
    }

    void setTab(Focus f, int t) {
        const auto i = static_cast<std::size_t>(f);
        if (i >= tabs.size())
            return;
        const int clamped = std::clamp(t, 0, kStationTabs[i] - 1);
        if (focus == f && tabs[i] == clamped)
            return;
        tabs[i] = clamped;
        focus = f;
        if (onFocusChanged)
            onFocusChanged();
    }

    // The preset library takes over the deck; asking again returns to what was there.
    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }

    void setMotion(int t) {
        if (focus == Focus::motion && t == motionTab)
            return;
        motionTab = t;
        focus = Focus::motion;
        if (onFocusChanged)
            onFocusChanged();
    }
};

} // namespace dt::ui
