// SPDX-License-Identifier: AGPL-3.0-or-later
// Tessera visual grammar on hba_studio_kit: near-black obsidian canvas (#09090b), glacial teal accent (OKLCH hue
// 180 deg) for active terrain, grain window and filter curves, with subtle luminous amber (42 deg) transient cues.
#pragma once

#include "ts/ui/model.h"

#include <hba/core/hash.h>
#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace ts::ui {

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

inline constexpr float kHue = 180.0f;    // Glacial Teal (studio.json canonical accent)
inline constexpr float kIceHue = 194.0f; // Ice Cyan highlight for bright cells & shimmer
inline constexpr float kWarmHue = 42.0f; // Subtle amber glow for warmth / transients

inline unsigned iceLight() { return hba::kit::oklchArgb(kIceHue, 0.80f, 0.12f); }
inline unsigned warmLight() { return hba::kit::oklchArgb(kWarmHue, 0.78f, 0.14f); }

// Smooth Voronoi tile fill colour from real acoustic descriptors (brightness 0..1, energy 0..1, active grain glow
// 0..1) with subtle directional bevel lighting (`facetLight` in [-1, +1]) for carved glacial-glass facets.
inline unsigned voronoiCellArgb(float brightness, float energy, float transientness, float inRadius, float activeGlow,
                                float facetLight = 0.0f) {
    const float b = std::clamp(brightness, 0.0f, 1.0f);
    const float e = std::clamp(energy, 0.0f, 1.0f);
    const float tr = std::clamp(transientness, 0.0f, 1.0f);
    const float rad = std::clamp(inRadius, 0.0f, 1.0f);
    const float g = std::clamp(activeGlow, 0.0f, 1.0f);
    const float bevel = std::clamp(facetLight, -1.0f, 1.0f) * (0.022f + 0.018f * rad + 0.032f * g);

    // Subtle deep slate-teal field -> glacial teal under cursor -> luminous ice-cyan bloom when firing!
    const float L = std::clamp(0.14f + 0.12f * b + 0.08f * e + 0.09f * rad + 0.36f * g + bevel, 0.09f, 0.90f);
    const float C = std::clamp(0.018f + 0.038f * b + 0.042f * rad + 0.095f * g, 0.01f, 0.15f);
    // Warm-to-glacial hue shift: low warmth/transients drift slightly teal-emerald, bright air shifts ice-cyan.
    const float hue = (g > 0.35f && tr > 0.55f) ? lerp(kIceHue, kWarmHue, std::clamp((tr - 0.55f) * 0.9f, 0.0f, 0.45f))
                                                : lerp(172.0f, 202.0f, b);
    return hba::kit::oklchArgb(hue, L, C);
}

inline std::string midiNoteName(int midi) {
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int m = std::clamp(midi, 0, 127);
    return std::string(kNames[m % 12]) + std::to_string((m / 12) - 1);
}

inline std::string hzToNoteName(float hz) {
    if (hz < 24.0f || !std::isfinite(hz))
        return "--";
    const int m = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(static_cast<double>(hz) / 440.0)));
    return midiNoteName(m);
}

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { terrain, grain, filter, envelopes, halo, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "stations precede Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::terrain;
    Focus beforeLibrary = Focus::terrain;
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

} // namespace ts::ui
