// SPDX-License-Identifier: AGPL-3.0-or-later
// Strike Body's look: the studio's ink on near-black, and one light, Strike Body's own hue (OKLCH 350, the
// same number its website card uses, clear of the kit's alert red at 28). The editor's context adds the
// deck's focus to the kit's.
#pragma once

#include "sb/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>

#include <functional>

namespace sb::ui {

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

inline constexpr float kHue = 350.0f;

// The hit, from what plays it to what leaves, and the pages beyond it.
enum class Focus { play, body, shell, wire, punch, drive, output, motion, library };
inline constexpr int kStationCount = 7;
// The motion tabs: a drawn curve's page (Env 1, Env 2, LFO), the matrix, the responses.
inline constexpr int kMatrixTab = kModCurveCount;
inline constexpr int kResponsesTab = kModCurveCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::env1); // what Alt-drag sets until another is picked
    }

    Model& model;
    Focus focus = Focus::body;
    Focus beforeLibrary = Focus::body;
    int motionTab = 0;
    std::function<void()> onFocusChanged;

    void setFocus(Focus f) {
        if (f == focus)
            return;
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

    void setMotion(int tab) {
        if (focus == Focus::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = Focus::motion;
        if (onFocusChanged)
            onFocusChanged();
    }
};

} // namespace sb::ui
