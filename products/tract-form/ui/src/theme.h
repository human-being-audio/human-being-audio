// Tract Form's look: the studio's ink on near-black, and one light, Tract Form's own hue (OKLCH 194,
// the same number its website card uses). The editor's context adds the deck's focus to the kit's.
#pragma once

#include "tf/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>

#include <functional>

namespace tf::ui {

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::Spring;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 194.0f;

// The signal path, left to right (from the note played to what leaves), and the pages beyond it.
enum class Focus { play, voices, tract, fold, filter, sculpt, sub, output, motion, library };
inline constexpr int kStationCount = 8;
// The motion tabs: a modulator's page (0..5), the matrix (6), the responses (7).
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::voices, .matrixTab = kModCount, .voicing = Focus::play}) {
        selectedSource = static_cast<int>(ModSource::mod1); // what Alt-drag sets until another is picked
    }

    int sourcePage(int source) const override;
};

} // namespace tf::ui
