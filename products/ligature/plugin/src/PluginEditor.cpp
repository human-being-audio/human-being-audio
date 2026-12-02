// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/lg_brand.h>

namespace lg {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    // brand/logo/ligature-logotype-on-dark.svg is 1396 x 334: the mark beside "ligature" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1396.45f / 334.0f);
    cfg.wordmarkData = ui::brand::ligature_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::ligature_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::ligature_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::ligature_tile_svg.size);
    cfg.accessibilitySuffix = ". Chords, parts and the bridges between your sections.";
    cfg.headline = "Chords, parts and the bridges between them";
    cfg.body = "Write each section on a loop and launch the next: a voice-led bridge plays between them, key changes "
               "included, timed so the new section lands on the phrase. Every note you see is the MIDI it sends, on "
               "channels 1-4, moved live by eight macros, two Motion shapes and a sixteen-route matrix.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         makeAboutConfig()) {}

} // namespace lg
