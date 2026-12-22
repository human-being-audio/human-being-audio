// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lumenverb on the studio kit: ink on near-black, and two calibrated lights for the hybrid acoustic chambers:
// cobalt cyan-blue (OKLCH hue 225) for Dark Velvet Noise and selected chrome, luminous aqua-teal (hue 190) for
// the 8x8 Kronecker FDN, and soft violet (hue 285) for nonlinear Shimmer harmonics.
#pragma once

#include "ap/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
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
using hba::kit::Key;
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

enum class Focus { envelope, space, shimmer, tone, output, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::envelope, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace ap::ui
