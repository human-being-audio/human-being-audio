// SPDX-License-Identifier: AGPL-3.0-or-later
// Recoil on the studio kit: ink on near-black with Signal Vermilion-Crimson (OKLCH hue 3, 25 deg clear of
// alert red) for ballistic impulse energy and selected chrome, Fusion Cyan (hue 192) for the 30 Hz temporal-fusion
// horizon & mono sub anchor, and Kinetic Gold (hue 44) for live playhead & Beat-1 lock highlights.
#pragma once

#include "rc/ui/model.h"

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

namespace rc::ui {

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

inline constexpr float kHue = 3.0f;
inline constexpr float kFusionHue = 192.0f;
inline constexpr float kApexHue = 44.0f;

inline unsigned crimsonColour() { return hba::kit::oklchArgb(kHue); }
inline unsigned fusionColour() { return hba::kit::oklchArgb(kFusionHue, 0.78f, 0.13f); }
inline unsigned apexColour() { return hba::kit::oklchArgb(kApexHue, 0.82f, 0.14f); }

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { trajectory, capture, fusion, filter, space, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::trajectory;
    Focus beforeLibrary = Focus::trajectory;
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

} // namespace rc::ui
