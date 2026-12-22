// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/ln_brand.h>
#include <hba/host/audio_files.h>

namespace ln {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    auto cfg = hba::host::kitAboutConfig(static_cast<float>(kLogotypeWidth) / static_cast<float>(kLogotypeHeight));
    cfg.wordmarkData = ui::brand::subprint_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::subprint_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::subprint_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::subprint_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Non-destructive resampling Reese and bass sculpting synthesizer.";
    cfg.headline = "Non-destructive resampling Reese & bass synth";
    cfg.body = "Print any bass pass inside the plugin, play it chromatically across four voices, stack generations "
               "through the full dual-filter ADAA2 & 12-pole phaser rack, and lock a pure mono sub underneath — "
               "with five living XY performance worlds, six drawn modulators, eight macros and a 32-slot matrix.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, makeAboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()))
            return true;
    return false;
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()) && model_.loadAudioFile(juce::File(path)))
            break;
}

} // namespace ln
