// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hitglide on the studio kit: ink on near-black with Signal Vermilion-Crimson (OKLCH hue 3, 25 deg clear of
// alert red) for ballistic impulse energy and selected chrome, Fusion Cyan (hue 192) for the 30 Hz temporal-fusion
// horizon & mono sub anchor, and Kinetic Gold (hue 44) for live playhead & Beat-1 lock highlights.
#pragma once

#include "rc/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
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
using hba::kit::Key;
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

enum class Focus { trajectory, capture, fusion, filter, space, output, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::trajectory, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace rc::ui
