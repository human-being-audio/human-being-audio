// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Peak Mantle on the studio kit: ink on near-black, warmed by Solar Amber (OKLCH hue 54, 26 deg clear of kit alert
// red 28) for the loudness horizon, clip transfer and ceiling; Ice Cyan (hue 195) for Stage 1 Chirp dispersion;
// and Emerald (hue 142) for psychoacoustically masked Bark headroom and OTT upward expansion.
#pragma once

#include "cr/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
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
using hba::kit::Key;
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

enum class Focus { chirp, multiband, clip, limit, output, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::chirp, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace cr::ui
