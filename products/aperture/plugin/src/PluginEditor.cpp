// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/ap_brand.h>

namespace ap {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/aperture-logotype-on-dark.svg is 1522.21 x 334 (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1522.21f / 334.0f);
    cfg.wordmarkData = ui::brand::aperture_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::aperture_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::aperture_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::aperture_tile_svg.size);
    cfg.accessibilitySuffix = ". Playable Dark Velvet Noise and Kronecker FDN reverb.";
    cfg.headline = "Playable Dark Velvet Noise & Kronecker FDN reverb";
    cfg.body = "Morph non-exponential Dark Velvet Noise from tight decay to reverse suction swells, layered with "
               "an eight-line Kronecker scattering FDN featuring in-loop nonlinear shimmer, Doppler-inertia walls, "
               "an acoustic Choke door, Mono Sub Shield, Transient Shield, and a 32-slot modulation matrix.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

} // namespace ap
