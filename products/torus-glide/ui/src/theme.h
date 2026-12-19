// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Torus Glide on the studio kit: ink on near-black, and its own light, the site's OKLCH hue 198 (a cold glass
// cyan). The five Copedent voices read apart by small turns of that hue, the bass in the accent itself.
#pragma once

#include "tg/ui/model.h"

#include <hba/core/hash.h>
#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace tg::ui {

using hba::kit::caps;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 198.0f;

// What a picture shows, as one number: any change in what goes in changes it (FNV-1a over each value's bits), so a
// frame redraws when one of them moved and not otherwise.
using Key = hba::core::Fnv1a;

// The voices, bass first: the accent, then turns of the hue either side at a little less chroma.
inline unsigned voiceColour(int voice) {
    static const std::array<unsigned, kVoiceCount> kVoices{
        hba::kit::oklchArgb(kHue),
        hba::kit::oklchArgb(kHue + 34.0f, 0.74f, 0.13f),
        hba::kit::oklchArgb(kHue - 30.0f, 0.76f, 0.13f),
        hba::kit::oklchArgb(kHue + 66.0f, 0.72f, 0.12f),
        hba::kit::oklchArgb(kHue - 62.0f, 0.78f, 0.12f),
    };
    return kVoices[static_cast<std::size_t>(std::clamp(voice, 0, kVoiceCount - 1))];
}

// What the deck shows: one of the eight stations, a Motion page, or the library.
enum class Focus { play, spiral, chords, sound, sub, shape, space, output, motion, library };
inline constexpr int kStationCount = 8;
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::play, .matrixTab = kMatrixTab, .voicing = Focus::play}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
};

// A value's place in its range, 0..1 (pad positions, shares).
inline float shareOf(const hba::kit::Model& model, ParamId id, float value) {
    const auto& p = model.param(id);
    return p.max > p.min ? std::clamp((value - p.min) / (p.max - p.min), 0.0f, 1.0f) : 0.0f;
}
inline float fromShare(const hba::kit::Model& model, ParamId id, float share) {
    const auto& p = model.param(id);
    return p.min + (p.max - p.min) * std::clamp(share, 0.0f, 1.0f);
}

} // namespace tg::ui
