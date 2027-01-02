// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/aps_brand.h>

namespace aps {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/apside-logotype-on-dark.svg (1291.29 / 334).
    auto cfg = hba::host::kitAboutConfig(1291.29f / 334.0f);
    cfg.wordmarkData = ui::brand::apside_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::apside_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::apside_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::apside_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". 4D limit-cycle and neural Jawari curved-bridge synthesizer.";
    cfg.headline = "4D limit-cycle & neural Jawari curved-bridge synthesizer";
    cfg.body = "Twelve-voice polyphonic 4D driven limit-cycle synthesizer with eight pitch-locked dynamical species "
               "(Pinch, period-doubling Bifurcate, Torus, and embouchure Catch) feeding a zero-latency 48 kHz neural "
               "Jawari unilateral curved-bridge contact filter with three-mode key-tracked recoil, external sidechain "
               "bridge feed, bilinear tone sculpt, LR4 sub-mono crossover, ensemble, and Hadamard crystal echo.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace aps
