// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/lc_brand.h>

namespace livecut {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/livecut-redux-logotype-on-dark.svg is 2063.29 x 334: the mark beside "livecut redux" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(2063.29f / 334.0f);
    cfg.wordmarkData = lc::ui::brand::livecut_redux_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(lc::ui::brand::livecut_redux_logotype_on_dark_svg.size);
    cfg.monogramData = lc::ui::brand::livecut_redux_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(lc::ui::brand::livecut_redux_tile_svg.size);
    cfg.accessibilitySuffix = ". Live breakbeat slicer.";
    cfg.headline = "Live breakbeat slicer";
    cfg.body = "Livecut Redux cuts the audio coming in as you play: phrases of blocks of cuts from six procedures, "
               "drawn on the stage as they play. Shape every cut with its effects, move it with two Motion "
               "modulators, eight macros and a sixteen-route matrix, and drag the last phrase out as a WAV.";
    return cfg;
}

juce::AudioProcessorEditor* createEditor(LivecutAudioProcessor& processor) { return new PluginEditor(processor); }

PluginEditor::PluginEditor(LivecutAudioProcessor& processor)
    : StudioPluginEditor(processor, lc::ui::kMinWidth, lc::ui::kMinHeight, lc::ui::kDefaultWidth,
                         lc::ui::kDefaultHeight, 0xff09090bu, aboutConfig()) {}

} // namespace livecut
