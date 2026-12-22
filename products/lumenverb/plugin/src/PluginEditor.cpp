// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/ap_brand.h>

namespace ap {

hba::host::StudioAboutConfig aboutConfig() {
    // The width over the height of brand/logo/lumenverb-logotype-on-dark.svg (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1782.2f / 334.0f);
    cfg.wordmarkData = ui::brand::lumenverb_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::lumenverb_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::lumenverb_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::lumenverb_tile_svg.size);
    cfg.accessibilitySuffix = ". Playable Dark Velvet Noise and Kronecker FDN reverb.";
    cfg.headline = "Playable Dark Velvet Noise & Kronecker FDN reverb";
    cfg.body = "Morph non-exponential Dark Velvet Noise from tight decay to reverse suction swells, layered with "
               "an eight-line Kronecker scattering FDN featuring in-loop nonlinear shimmer, Doppler-inertia walls, "
               "an acoustic Choke door, Mono Sub Shield, Transient Shield, and a 32-slot modulation matrix.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace ap
