// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Orbit Tension on the studio kit: monochrome ink on near-black obsidian chrome, illuminated by
// Electric Ultraviolet (OKLCH hue 278) for the primary Morph Orb and selected chrome,
// Luminous Magenta-Rose (hue 322) for cross-feedback plasma filaments, and
// Cool Cyan-Ice (hue 198) for Doppler acoustics, Freeze crystal, and Sub Shield guardrails.
#pragma once

#include "co/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace co::ui {

using hba::kit::caps;
using hba::kit::hline;
using hba::kit::Key;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::text;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 278.0f;
inline constexpr float kSpiralHue = 322.0f;
inline constexpr float kOrbitHue = 198.0f;

inline unsigned morphColour() { return hba::kit::oklchArgb(kHue); }
inline unsigned spiralColour() { return hba::kit::oklchArgb(kSpiralHue, 0.74f, 0.16f); }
inline unsigned orbitColour() { return hba::kit::oklchArgb(kOrbitHue, 0.78f, 0.13f); }

inline unsigned nodeColour(int node) {
    constexpr std::array<float, kNodeCount> kNodeHues{278.0f, 204.0f, 312.0f, 242.0f};
    return hba::kit::oklchArgb(kNodeHues[static_cast<std::size_t>(std::clamp(node, 0, kNodeCount - 1))], 0.76f, 0.15f);
}

enum class Focus { nodeA, nodeB, nodeC, nodeD, routing, tone, output, motion, library };
inline constexpr int kStationCount = 7;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::nodeA, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace co::ui
