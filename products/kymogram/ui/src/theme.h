// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's look on hba_studio_kit: obsidian canvas (#09090b), electric sapphire (OKLCH hue 250) for the source,
// the window and the filter; VFD cyan (190) for the converter's steps; warm amber (64) for drive and the preamp.
#pragma once

#include "vn/ui/model.h"

#include <hba/core/note_name.h>
#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

namespace vn::ui {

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

inline constexpr float kHue = 250.0f;     // electric sapphire: the product's accent
inline constexpr float kVfdHue = 190.0f;  // VFD cyan: the converter
inline constexpr float kAmberHue = 64.0f; // warm amber: drive and the preamp

inline unsigned sapphireLight() { return hba::kit::oklchArgb(kHue, 0.76f, 0.15f); }
inline unsigned vfdLight() { return hba::kit::oklchArgb(kVfdHue, 0.82f, 0.12f); }
inline unsigned amberLight() { return hba::kit::oklchArgb(kAmberHue, 0.80f, 0.14f); }

inline std::string midiNoteName(int midi) { return hba::core::midiNoteName(std::clamp(midi, 0, 127)); }

enum class Focus { source, time, engine, dac, filter, envelopes, space, voicing, motion, library };
inline constexpr int kStationCount = 8;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::source, .matrixTab = kMatrixTab, .voicing = Focus::voicing}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;

    // The slice every picture shows: the one the newest voice plays, else the last one played or pressed, wrapped
    // onto the source's slices as the engine wraps a key.
    int focusSlice = 0;
    int sliceInView(int sliceCount) {
        const int lead = model.visuals().leadSlice;
        if (lead >= 0 && lead != followedSlice_)
            focusSlice = lead;
        followedSlice_ = lead;
        const int n = std::max(1, sliceCount);
        return ((focusSlice % n) + n) % n;
    }

  private:
    int followedSlice_ = -1;
};

} // namespace vn::ui
