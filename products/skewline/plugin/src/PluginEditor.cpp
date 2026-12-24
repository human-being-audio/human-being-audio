// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/sk_brand.h>

namespace sk {

hba::host::StudioAboutConfig aboutConfig() {
    auto cfg = hba::host::kitAboutConfig(1546.48f / 334.0f);
    cfg.wordmarkData = ui::brand::skewline_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::skewline_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::skewline_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::skewline_tile_svg.size);
    cfg.accessibilitySuffix = ". Giant-FFT group-delay and phase-scaling effect.";
    cfg.headline = "Giant-FFT group-delay & phase-scaling FX";
    cfg.body =
        "Reorder, shear, unfold, bounce and zero-phase captured bars in the group-delay domain while keeping "
        "attacks intact and the low end locked below Sub Pivot. Grounded in DAFx25 and DAFx26 Giant-FFT research.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace sk
