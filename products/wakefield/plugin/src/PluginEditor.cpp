// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/wk_brand.h>

namespace wk {

hba::host::StudioAboutConfig aboutConfig() {
    auto cfg = hba::host::kitAboutConfig(1661.37f / 334.0f);
    cfg.wordmarkData = ui::brand::wakefield_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::wakefield_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::wakefield_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::wakefield_tile_svg.size);
    cfg.accessibilitySuffix = ". GPU-compute 2D nonlinear wavefield continuum.";
    cfg.headline = "GPU-compute 2D nonlinear wavefield continuum";
    cfg.body = "A real-time GPU-computed 2D nonlinear physical surface where the motion of DAW automation generates "
               "Stribeck bow friction and supersonic Mach-cone shockwaves, shaped by moving clamps and rotating "
               "Floquet vortices across Metal, Direct3D 11, and Vulkan.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

} // namespace wk
