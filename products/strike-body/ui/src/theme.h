// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Strike Body's look: the studio's ink on near-black, and one light, Strike Body's own hue (OKLCH 350, clear
// of the kit's alert red at 28). The editor's context adds the deck's focus to the kit's.
#pragma once

#include "sb/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>

#include <functional>

namespace sb::ui {

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 350.0f;

// The hit, from what plays it to what leaves, and the pages beyond it.
enum class Focus { play, body, shell, wire, strike, punch, drive, output, motion, library };
inline constexpr int kStationCount = 8;
// The motion tabs: a drawn curve's page (Env 1, Env 2, LFO), the matrix, the responses.
inline constexpr int kMatrixTab = kModCurveCount;
inline constexpr int kResponsesTab = kModCurveCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::body, .matrixTab = kMatrixTab, .voicing = Focus::play}) {
        selectedSource = static_cast<int>(ModSource::env1); // what Alt-drag sets until another is picked
    }

    int sourcePage(int source) const override;
};

} // namespace sb::ui
