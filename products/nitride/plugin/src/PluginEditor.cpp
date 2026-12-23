// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/hl_brand.h>

namespace hl {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/nitride-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1256.03f / 334.0f);
    cfg.wordmarkData = ui::brand::nitride_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::nitride_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::nitride_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::nitride_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Wavetable, thru-zero FM, and dual nonlinear-filter polyphonic synthesizer.";
    cfg.headline = "Wavetable, thru-zero FM & dual nonlinear-filter synthesizer";
    cfg.body = "Twelve-voice polyphonic wavetable and thru-zero linear FM synthesizer feeding ten nonlinear filter "
               "topologies in Series, Parallel, Oscillator-Split or Cross-Feedback, bridged by an inter-stage ADAA1 "
               "shaper, Strike transient exciter, three-phase ensemble, six-stage phaser and Hadamard crystal echo.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace hl
