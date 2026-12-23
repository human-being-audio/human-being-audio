// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride visual grammar on hba_studio_kit: obsidian canvas (#09090b), Electric Amethyst (OKLCH hue 278 deg)
// for Oscillator A & Filter 1, Glacial Silver-Cyan (204 deg) for Oscillator B & Filter 2, and Opal Gold (44 deg)
// for inter-stage ADAA1 saturation and Strike transients.
#pragma once

#include "hl/ui/model.h"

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

namespace hl::ui {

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

inline constexpr float kHue = 278.0f;     // Electric Amethyst / Ultraviolet Quartz (canonical product accent)
inline constexpr float kCyanHue = 204.0f; // Glacial Silver-Cyan (Osc B / Filter 2 / Stereo Bloom)
inline constexpr float kGoldHue = 44.0f;  // Opal Gold (Inter-stage ADAA1 Shaper / Strike / Cross-FB)

inline unsigned prismLight() { return hba::kit::oklchArgb(kHue, 0.78f, 0.14f); }
inline unsigned cyanLight() { return hba::kit::oklchArgb(kCyanHue, 0.79f, 0.12f); }
inline unsigned goldLight() { return hba::kit::oklchArgb(kGoldHue, 0.80f, 0.13f); }

inline unsigned sliceColorArgb(float depth01, float proximity01, float energy01) {
    const float d = std::clamp(depth01, 0.0f, 1.0f);
    const float p = std::clamp(proximity01, 0.0f, 1.0f);
    const float e = std::clamp(energy01, 0.0f, 1.0f);
    const float hue = lerp(kHue + 10.0f, kCyanHue, d);
    const float L = std::clamp(0.32f + 0.18f * (1.0f - d) + 0.34f * p + 0.14f * e, 0.18f, 0.94f);
    const float C = std::clamp(0.055f + 0.085f * p + 0.03f * e, 0.03f, 0.16f);
    return hba::kit::oklchArgb(hue, L, C);
}

// The filter pictures' axes, on the stage and in the deck: the cutoffs' whole range across, one level scale up.
inline constexpr float kLowHz = 20.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kFloorDb = -24.0f;
inline constexpr float kCeilingDb = 18.0f;
inline const hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};

// Where the analyser's bins sit: hba::dsp::LogSpectrum centres bin b at 24 Hz * 750^(b / (bins - 1)), so a bin runs
// from bin - 0.5 to bin + 0.5.
inline float spectrumBinHz(float bin) {
    return 24.0f * std::pow(18000.0f / 24.0f, bin / static_cast<float>(kTelemetrySpecBins - 1));
}

inline std::string midiNoteName(int midi) { return hba::core::midiNoteName(std::clamp(midi, 0, 127)); }

enum class Focus { oscA, oscB, filter1, filter2, envelopes, space, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
// The envelopes' groups in a narrow window, which their sources open.
inline constexpr const char* kFilterEnvelope = "Filter";
inline constexpr const char* kModEnvelope = "Mod";
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::oscA, .matrixTab = kMatrixTab, .voicing = Focus::envelopes}) {
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
    std::string sourceGroup(int source) const override;
};

} // namespace hl::ui
