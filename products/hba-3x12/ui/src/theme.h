// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/ui/model.h"

#include <hba/core/note_name.h>
#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace hx::ui {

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

inline constexpr float kHue = 48.0f;
inline constexpr float kCyanHue = 192.0f;
inline unsigned ember() { return hba::kit::oklchArgb(kHue, 0.78f, 0.15f); }
inline unsigned ice() { return hba::kit::oklchArgb(kCyanHue, 0.82f, 0.10f); }
inline unsigned bandInk(std::size_t band) { return band == 0 ? ember() : (band == 1 ? 0xfff0d399u : ice()); }

enum class Focus { clocks, voices, filter1, shaper, filter2, envelopes, space, arp, vowel, motion, library };
inline constexpr int kStationCount = 9;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

// The groups the envelope page keeps the filter's and the Mod envelope in, where the source strip opens them.
inline constexpr const char* kFilterEnvelope = "Filter";
inline constexpr const char* kModEnvelope = "Mod";

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::clocks, .matrixTab = kMatrixTab, .voicing = Focus::envelopes}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
    std::string sourceGroup(int source) const override;
};

} // namespace hx::ui
