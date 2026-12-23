// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/ss_brand.h>

namespace ss {

hba::host::StudioAboutConfig aboutConfig() {
    // The width over the height of brand/logo/hatflux-logotype-on-dark.svg (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1314.8f / 334.0f);
    cfg.wordmarkData = ui::brand::hatflux_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::hatflux_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::hatflux_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::hatflux_mark_on_dark_svg.size);
    cfg.accessibilitySuffix =
        ". Physical and analog hi-hat, cymbal, granular shaker, and polymetric micro-groove top-loop synthesizer.";
    cfg.headline = "Physical & analog hi-hat, cymbal, shaker & micro-groove synthesizer";
    cfg.body = "Eight-voice physical and analog top-end percussion synthesizer combining a six-oscillator PolyBLEP "
               "Schmitt-trigger metallic matrix, a twenty-four-mode hammered bronze cymbal plate with von Karman "
               "shimmer, brass sizzle rivets, and continuous foot-clutch choke physics, a stochastic PhISEM granular "
               "shaker engine, console saturation, 12-bit crunch, and a four-lane polymetric micro-groove sequencer.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace ss
