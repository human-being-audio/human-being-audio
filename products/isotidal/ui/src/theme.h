// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "so/ui/model.h"

#include <hba/core/note_name.h>
#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace so::ui {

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

inline constexpr float kHue = 292.0f;
inline constexpr float kCyanHue = 232.0f;
inline unsigned violet() { return hba::kit::oklchArgb(kHue, 0.78f, 0.15f); }
inline unsigned ice() { return hba::kit::oklchArgb(kCyanHue, 0.82f, 0.10f); }

enum class Focus { flow, source, filter, vowel, envelopes, voicing, space, motion, library };
inline constexpr int kStationCount = 7;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::flow, .matrixTab = kMatrixTab, .voicing = Focus::voicing}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int auditionNote = Audition{}.note;
    PartialFrame field(const Params& p) const {
        const auto& live = model.visuals();
        if (live.activeVoices > 0 && live.fundamentalHz > 0.f)
            return static_cast<const PartialFrame&>(live);
        const float hz =
            440.f * std::exp2(static_cast<float>(auditionNote - 69) / 12.f + std::round(p[ParamId::octave]));
        return partialFrame(p, hz, static_cast<float>(model.sampleRate()), model.image().get());
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace so::ui
