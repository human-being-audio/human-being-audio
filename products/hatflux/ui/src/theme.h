// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux visual grammar on hba_studio_kit: obsidian canvas (#09090b), Molten Burnished B20 Bronze
// (OKLCH hue 61 deg) as canonical product light, Titanium Silver-Cyan (204 deg) for PhISEM shaker particles & air,
// and Specular Brass Gold (78 deg) for cymbal bell shimmer, sizzle rivets & resonant highlights.
#pragma once

#include "ss/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

namespace ss::ui {

using hba::kit::caps;
using hba::kit::choiceOf;
using hba::kit::flagOf;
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

inline constexpr float kHue = 61.0f;          // Molten Burnished B20 Bronze (canonical product accent)
inline constexpr float kTitaniumHue = 204.0f; // Titanium Silver-Cyan (PhISEM shaker particles & crisp top air)
inline constexpr float kBrassHue = 78.0f;     // Specular Brass Gold (Bell dome, sizzle rivets & BP peak)
inline constexpr float kCopperHue = 14.0f;    // Hammered Rose Copper (Metallic Perc lane & choke flash)

inline unsigned bronzeLight() { return hba::kit::oklchArgb(kHue, 0.78f, 0.165f); }
inline unsigned titaniumLight() { return hba::kit::oklchArgb(kTitaniumHue, 0.80f, 0.115f); }
inline unsigned brassLight() { return hba::kit::oklchArgb(kBrassHue, 0.84f, 0.145f); }
inline unsigned copperLight() { return hba::kit::oklchArgb(kCopperHue, 0.74f, 0.165f); }

inline unsigned laneColor(int lane) {
    switch (lane) {
    case 0:
        return bronzeLight();
    case 1:
        return titaniumLight();
    case 2:
        return brassLight();
    default:
        return copperLight();
    }
}

inline unsigned alloyColor(PlateAlloy alloy, float energy01) {
    const float e = std::clamp(energy01, 0.0f, 1.0f);
    switch (alloy) {
    case PlateAlloy::b20Bronze:
        return hba::kit::oklchArgb(lerp(kHue, kBrassHue, e * 0.45f), 0.56f + 0.30f * e, 0.145f);
    case PlateAlloy::b8Sheet:
        return hba::kit::oklchArgb(lerp(42.0f, 84.0f, e * 0.50f), 0.62f + 0.28f * e, 0.145f);
    case PlateAlloy::titaniumDry:
        return hba::kit::oklchArgb(lerp(kTitaniumHue, 220.0f, e * 0.35f), 0.60f + 0.28f * e, 0.085f);
    case PlateAlloy::chinaTrash:
        return hba::kit::oklchArgb(lerp(kCopperHue, kHue, e * 0.55f), 0.50f + 0.32f * e, 0.155f);
    case PlateAlloy::bellDome:
        return hba::kit::oklchArgb(lerp(66.0f, kBrassHue, e * 0.60f), 0.64f + 0.28f * e, 0.155f);
    case PlateAlloy::count:
        break;
    }
    return bronzeLight();
}

enum class Focus { matrix, cymbal, shaker, groove, toneFx, voicing, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context final : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::matrix, .matrixTab = kMatrixTab, .voicing = Focus::voicing}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int groovePage = 0; // 0 = steps 1..16, 1 = steps 17..32
    int grooveLane = 0; // 0 = HAT, 1 = SHK, 2 = CYM, 3 = MET
    int grooveAttr = 0; // 0 = Velocity, 1 = Openness, 2 = Micro-Timing, 3 = Probability

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace ss::ui
