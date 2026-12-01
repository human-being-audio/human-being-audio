// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence "Spectral Bench" design tokens: monochrome chrome, one accent, and a spectral palette
// reserved for the signal itself.
#pragma once

#include "vl/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vl::ui {

using hba::ui::Live;
using hba::ui::Weight;
// The studio kit's type voices and motion helpers, under Valence's names.
using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::font;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::noteName;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::Spring;
using hba::kit::tabular;
using hba::kit::tabularWidth;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;

// What the lower deck is showing. The bench selects it; the deck follows.
enum class Focus { source, filter1, saturate, filter2, space, output, motion, library };
enum class MotionTab { ampEnv, filtEnv, lfo1, lfo2, matrix, responses };

class StageSpectra;

// Valence's editor context: the studio kit's (model, scale, clock, modulation state, hooks) plus the
// deck's focus. `model` is Valence's own model, the same object the kit sees through its interface.
struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        selectedSource = static_cast<int>(ModSource::lfo1); // what Alt-drag sets until another is picked
    }

    Model& model;
    // The bench's measured light at every stage, for deck pages that show the same signal. Null
    // until the bench exists.
    const StageSpectra* spectra = nullptr;

    Focus focus = Focus::filter1;
    Focus beforeLibrary = Focus::filter1;
    MotionTab motionTab = MotionTab::lfo1;
    int sourceTab = 0; // 0 = Osc 1, 1 = Osc 2, 2 = Sub and noise
    std::function<void()> onFocusChanged;

    float px(float designPixels) const { return designPixels * scale; }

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

    void setMotion(MotionTab tab) {
        if (focus == Focus::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = Focus::motion;
        if (onFocusChanged)
            onFocusChanged();
    }
};

namespace colour {
using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;

inline constexpr unsigned bg = 0xff09090bu;     // deck and chrome
inline constexpr unsigned bgDeep = 0xff040405u; // bench edges
inline constexpr unsigned bgLift = 0xff101013u; // bench centre
inline constexpr unsigned ink = 0xfff3f1ecu;    // all type and line work
inline constexpr unsigned accent = 0xffff5a2au; // index lines, playheads, the selected thing
inline constexpr unsigned alert = 0xffff453au;  // limiter / clip only
inline constexpr unsigned glassDark = 0xff000000u;

inline unsigned inkA(float alpha) { return withAlpha(ink, alpha); }
inline unsigned accentA(float alpha) { return withAlpha(accent, alpha); }
} // namespace colour

// The spectral palette: 0 = lowest audible, 1 = highest. Only the signal is ever drawn with it.
inline unsigned spectralArgb(float t) {
    struct Stop {
        float t;
        unsigned c;
    };
    static constexpr Stop kStops[] = {{0.0f, 0xffff2d2du},  {0.2f, 0xffff7a1au}, {0.38f, 0xffffd21au},
                                      {0.55f, 0xff3ddc6au}, {0.7f, 0xff25c6ffu}, {0.85f, 0xff3a6bffu},
                                      {1.0f, 0xffa64bffu}};
    const float u = std::clamp(t, 0.0f, 1.0f);
    for (std::size_t i = 1; i < std::size(kStops); ++i) {
        if (u <= kStops[i].t)
            return hba::ui::colour::lerpArgb(kStops[i - 1].c, kStops[i].c,
                                             (u - kStops[i - 1].t) / (kStops[i].t - kStops[i - 1].t));
    }
    return kStops[std::size(kStops) - 1].c;
}

// Frequency <-> position on the spectral axis (40 Hz .. 20 kHz, logarithmic).
inline constexpr float kSpecLowHz = 40.0f;
inline constexpr float kSpecHighHz = 20000.0f;
inline float hzToSpec(float hz) {
    return std::clamp(std::log(std::max(hz, 1.0f) / kSpecLowHz) / std::log(kSpecHighHz / kSpecLowHz), 0.0f, 1.0f);
}
inline float specToHz(float t) { return kSpecLowHz * std::pow(kSpecHighHz / kSpecLowHz, std::clamp(t, 0.0f, 1.0f)); }

// The ping-pong delay's repeats as the engine makes them: the left head reads at T and the right
// at 0.75 T, each fed from the other's output at 0.42. `time` is seconds after the dry sound.
struct Echo {
    float time = 0.0f, gain = 0.0f;
    bool right = false;
};
inline constexpr int kEchoGenerations = 6;
inline std::array<Echo, 2 * kEchoGenerations> delayEchoes(float delaySeconds) {
    const float t = std::clamp(delaySeconds, 0.03f, 1.15f);
    std::array<Echo, 2 * kEchoGenerations> out{};
    float left = t, right = 0.75f * t, gain = 1.0f;
    for (int n = 0; n < kEchoGenerations; ++n) {
        out[static_cast<std::size_t>(2 * n)] = {left, gain, false};
        out[static_cast<std::size_t>(2 * n + 1)] = {right, gain, true};
        const float nextLeft = right + t, nextRight = left + 0.75f * t;
        left = nextLeft;
        right = nextRight;
        gain *= 0.42f;
    }
    return out;
}

} // namespace vl::ui
