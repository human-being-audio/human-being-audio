// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/rc_brand.h>

namespace rc {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/recoil-logotype-on-dark.svg is 1151 x 334 (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1151.0f / 334.0f);
    cfg.wordmarkData = ui::brand::recoil_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::recoil_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::recoil_tile_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::recoil_tile_svg.size);
    cfg.accessibilitySuffix = ". Closed-loop ballistic rhythm-to-pitch continuum instrument and break-to-tone FX.";
    cfg.headline = "Closed-loop ballistic rhythm-to-pitch continuum & break-to-tone FX";
    cfg.body = "Accelerate or rebound any live captured transient, dropped audio sample or built-in studio hit "
               "across the 30 Hz temporal-fusion threshold into an exact MIDI fundamental or stereo chord while "
               "landing sample-exact on Beat 1. Features five Gauss-Legendre trajectories, dynamics contour, "
               "spectral-matched fusion, LR4 mono sub anchor, 23 filters, Hadamard space, and WAV/MIDI drag-out.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

namespace {
bool isSupportedAudioFile(const juce::File& file) {
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".ogg";
}
} // namespace

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files)
        if (isSupportedAudioFile(juce::File(path)))
            return true;
    return false;
}

void PluginEditor::fileDragEnter(const juce::StringArray& files, int, int) {
    if (isInterestedInFileDrag(files))
        model_.setFileDragActive(true);
}

void PluginEditor::fileDragExit(const juce::StringArray&) { model_.setFileDragActive(false); }

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    model_.setFileDragActive(false);
    for (const auto& path : files) {
        const juce::File f(path);
        if (isSupportedAudioFile(f) && model_.loadSampleFile(f))
            break;
    }
}

} // namespace rc
