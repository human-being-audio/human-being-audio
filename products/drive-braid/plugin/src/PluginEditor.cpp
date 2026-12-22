// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/xd_brand.h>

namespace xd {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/drive-braid-logotype-on-dark.svg is 1770.57 x 334: the mark beside "drive braid" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1791.05f / 334.0f);
    cfg.wordmarkData = ui::brand::drive_braid_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::drive_braid_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::drive_braid_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::drive_braid_tile_svg.size);
    cfg.accessibilitySuffix = ". Three-band interaction distortion.";
    cfg.headline = "Three-band interaction distortion";
    cfg.body =
        "Drive the bands apart, then decide which ones hit the curve together. Listen to each interaction in "
        "isolation. Move the links with four Motion modulators, an input or sidechain follower, MIDI and eight macros.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace xd
