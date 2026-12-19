// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Continuum on the studio kit: ink on near-black, its citrine light (OKLCH hue 82) for the sound as it moves and the
// selected thing, and a cool glass blue (hue 238) for the harmony it moves toward.
#pragma once

#include "cn/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace cn::ui {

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

inline constexpr float kHue = 82.0f;
inline constexpr float kTargetHue = 238.0f;

inline unsigned moveColour() { return hba::kit::oklchArgb(kHue); }
inline unsigned targetColour() { return hba::kit::oklchArgb(kTargetHue, 0.74f, 0.11f); }

enum class Focus { glide, target, stack, echo, output, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m) : StudioContext(m, kHue, {.home = Focus::glide, .matrixTab = kMatrixTab}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace cn::ui
