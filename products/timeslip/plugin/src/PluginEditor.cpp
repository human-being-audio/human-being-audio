// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/tl_brand.h>

namespace tl {

hba::host::StudioAboutConfig aboutConfig() {
    auto cfg = hba::host::kitAboutConfig(1432.73f / 334.0f);
    cfg.wordmarkData = ui::brand::timeslip_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::timeslip_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::timeslip_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::timeslip_tile_svg.size);
    cfg.accessibilitySuffix = ". Multiband elastic and tape time-shaper and 12-slot live performance effect.";
    cfg.headline = "Multiband elastic & tape time-shaper";
    cfg.body = "Draw causal beat-locked time-offset and fader-gate trajectories across twelve playable slots, switch "
               "between Tape, Sync Pitch, Formant and Freeze Grain physics, split into three Linkwitz-Riley bands with "
               "stereo time-slip, and sculpt with a velocity-coupled studio filter and ADAA2 drive.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace tl
