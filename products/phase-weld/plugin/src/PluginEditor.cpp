// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/cd_brand.h>

namespace cd {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    auto cfg = hba::host::kitAboutConfig(kLogotypeWidth / kLogotypeHeight);
    cfg.wordmarkData = ui::brand::phase_weld_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::phase_weld_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::phase_weld_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::phase_weld_tile_svg.size);
    cfg.accessibilitySuffix =
        ". Cross-Track Acoustic Force-Field: 24-band Bark stereo-azimuth spectral parting, 0-degree adaptive kick-sub "
        "phase lock, and sympathetic harmonic magnet.";
    cfg.headline = "Cross-Track Acoustic Force-Field & 0\xc2\xb0 Sub Phase Lock";
    cfg.body =
        "Make competing tracks physically part around each other in 3D acoustic space instead of pumping. "
        "Phase Weld combines a 24-band Bark spectral collision field, energy-conserving quadrature Stereo-Azimuth "
        "Spectral Parting, a zero-ripple 4+4 elliptic Hilbert 0\xc2\xb0 Adaptive Kick-Sub Phase Servo, "
        "3-way fuzzy STN structural weighting, Sympathetic Magnet harmonics, and a lock-free 4-bus in-process "
        "Peer Field Bus.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, makeAboutConfig()) {}

} // namespace cd
