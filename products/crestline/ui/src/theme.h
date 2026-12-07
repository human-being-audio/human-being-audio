// SPDX-License-Identifier: AGPL-3.0-or-later
// Crestline on the studio kit: ink on near-black, warmed by Solar Amber (OKLCH hue 54, 26 deg clear of kit alert
// red 28) for the loudness horizon, clip transfer and ceiling; Ice Cyan (hue 195) for Stage 1 Chirp dispersion;
// and Emerald (hue 142) for psychoacoustically masked Bark headroom and OTT upward expansion.
#pragma once

#include "cr/ui/model.h"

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

namespace cr::ui {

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

inline constexpr float kHue = 54.0f;
inline constexpr float kChirpHue = 195.0f;
inline constexpr float kMaskHue = 142.0f;

inline unsigned amberColour() { return hba::kit::oklchArgb(kHue); }
inline unsigned chirpColour() { return hba::kit::oklchArgb(kChirpHue, 0.78f, 0.14f); }
inline unsigned maskColour() { return hba::kit::oklchArgb(kMaskHue, 0.76f, 0.14f); }

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { chirp, multiband, clip, limit, output, motion, library };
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
    Focus focus = Focus::chirp;
    Focus beforeLibrary = Focus::chirp;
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

} // namespace cr::ui
