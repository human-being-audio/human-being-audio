// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/vl_brand.h>

namespace vl {

hba::host::StudioAboutConfig aboutConfig() {
    hba::host::StudioAboutConfig cfg;
    cfg.wordmarkData = ui::brand::valence_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::valence_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::valence_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::valence_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Dual-filter HyperSaw and wavetable polyphonic synthesizer.";
    cfg.headline = "Dual-filter HyperSaw & wavetable poly-synth";
    cfg.body = "16 voices of HyperSaw, wavetable, WavePWM, Grain and TZFM with drag-and-drop User WAV tables, "
               "through dual ZDF filters and 17-mode ADAA2 saturation. Every control can be modulated: drag a "
               "source onto it. Drawn LFO shapes, phaser, chorus, tape delay and reverb.";
    // The editor's own black and ink, so the page reads as part of the same instrument.
    cfg.backgroundArgb = 0xff09090bu;
    cfg.headlineArgb = 0xfff3f1ecu;
    cfg.bodyArgb = 0xffa9a7a2u;
    cfg.wordmarkWidth = 250.0f;
    cfg.wordmarkHeight = 54.0f;
    cfg.iconMaxSize = 210.0f;
    cfg.iconWidthFrac = 0.22f;
    cfg.topPadFrac = 0.17f;
    cfg.headlineFont = 21.0f;
    cfg.bodyFont = 15.5f;
    cfg.bodyMaxWidth = 560.0f;
    cfg.bodyHeight = 90.0f;
    cfg.bodyMaxLines = 4;
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()),
      processor_(processor) {}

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
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac") {
            if (processor_.importUserWavFile(f))
                break;
        }
    }
}

} // namespace vl
