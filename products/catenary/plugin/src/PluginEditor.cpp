// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/ct_brand.h>

namespace ct {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/catenary-logotype-on-dark.svg (1559.88 / 334).
    auto cfg = hba::host::kitAboutConfig(1559.88f / 334.0f);
    cfg.wordmarkData = ui::brand::catenary_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::catenary_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::catenary_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::catenary_mark_on_dark_svg.size);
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

} // namespace ct
