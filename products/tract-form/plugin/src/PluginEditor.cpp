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
    cfg.accessibilitySuffix = ". Tract Form formant synthesizer.";
    cfg.headline = "Eight formants, eight noise operators";
    cfg.body = "Drag through the vowels or draw a phrase in Fseq. Each voiced peak has a noise partner for breath and "
               "consonants. Route an external sidechain and lift Follow to play its articulation. Capture keeps one "
               "cycle of movement with the patch.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace tf
