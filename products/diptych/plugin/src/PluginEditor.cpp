// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/dp_brand.h>

namespace dp {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/diptych-logotype-on-dark.svg is 1395.31 x 334: the mark beside "diptych" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1395.31f / 334.0f);
    cfg.wordmarkData = ui::brand::diptych_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::diptych_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::diptych_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::diptych_tile_svg.size);
    cfg.accessibilitySuffix = ". Dual filter with a modulation matrix.";
    cfg.headline = "Dual filter with a modulation matrix";
    cfg.body = "Any two of the studio's filters, each with its own drive, in series, parallel, left/right or "
               "mid/side. Move them with four Motion modulators, the envelope follower (the input's or the "
               "sidechain's), MIDI, eight macros and 32 routes, each of which another source can scale.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

} // namespace dp
