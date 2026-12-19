// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/vr_brand.h>

namespace vr {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/varactor-logotype-on-dark.svg (1499.08 / 334).
    auto cfg = hba::host::kitAboutConfig(1499.08f / 334.0f);
    cfg.wordmarkData = ui::brand::varactor_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::varactor_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::varactor_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::varactor_mark_on_dark_svg.size);
    cfg.accessibilitySuffix =
        ". West Coast complex-oscillator, CdS vactrol LPG, diode-acid filter, and polymetric sequencer synth.";
    cfg.headline = "West Coast complex-oscillator, CdS vactrol LPG & diode-acid synthesizer";
    cfg.body = "Twelve-voice polyphonic and paraphonic synthesizer fusing a thru-zero FM, hard-sync, ring, and "
               "resonant-feedback complex oscillator with five second-order antiderivative wavefolders, a "
               "dual-exponential cadmium-sulfide vactrol low-pass gate, a zero-delay-feedback diode-acid and "
               "bass-compensated filter, and a thirty-two-step polymetric parameter-lock sequencer and arpeggiator.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace vr
