// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "st/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace st::ui {

using hba::kit::caps;
using hba::kit::hline;
using hba::kit::Key;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::text;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 286.0f;

enum class Focus { knobs, sound, track, motion, library };
inline constexpr int kStationCount = 3;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::knobs, .matrixTab = kMatrixTab, .voicing = Focus::track}) {
        selectedSource = static_cast<int>(ModSource::low);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace st::ui
