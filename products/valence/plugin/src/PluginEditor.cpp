// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/vl_brand.h>

namespace vl {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    hba::host::StudioAboutConfig cfg;
    cfg.wordmarkData = ui::brand::valence_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::valence_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::valence_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::valence_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Dual-filter HyperSaw, wavetable, and inter-filter ADAA2 polyphonic synthesizer.";
    cfg.headline = "Dual-filter HyperSaw, FFT wavetable & inter-filter ADAA2 poly-synth";
    cfg.body = "16-voice stereo HyperSaw, Radix-2 IFFT & drag-drop User WAV wavetables, WavePWM, Grain, and TZFM "
               "feeding dual ZDF filters (Post-P1 Ladder, Stagger 5, Bode FreqShift, VariSlope), 17-mode ADAA2 & Spice "
               "saturation, 8-slot Mod Matrix, custom LFO curves, 12-pole Phaser, and Tape Doppler Delay.";
    cfg.backgroundArgb = 0xff0a0d12u;
    cfg.wordmarkWidth = 280.0f;
    cfg.wordmarkHeight = 62.0f;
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
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         makeAboutConfig()),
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
