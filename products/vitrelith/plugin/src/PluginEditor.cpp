// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/vt_brand.h>

namespace vt {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/vitrelith-logotype-on-dark.svg (1391.4 / 334).
    auto cfg = hba::host::kitAboutConfig(1391.4f / 334.0f);
    cfg.wordmarkData = ui::brand::vitrelith_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::vitrelith_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::vitrelith_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::vitrelith_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Physical-modeling, VPM, and formant-exciter polyphonic synthesizer.";
    cfg.headline = "Physical-modeling, VPM & formant-exciter synthesizer";
    cfg.body = "Twelve-voice polyphonic physical-modeling synthesizer fusing a tri-layer impulse, bow, breath, VPM "
               "and unvoiced formant-noise exciter with a phase-compensated dispersive waveguide, sixteen-mode coupled "
               "2D modal body, three-band formant skirt cavity, nonlinear sculpt filter, 4-lane Free EG gesture "
               "looper, and pitch-gliding stereo acoustic chamber.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace vt
