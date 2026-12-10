// SPDX-License-Identifier: AGPL-3.0-or-later
// Catenary visual grammar on hba_studio_kit: obsidian canvas (#09090b), Incandescent Cerise / Laser Rose-Coral
// (OKLCH hue 334 deg) for the catenary waveguide & exciter, Ice-Teal (192 deg) for the 16-mode Chladni body &
// formant skirt, and Liquid Amber (52 deg) for Morph & Free EG gestures.
#pragma once

#include "ct/ui/model.h"

#include <hba/core/hash.h>
#include <hba/core/note_name.h>
#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace ct::ui {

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

inline constexpr float kHue = 334.0f;     // Incandescent Cerise / Laser Rose-Coral (canonical product accent)
inline constexpr float kTealHue = 192.0f; // Ice-Teal / Chladni Cyan (16-mode Modal Body & Formant Cavity)
inline constexpr float kAmberHue = 52.0f; // Liquid Amber (1-Gesture Morph & Free EG Gesture Looper)

inline unsigned ceriseLight() { return hba::kit::oklchArgb(kHue, 0.78f, 0.145f); }
inline unsigned tealLight() { return hba::kit::oklchArgb(kTealHue, 0.79f, 0.12f); }
inline unsigned amberLight() { return hba::kit::oklchArgb(kAmberHue, 0.80f, 0.13f); }

inline unsigned modalFilamentArgb(float index01, float energy01) {
    const float t = std::clamp(index01, 0.0f, 1.0f);
    const float e = std::clamp(energy01, 0.0f, 1.0f);
    const float hue = lerp(kHue, kTealHue, t);
    const float L = std::clamp(0.46f + 0.34f * e, 0.25f, 0.94f);
    const float C = std::clamp(0.08f + 0.07f * e, 0.04f, 0.16f);
    return hba::kit::oklchArgb(hue, L, C);
}

inline std::string midiNoteName(int midi) { return hba::core::midiNoteName(std::clamp(midi, 0, 127)); }

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { exciter, resonator, bodyForm, space, voicing, gestures, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::exciter;
    Focus beforeLibrary = Focus::exciter;
    int motionTab = 0;
    int freeLane = 0;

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

inline int choiceOf(const Context& ctx, ParamId id) {
    const auto& p = ctx.model.param(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(p.choices.size()) - 1));
}
inline bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }

} // namespace ct::ui
