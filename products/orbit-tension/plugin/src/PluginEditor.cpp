// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/co_brand.h>

namespace co {

hba::host::StudioAboutConfig aboutConfig() {
    // The width over the height of brand/logo/orbit-tension-logotype-on-dark.svg (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(2020.45f / 334.0f);
    cfg.wordmarkData = ui::brand::orbit_tension_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::orbit_tension_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::orbit_tension_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::orbit_tension_tile_svg.size);
    cfg.accessibilitySuffix = ". Four-node cross-feedback modulation, nonlinear resonance and morphing space engine.";
    cfg.headline = "4-node cross-feedback modulation & live morphing space FX";
    cfg.body = "Route eight modulation, nonlinear resonance, and spatial engines across four nodes with saturating "
               "cross-feedback loops, continuous A/B orbital morphing with Spring physics, Mono Sub Shield, "
               "23 studio filter models, input or sidechain ducking, and a 32-slot modulation matrix.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace co
