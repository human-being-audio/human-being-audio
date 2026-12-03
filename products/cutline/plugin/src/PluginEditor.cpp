// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/cl_brand.h>

namespace cl {

namespace {
hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/cutline-logotype-on-dark.svg: the mark beside "cutline", as brand/build.py draws it.
    auto cfg = hba::host::kitAboutConfig(1299.26f / 334.0f);
    cfg.wordmarkData = ui::brand::cutline_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::cutline_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::cutline_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::cutline_tile_svg.size);
    cfg.accessibilitySuffix = ". Drum sequencer whose grid is what plays, with a PLAY pad and a MIDI slicer.";
    cfg.headline = "A drum sequencer whose grid is what plays";
    cfg.body = "Eight lanes in three layers, one Density that brings them in, fills you draw and four scenes, locked "
               "to the host's bars. Hold a program on the PLAY pad, route eight macros and two Motion shapes, and "
               "drag the clip out as MIDI or WAV.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

} // namespace cl
