// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor visual grammar on hba_studio_kit: obsidian canvas (#09090b), Incandescent Vactrol Acid Chartreuse
// (OKLCH hue 94 deg) as canonical product light, Electric Cyan-Teal (186 deg) for CdS photofield / polymetric locks,
// and Plasma Amber-Gold (48 deg) for Acid Accent surges and FM energy.
#pragma once

#include "vr/ui/model.h"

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

namespace vr::ui {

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

inline constexpr float kHue = 94.0f;      // Incandescent Vactrol Acid Chartreuse (canonical product accent)
inline constexpr float kCyanHue = 186.0f; // Electric Cyan-Teal (CdS photofield & polymetric lock playhead)
inline constexpr float kGoldHue = 48.0f;  // Plasma Amber-Gold (Wow-capacitor Acid Accent & FM peaks)

inline unsigned acidLight() { return hba::kit::oklchArgb(kHue, 0.84f, 0.165f); }
inline unsigned cyanLight() { return hba::kit::oklchArgb(kCyanHue, 0.80f, 0.125f); }
inline unsigned goldLight() { return hba::kit::oklchArgb(kGoldHue, 0.82f, 0.145f); }

inline unsigned pleatColor(float depth01, float energy01, float accent01) {
    const float d = std::clamp(depth01, 0.0f, 1.0f);
    const float e = std::clamp(energy01, 0.0f, 1.0f);
    const float a = std::clamp(accent01, 0.0f, 1.0f);
    float hue = lerp(kCyanHue, kHue, smoothstep(std::clamp((d - 0.15f) / 0.75f, 0.0f, 1.0f)));
    hue = lerp(hue, kGoldHue, a * 0.65f);
    const float L = std::clamp(0.42f + 0.38f * d + 0.14f * e, 0.25f, 0.95f);
    const float C = std::clamp(0.08f + 0.085f * (0.4f + 0.6f * d), 0.05f, 0.175f);
    return hba::kit::oklchArgb(hue, L, C);
}

inline std::string midiNoteName(int midi) { return hba::core::midiNoteName(std::clamp(midi, 0, 127)); }

enum class Focus { osc, foldLpg, acid, seq, voicing, space, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context final : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::osc, .matrixTab = kMatrixTab, .voicing = Focus::voicing}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int seqPage = 0;     // 0 = steps 1..16, 1 = steps 17..32
    int seqEditLane = 0; // 0 = Notes, 1 = Fold Lock, 2 = Cutoff Lock, 3 = Ping Lock

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace vr::ui
