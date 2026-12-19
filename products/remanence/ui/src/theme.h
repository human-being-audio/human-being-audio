// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Remanence on the studio kit: ink on near-black with Oxide Gold-Ochre (OKLCH hue 68) for ferromagnetic
// tape hysteresis and selected chrome, warm copper-amber (hue 46) for flux saturation, and slate-teal
// (hue 196) for the 4-head dub loop and Kronecker scattering.
#pragma once

#include "rm/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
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
using hba::kit::Key;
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

enum class Focus { tape, heads, dub, space, tone, output, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::tape, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace rm::ui
