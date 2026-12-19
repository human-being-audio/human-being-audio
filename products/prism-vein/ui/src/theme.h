// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Prism Vein on the studio kit: ink on near-black, and its own light, the site's OKLCH hue 212 (a deep glass blue).
// A chord's voices read apart by turns of that hue, the root in the accent itself.
#pragma once

#include "pv/ui/model.h"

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

namespace pv::ui {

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

inline constexpr float kHue = 212.0f;

// What a picture shows, as one number: any change in what goes in changes it (FNV-1a over each value's bits), so a
// frame redraws when one of them moved and not otherwise.
using Key = hba::core::Fnv1a;

// The voices of a chord, root first: the accent, then turns of the hue either side (a prism's spread).
inline unsigned voiceColour(int voice, float alpha = 1.0f) {
    static const std::array<unsigned, 6> kVoices{
        hba::kit::oklchArgb(kHue),
        hba::kit::oklchArgb(kHue + 38.0f, 0.76f, 0.14f),
        hba::kit::oklchArgb(kHue - 34.0f, 0.78f, 0.13f),
        hba::kit::oklchArgb(kHue + 74.0f, 0.74f, 0.13f),
        hba::kit::oklchArgb(kHue - 68.0f, 0.80f, 0.12f),
        hba::kit::oklchArgb(kHue + 110.0f, 0.74f, 0.12f),
    };
    const unsigned c = kVoices[static_cast<std::size_t>(std::max(0, voice) % static_cast<int>(kVoices.size()))];
    return hba::ui::colour::withAlpha(c, alpha);
}

// What the deck shows: one of the eight stations, a Motion page, or the library.
enum class Focus { colour, chords, space, vowel, shield, sub, tame, output, motion, library };
inline constexpr int kStationCount = 8;
static_assert(static_cast<int>(Focus::output) == kStationCount - 1 &&
                  static_cast<int>(Focus::motion) == kStationCount &&
                  static_cast<int>(Focus::library) == kStationCount + 1,
              "Focus lists the stations first, then Motion, then the library: Editor::setFocus and the UI scripts "
              "pass these numbers, so change them together");
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::colour, .matrixTab = kMatrixTab, .voicing = Focus::chords}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
};
inline EngineMode engineOf(const Context& ctx) { return static_cast<EngineMode>(choiceOf(ctx, ParamId::engine)); }

// Sets a parameter as one undo step (a click on a drawn choice).
inline void setOnce(Context& ctx, ParamId id, float value) {
    if (ctx.model.get(id) == value)
        return;
    ctx.settle(id);
    ctx.model.begin(id);
    ctx.model.set(id, value);
    ctx.model.end(id);
}

} // namespace pv::ui
