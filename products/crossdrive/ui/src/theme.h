// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "xd/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace xd::ui {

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

inline constexpr float kHue = 46.0f;
inline unsigned linkColour(std::size_t i) {
    static const std::array<unsigned, 4> kColours{
        hba::kit::oklchArgb(359.0f, 0.79f, 0.164f), hba::kit::oklchArgb(kHue, 0.80f, 0.166f),
        hba::kit::oklchArgb(74.0f, 0.845f, 0.151f), hba::kit::oklchArgb(38.0f, 0.95f, 0.036f)};
    return kColours[i];
}

enum class Focus { links, bands, curve, follow, output, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::links, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace xd::ui
