#include "PluginEditor.h"

#include <embedded/tf_brand.h>

namespace tf {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/tract-form-logotype-on-dark.svg is 1689 x 334: the mark beside "tract form" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1689.05f / 334.0f);
    cfg.wordmarkData = ui::brand::tract_form_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::tract_form_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::tract_form_tile_svg.data; // the app icon's tile
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::tract_form_tile_svg.size);
    cfg.accessibilitySuffix = ". Vocal-tract and deep bass synthesizer.";
    cfg.headline = "Vocal-tract and deep bass synthesizer";
    cfg.body = "Cohesive analog and glottal oscillators fuse with a phase-locked sub through a 10-section physical "
               "vocal waveguide, all-pole formant cascade, and resonant cavity. Sweep the live X/Y vocal field, "
               "play dual Amp and Filter/Tract envelopes, shape with 16 dual filters, warm saturation, and "
               "mono-safe Stereo Dimension, and move anything across six modulators, eight macros, and 48 Via slots.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace tf
