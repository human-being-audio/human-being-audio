// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Diptych on the studio kit: ink on near-black, and two lights, one for each filter: its own OKLCH hue 106 (a
// lime) for Filter 1 and for whatever is selected, and the hue across the wheel from it (a violet) for Filter 2.
// What the two make together is drawn in ink.
#pragma once

#include "dp/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace dp::ui {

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

inline constexpr float kHue = 106.0f;
inline constexpr float kSecondHue = 286.0f;

// A filter's light: Filter 1 the product's accent, Filter 2 the violet.
inline unsigned filterColour(int filter) {
    return filter == 0 ? hba::kit::oklchArgb(kHue) : hba::kit::oklchArgb(kSecondHue, 0.74f, 0.16f);
}

// What a picture shows, as one number: any change in what goes in changes it (FNV-1a over each value's bits), so a
// frame redraws when one of them moved and not otherwise.
// What the deck shows: a station, a Motion page, or the library.
enum class Focus { filter1, filter2, circuit, follow, output, motion, library };
enum class Source { valence, tract, diptych, halide, vernier };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::filter1, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int browsing = -1;
    Source bank = Source::valence;
    void browse(int filter);

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace dp::ui
