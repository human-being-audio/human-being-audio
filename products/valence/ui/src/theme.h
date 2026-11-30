// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence dark-chrome & harmonic-valence luminous accent design tokens.
#pragma once

#include "vl/ui/model.h"

#include <hba/ui/theme.h>

#include <vector>

namespace vl::ui {

using hba::ui::Live;
using hba::ui::Weight;

struct Context {
    explicit Context(Model& m) : model(m) {}

    Model& model;
    float scale = 1.0f;
    std::vector<Live*> live;

    float px(float designPixels) const { return designPixels * scale; }
};

namespace colour {
using hba::ui::colour::edge;
using hba::ui::colour::lerpArgb;
using hba::ui::colour::panel;
using hba::ui::colour::raised;
using hba::ui::colour::scaleRgb;
using hba::ui::colour::text;
using hba::ui::colour::textDim;
using hba::ui::colour::textFaint;
using hba::ui::colour::track;
using hba::ui::colour::window;
using hba::ui::colour::withAlpha;

inline constexpr unsigned osc = 0xff3be2f0u;      // Glacial cyan — HyperSaw / Osc 1
inline constexpr unsigned osc2 = 0xff62b6ffu;     // Electric azure — Osc 2 / Cross-Mod
inline constexpr unsigned filt = 0xfff5a638u;     // Molten amber — Dual Filter / Ladder
inline constexpr unsigned sat = 0xffff5c7cu;      // Luminous coral — Inter-Filter ADAA2 Saturation
inline constexpr unsigned mod = 0xff3ee5a0u;      // Emerald — Envelopes & LFOs
inline constexpr unsigned fx = 0xffb184ffu;       // Velvet violet — Master FX Rack
inline constexpr unsigned alert = 0xffff5d5du;    // Limiter / clip
inline constexpr unsigned onColour = 0xff090c12u; // Dark ink on active pills
} // namespace colour

namespace metric {
using namespace hba::ui::metric;
}

namespace type {
using namespace hba::ui::type;
}

inline visage::Font font(const Context& context, float designSize, Weight weight = Weight::regular) {
    return hba::ui::fontPx(context.px(designSize), weight);
}

inline void drawPanel(visage::Canvas& canvas, const Context& context, float x, float y, float width, float height,
                      unsigned fill = colour::panel, float designRadius = metric::radius) {
    hba::ui::drawPanel(canvas, context.scale, x, y, width, height, fill, designRadius);
}

} // namespace vl::ui
