// Tract Form's look: the studio's ink on near-black, and one light, Tract Form's own hue (OKLCH 194,
// the same number its website card uses). The editor's context adds the deck's focus to the kit's.
#pragma once

#include "tf/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/text.h>

#include <functional>

namespace tf::ui {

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

inline constexpr float kHue = 194.0f;

// The signal path, left to right (from the note played to what leaves), and the pages beyond it.
enum class Focus { play, voices, tract, fold, filter, sculpt, sub, output, motion, library };
inline constexpr int kStationCount = 8;
// The motion tabs: a modulator's page (0..5), the matrix (6), the responses (7).
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1); // what Alt-drag sets until another is picked
    }

    Model& model;
    Focus focus = Focus::voices;
    Focus beforeLibrary = Focus::voices;
    int motionTab = 0; // 0..5 a modulator, 6 the matrix, 7 the responses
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

} // namespace tf::ui
