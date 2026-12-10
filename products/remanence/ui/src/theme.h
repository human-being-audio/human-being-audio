// SPDX-License-Identifier: AGPL-3.0-or-later
// Remanence on the studio kit: ink on near-black with Oxide Gold-Ochre (OKLCH hue 68) for ferromagnetic
// tape hysteresis and selected chrome, warm copper-amber (hue 46) for flux saturation, and slate-teal
// (hue 196) for the 4-head dub loop and Kronecker scattering.
#pragma once

#include "rm/ui/model.h"

#include <hba/core/hash.h>
#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace rm::ui {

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

inline constexpr float kHue = 68.0f;
inline constexpr float kFluxHue = 46.0f;
inline constexpr float kDubHue = 196.0f;

inline unsigned oxideColour() { return hba::kit::oklchArgb(kHue); }
inline unsigned fluxColour() { return hba::kit::oklchArgb(kFluxHue, 0.78f, 0.14f); }
inline unsigned dubColour() { return hba::kit::oklchArgb(kDubHue, 0.76f, 0.13f); }

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { tape, heads, dub, space, tone, output, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::tape;
    Focus beforeLibrary = Focus::tape;
    int motionTab = 0;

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

} // namespace rm::ui
