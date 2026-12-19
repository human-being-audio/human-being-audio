// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Pole Field on the studio kit: ink on near-black, and its own light, the site's OKLCH hue 318 (a magenta orchid).
// Poles are drawn in that light, zeros in ink; the right channel a turn of the hue away when Spread parts them.
#pragma once

#include "pf/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>

namespace pf::ui {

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

inline constexpr float kHue = 318.0f;

// The right channel's light: a turn of the hue toward violet, a little less chroma.
inline unsigned rightColour() { return hba::kit::oklchArgb(kHue - 46.0f, 0.74f, 0.14f); }

// What the deck shows: one of the seven stations, a Motion page, or the library.
enum class Focus { morph, filter, drive, sub, follow, imprint, output, motion, library };
inline constexpr int kStationCount = 7;
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

class ResponseCache;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m);

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;

    // The responses every picture draws from (pictures.h), worked out once for the stage and the deck.
    std::shared_ptr<ResponseCache> responses;
};

} // namespace pf::ui
