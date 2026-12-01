// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/ln_brand.h>

namespace ln {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    // brand/logo/lineage-logotype-on-dark.svg is 1520 x 334
    auto cfg = hba::host::kitAboutConfig(1520.0f / 334.0f);
    cfg.wordmarkData = ui::brand::lineage_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::lineage_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::lineage_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::lineage_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Non-destructive resampling Reese and bass sculpting synthesizer.";
    cfg.headline = "Non-destructive resampling Reese & bass synth";
    cfg.body = "Print any bass pass inside the plugin, play it chromatically across four voices, stack generations "
               "through the full dual-filter ADAA2 & 12-pole phaser rack, and lock a pure mono sub underneath — "
               "with five living XY performance worlds, six drawn modulators, eight macros and a 32-slot matrix.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         makeAboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files) {
        const auto ext = juce::File(path).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac")
            return true;
    }
    return false;
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    for (const auto& path : files) {
        const juce::File f(path);
        const auto ext = f.getFileExtension().toLowerCase();
        if ((ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac") && model_.loadAudioFile(f))
            break;
    }
}

} // namespace ln
