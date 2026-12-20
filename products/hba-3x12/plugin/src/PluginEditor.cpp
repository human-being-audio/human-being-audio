// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/hx_brand.h>

namespace hx {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/hba-3x12-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1623.58f / 334.0f);
    cfg.wordmarkData = ui::brand::hba_3x12_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::hba_3x12_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::hba_3x12_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::hba_3x12_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Additive polyphonic synthesizer.";
    cfg.headline = "Two oscillators, three harmonic clocks";
    cfg.body = "Play a bass line or a chord. Turn Split up to give each band its own number of beats per bar. "
               "Bend time with Shear and the three groups still meet at the downbeat. The lowest two harmonics "
               "stay centred. Shape the result with dual filters, ensemble, phaser and echo.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace hx
