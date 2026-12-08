// SPDX-License-Identifier: AGPL-3.0-or-later
// Coriolis on the studio kit: monochrome ink on near-black obsidian chrome, illuminated by
// Electric Ultraviolet (OKLCH hue 278) for the primary Morph Orb and selected chrome,
// Luminous Magenta-Rose (hue 322) for cross-feedback plasma filaments, and
// Cool Cyan-Ice (hue 198) for Doppler acoustics, Freeze crystal, and Sub Shield guardrails.
#pragma once

#include "co/ui/model.h"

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

namespace co::ui {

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

class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

enum class Focus { nodeA, nodeB, nodeC, nodeD, routing, tone, output, motion, library };
inline constexpr int kStationCount = 7;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::nodeA;
    Focus beforeLibrary = Focus::nodeA;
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

} // namespace co::ui
