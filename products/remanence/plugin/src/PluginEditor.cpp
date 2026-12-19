// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/rm_brand.h>

namespace rm {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/remanence-logotype-on-dark.svg is 1856.64 x 334 (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1458.0f / 334.0f);
    cfg.wordmarkData = ui::brand::remanence_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::remanence_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::remanence_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::remanence_tile_svg.size);
    cfg.accessibilitySuffix = ". Physical ferromagnetic WDF magnetic tape machine and 4-head dub echo matrix.";
    cfg.headline = "Physical WDF magnetic tape machine & 4-head dub echo matrix";
    cfg.body = "Model physical Jiles-Atherton ferromagnetic hysteresis inside a Wave Digital Filter head network "
               "across four oxide formulations and tape speeds, paired with a 4-head fractional Hermite dub echo "
               "matrix, Kronecker 4x4 feedback scattering, Mono Sub Anchor, Transient Shield, and a 32-slot matrix.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace rm
