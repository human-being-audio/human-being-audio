// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/st_brand.h>

namespace st {

hba::host::StudioAboutConfig aboutConfig() {
    // The width over the height of brand/logo/stage-logotype-on-dark.svg (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1155.8f / 334.0f);
    cfg.wordmarkData = ui::brand::stage_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::stage_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::stage_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::stage_tile_svg.size);
    cfg.accessibilitySuffix = ". Visuals played by a track.";
    cfg.headline = "Visuals played by a track";
    cfg.body =
        "Its notes choose the scenes. Its sound, its notes and four Motion modulators move eight controls each scene "
        "names for itself. Describe a scene in the Stage Screen and play it like an instrument.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace st
