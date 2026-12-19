// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/sn_brand.h>

namespace sn {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/strand-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1606.64f / 334.0f);
    cfg.wordmarkData = ui::brand::strand_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::strand_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::strand_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::strand_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Additive polyphonic synthesizer.";
    cfg.headline = "Two oscillators, three harmonic clocks";
    cfg.body = "Play a bass line or a chord. Turn Split up to give each band its own number of beats per bar. "
               "Bend time with Shear and the three groups still meet at the downbeat. The lowest two harmonics "
               "stay centred. Shape the result with dual filters, ensemble, phaser and echo.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace sn
