// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/dt_brand.h>
#include <hba/host/audio_files.h>

namespace dt {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/kick-stencil-logotype-on-dark.svg is 1248.32 x 334: the mark beside "kick-stencil" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1853.23f / 334.0f);
    cfg.wordmarkData = ui::brand::kick_stencil_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::kick_stencil_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::kick_stencil_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::kick_stencil_tile_svg.size);
    cfg.accessibilitySuffix = ". Kick synthesizer, tuned and phase-matched to your bass.";
    cfg.headline = "Kick synthesizer, tuned and phase-matched to your bass";
    cfg.body = "A sine, Twin-T, harmonic or membrane core under a drawn pitch sweep; a beater, FM and noise for the "
               "attack; sub, body and click balanced through twelve shapers, a box cut, a phase rotator and a "
               "sample-peak ceiling. Sub-Link tunes it to the bass on its sidechain and matches its phase. Route "
               "envelopes, an LFO, velocity and eight macros to 44 destinations, arrange four kit slots, and drag "
               "out WAV or MIDI.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

// The actions are the starting points; Mutate follows them (hba::host::StudioPluginEditor).
void PluginEditor::addPresetActions(juce::PopupMenu& menu, int firstId) {
    juce::PopupMenu starts;
    for (std::size_t i = 0; i < PluginModel::kStartingPoints.size(); ++i)
        starts.addItem(firstId + static_cast<int>(i), PluginModel::kStartingPoints[i]);
    menu.addSubMenu("Start from", starts);
}

void PluginEditor::presetAction(int index) {
    if (index < 0 || index >= static_cast<int>(PluginModel::kStartingPoints.size()))
        return;
    model_.applyArchetype(index);
    model_.triggerAudition(-1, kFullVelocity);
}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()))
            return true;
    return false;
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()) && model_.loadClickFile(juce::File(path)))
            break;
}

} // namespace dt
