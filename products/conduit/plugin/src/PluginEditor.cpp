// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/cd_brand.h>

namespace cd {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    // brand/logo/conduit-logotype-on-dark.svg is 1398.09 x 334
    auto cfg = hba::host::kitAboutConfig(1398.09f / 334.0f);
    cfg.wordmarkData = ui::brand::conduit_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::conduit_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::conduit_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::conduit_mark_on_dark_svg.size);
    cfg.accessibilitySuffix =
        ". Cross-Track Acoustic Force-Field: 24-band Bark stereo-azimuth spectral parting, 0-degree adaptive kick-sub "
        "phase lock, and sympathetic harmonic magnet.";
    cfg.headline = "Cross-Track Acoustic Force-Field & 0\xc2\xb0 Sub Phase Lock";
    cfg.body = "Make competing tracks physically part around each other in 3D acoustic space instead of pumping. "
               "Conduit combines a 24-band Bark spectral collision field, energy-conserving quadrature Stereo-Azimuth "
               "Spectral Parting, a zero-ripple 4+4 elliptic Hilbert 0\xc2\xb0 Adaptive Kick-Sub Phase Servo, "
               "3-way fuzzy STN structural weighting, Sympathetic Magnet harmonics, and a lock-free 4-bus in-process "
               "Peer Field Bus.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         makeAboutConfig()) {}

} // namespace cd
