#include "PluginEditor.h"

#include <embedded/tf_brand.h>

namespace tf {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/tract-form-logotype-on-dark.svg is 1689 x 334: the mark beside "tract form" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1689.05f / 334.0f);
    cfg.wordmarkData = ui::brand::tract_form_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::tract_form_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::tract_form_tile_svg.data; // the app icon's tile, as Valence's About shows its own
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::tract_form_tile_svg.size);
    cfg.accessibilitySuffix = ". Sub-locked neuro bass synthesizer.";
    cfg.headline = "Sub-locked neuro bass synthesizer";
    cfg.body = "One master sine drives two reese voices and becomes a phase-locked sub the growl never touches. "
               "Talk through a five-formant vowel tract, fold and filter the growl, and move anything with six "
               "drawn modulators, eight macros and a 32-slot matrix with a response curve on every route.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

} // namespace tf
