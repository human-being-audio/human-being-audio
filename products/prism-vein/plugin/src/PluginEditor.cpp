// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/pv_brand.h>

namespace pv {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/prism-vein-logotype-on-dark.svg is 1750.1 x 334: the mark beside "prism vein" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1750.1f / 334.0f);
    cfg.wordmarkData = ui::brand::prism_vein_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::prism_vein_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::prism_vein_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::prism_vein_tile_svg.size);
    cfg.accessibilitySuffix = ". Chord resonator and spectral colour effect.";
    cfg.headline = "Chord resonator and spectral colour";
    cfg.body = "Plays any sound into chords: a bank of tuned resonators at every partial, waveguide combs that growl, "
               "a vocoder on the chord or the sidechain, and a frozen spectral cloud, stepping through four chords "
               "with your bars. Spun across the stereo field, spoken through vowels, tamed per Bark band, the hits "
               "kept sharp and the sub kept mono below its crossover.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

} // namespace pv
