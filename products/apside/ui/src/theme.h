// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Apside visual grammar on hba_studio_kit: obsidian chrome (#09090b), Molten Solar Copper (OKLCH hue 44 deg)
// for the 4D Limit-Cycle Orbit and selection, Orbital Ice-Blue (212 deg) for the Curved Jawari Contact Bridge
// and shadow orbit plane, and Amber Spark (58 deg) for periapsis grazing impact energy.
#pragma once

#include "aps/ui/model.h"

#include <hba/core/note_name.h>
#include <hba/kit/anim.h>
#include <hba/kit/graph.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace aps::ui {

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

inline constexpr float kHue = 44.0f;     // Molten Solar Copper / Burnished Amber (16 deg clear of kit alert red)
inline constexpr float kIceHue = 212.0f; // Orbital Ice-Blue (Jawari Curved Bridge & 4D Shadow Plane)
inline constexpr float kSparkHue = 58.0f;

inline unsigned copperLight() { return hba::kit::oklchArgb(kHue, 0.78f, 0.14f); }
inline unsigned iceLight() { return hba::kit::oklchArgb(kIceHue, 0.79f, 0.12f); }
inline unsigned sparkLight() { return hba::kit::oklchArgb(kSparkHue, 0.84f, 0.13f); }

inline constexpr float kLowHz = 20.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kFloorDb = -24.0f;
inline constexpr float kCeilingDb = 18.0f;
inline const hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};

inline float spectrumBinHz(float bin) {
    return 24.0f * std::pow(18000.0f / 24.0f, bin / static_cast<float>(kTelemetrySpecBins - 1));
}

inline std::string midiNoteName(int midi) { return hba::core::midiNoteName(std::clamp(midi, 0, 127)); }

enum class Focus { orbit, bridge, tone, envelopes, space, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");

inline constexpr const char* kBridgeEnvelope = "Bridge";
inline constexpr const char* kModEnvelope = "Mod";
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::orbit, .matrixTab = kMatrixTab, .voicing = Focus::envelopes}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
    std::string sourceGroup(int source) const override;
};

} // namespace aps::ui
