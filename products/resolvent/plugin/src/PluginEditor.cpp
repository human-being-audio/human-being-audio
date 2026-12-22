// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/cn_brand.h>

namespace cn {

hba::host::StudioAboutConfig aboutConfig() {
    // The width and height of brand/logo/resolvent-logotype-on-dark.svg (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1617.26f / 334.0f);
    cfg.wordmarkData = ui::brand::resolvent_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::resolvent_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::resolvent_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::resolvent_tile_svg.size);
    cfg.accessibilitySuffix =
        ". Moves every partial of the sound into the harmony you choose, with echoes that resolve.";
    cfg.headline = "Every partial glides into the harmony you choose";
    cfg.body = "Resolvent finds the partials in what you play through it and moves each one to the nearest tones of "
               "a target: a chord or scale, a harmonic series, the notes you hold, or another track. Partials keep "
               "their level and phase, so drums stay drums and a mix stays clear. Its echoes move further into the "
               "target with every repeat.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace cn
