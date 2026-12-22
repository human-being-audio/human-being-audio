// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/cr_brand.h>

namespace cr {

hba::host::StudioAboutConfig aboutConfig() {
    // The width and height of brand/logo/peak-mantle-logotype-on-dark.svg (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1981.14f / 334.0f);
    cfg.wordmarkData = ui::brand::peak_mantle_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::peak_mantle_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::peak_mantle_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::peak_mantle_tile_svg.size);
    cfg.accessibilitySuffix = ". Dispersive chirp peak reduction, phase-coherent OTT, and 24-band Bark clipper.";
    cfg.headline = "Dispersive chirp peak reduction, phase-coherent OTT & 24-band Bark clipper";
    cfg.body = "Pre-condition peak crest factor with a unity-magnitude dispersive allpass chirp, shape upward and "
               "downward dynamics through a phase-coherent 3-band OTT, shave peaks inside a 24-band Zwicker Bark "
               "masking clipper with 8x ADAA2 anti-aliasing, and anchor the ceiling with a 4x oversampled lookahead "
               "limiter, BS.1770-4 loudness metering, and a 32-slot modulation matrix.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace cr
