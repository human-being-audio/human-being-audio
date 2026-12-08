// SPDX-License-Identifier: AGPL-3.0-or-later
// Halide visual grammar on hba_studio_kit: obsidian canvas (#09090b), Electric Amethyst (OKLCH hue 278 deg)
// for Oscillator A & Filter 1, Glacial Silver-Cyan (204 deg) for Oscillator B & Filter 2, and Opal Gold (44 deg)
// for inter-stage ADAA1 saturation and Strike transients.
#pragma once

#include "hl/ui/model.h"

#include <hba/core/hash.h>
#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace hl::ui {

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

inline std::string midiNoteName(int midi) {
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int m = std::clamp(midi, 0, 127);
    return std::string(kNames[m % 12]) + std::to_string((m / 12) - 1);
}

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { oscA, oscB, filter1, filter2, envelopes, space, motion, library };
inline constexpr int kStationCount = 6;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::oscA;
    Focus beforeLibrary = Focus::oscA;
    int motionTab = 0;

    void setFocus(Focus f) { focus = f; }
    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }
    void setMotion(int tab) {
        motionTab = tab;
        focus = Focus::motion;
    }
};

inline int choiceOf(const Context& ctx, ParamId id) {
    const auto& p = ctx.model.param(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(p.choices.size()) - 1));
}
inline bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }

} // namespace hl::ui
