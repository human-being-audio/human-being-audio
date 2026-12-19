// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/kd_brand.h>

namespace kd {

hba::host::StudioAboutConfig aboutConfig() {
    // The aspect ratio of brand/logo/kindred-logotype-on-dark.svg (1400.5 x 334).
    auto cfg = hba::host::kitAboutConfig(1400.5f / 334.0f);
    cfg.wordmarkData = brand::kindred_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(brand::kindred_logotype_on_dark_svg.size);
    cfg.monogramData = brand::kindred_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(brand::kindred_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Sample browser and nine-pad kit: a map of your sounds by how they sound, and kits "
                              "drawn from it.";
    cfg.headline = "Your sounds mapped by how they sound, played as a kit";
    cfg.body = "Kindred listens to every one-shot in your folders at 48 kHz and lays them out by how they sound, so "
               "a kick sits among kicks and a dusty snare beside its cousins. Pin one and hear its nearest "
               "neighbours; put any sound on nine pads, play them from MIDI or the step pattern, and reach every "
               "pad's region, envelope and engine from the modulation matrix. Kits are recipes: each draws its "
               "sounds from your own library.";
    return cfg;
}

PluginEditor::PluginEditor(Processor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace kd
