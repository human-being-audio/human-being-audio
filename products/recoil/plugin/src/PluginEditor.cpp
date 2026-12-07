// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/rc_brand.h>

namespace rc {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/recoil-logotype-on-dark.svg is 1151 x 334 (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1151.0f / 334.0f);
    cfg.wordmarkData = ui::brand::recoil_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::recoil_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::recoil_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::recoil_tile_svg.size);
    cfg.accessibilitySuffix = ". Closed-loop ballistic rhythm-to-pitch continuum instrument and break-to-tone FX.";
    cfg.headline = "Closed-loop ballistic rhythm-to-pitch continuum & break-to-tone FX";
    cfg.body = "Accelerate or rebound any live captured transient or built-in studio hit across the 30 Hz "
               "temporal-fusion threshold into an exact MIDI fundamental while landing sample-exact on Beat 1. "
               "Includes five closed-loop Gauss-Legendre ballistic trajectories, PSOLA phase-synchronous fusion, "
               "LR4 mono sub anchor, 23 shared studio filters, ADAA2 saturation, Hadamard space, and a 32-slot matrix.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace rc
