// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/bn_brand.h>

namespace bn {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    // brand/logo/bench-logotype-on-dark.svg is 1240.48 x 334
    auto cfg = hba::host::kitAboutConfig(1240.48f / 334.0f);
    cfg.wordmarkData = ui::brand::bench_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::bench_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::bench_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::bench_mark_on_dark_svg.size);
    cfg.accessibilitySuffix =
        ". Phase-coherent 3-way STN and multiband modular FX workstation with Drawable Poly-ADAA2 LUT Lab.";
    cfg.headline = "Phase-coherent 3-way STN & multiband modular FX lab";
    cfg.body = "Decompose live audio into exact-reconstruction Sines, Transients & Noise, bilinear LR4 3-Band, "
               "M/S + Sub, or normalized 3-bus Parallel lanes — then chain 12 zero-allocation modules including a "
               "user-drawable Poly-ADAA2 transfer shaper, audio-rate Loopback FM, Schumann PLL chaos harmonizer, "
               "SAV modal collision rattle, 14-pole Z-Plane, Bode frequency shift, and exact-unity allpass chirp.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         makeAboutConfig()) {}

} // namespace bn
