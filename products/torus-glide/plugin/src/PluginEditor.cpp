// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/tg_brand.h>

namespace tg {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/torus-glide-logotype-on-dark.svg is 1776.64 x 334: the mark beside "torus glide" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1776.64f / 334.0f);
    cfg.wordmarkData = ui::brand::torus_glide_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::torus_glide_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::torus_glide_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::torus_glide_tile_svg.size);
    cfg.accessibilitySuffix = ". Pitch-manifold synthesizer.";
    cfg.headline = "Pitch-manifold synthesizer";
    cfg.body = "A Shepard-Risset spiral that rises for ever under its bell, five voices bending through four chords, "
               "and chords that wrap round a M\xc3\xb6"
               "bius loop, over a mono sub floor. Play it on six XY worlds, move it "
               "with four Motion modulators, eight macros and 32 routes, and drag the loop out as WAV or MPE MIDI.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

} // namespace tg
