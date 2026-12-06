// SPDX-License-Identifier: AGPL-3.0-or-later
// Aperture on the studio kit: ink on near-black, and two calibrated lights for the hybrid acoustic chambers:
// cobalt cyan-blue (OKLCH hue 225) for Dark Velvet Noise and selected chrome, luminous aqua-teal (hue 190) for
// the 8x8 Kronecker FDN, and soft violet (hue 285) for nonlinear Shimmer harmonics.
#pragma once

#include "ap/ui/model.h"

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

namespace ap::ui {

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

inline constexpr float kHue = 225.0f;
inline constexpr float kFdnHue = 188.0f;
inline constexpr float kShimmerHue = 282.0f;

inline unsigned dvnColour() { return hba::kit::oklchArgb(kHue); }
inline unsigned fdnColour() { return hba::kit::oklchArgb(kFdnHue, 0.78f, 0.14f); }
inline unsigned shimmerColour() { return hba::kit::oklchArgb(kShimmerHue, 0.74f, 0.15f); }

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { envelope, space, shimmer, tone, output, motion, library };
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
    Focus focus = Focus::envelope;
    Focus beforeLibrary = Focus::envelope;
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

} // namespace ap::ui
