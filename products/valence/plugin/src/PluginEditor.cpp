// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/vl_brand.h>
#include <hba/host/audio_files.h>

namespace vl {

hba::host::StudioAboutConfig aboutConfig() {
    auto cfg = hba::host::kitAboutConfig(1511.59f / 334.0f); // brand/logo/valence-logotype-on-dark.svg
    cfg.wordmarkData = ui::brand::valence_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::valence_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::valence_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::valence_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Dual-filter saw-stack and wavetable polyphonic synthesizer.";
    cfg.headline = "Dual-filter saw-stack & wavetable poly-synth";
    cfg.body = "16 voices of Saw Stack, wavetable, WavePWM, Grain and TZFM with drag-and-drop User WAV tables, "
               "through dual ZDF filters and 17-mode ADAA2 saturation. Every control can be modulated: drag a "
               "source onto it. Drawn LFO shapes, phaser, chorus, tape delay and reverb.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()))
            return true;
    return false;
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()) && model_.importUserWav(juce::File(path)))
            break;
}

} // namespace vl
