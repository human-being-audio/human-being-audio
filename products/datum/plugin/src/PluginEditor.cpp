// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/dt_brand.h>

namespace dt {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/datum-logotype-on-dark.svg is 1248.32 x 334: the mark beside "datum" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1248.32f / 334.0f);
    cfg.wordmarkData = ui::brand::datum_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::datum_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::datum_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::datum_tile_svg.size);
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
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

// Action 0 is Mutate, 1.. the starting points.
void PluginEditor::addPresetActions(juce::PopupMenu& menu, int firstId) {
    juce::PopupMenu starts;
    for (std::size_t i = 0; i < PluginModel::kStartingPoints.size(); ++i)
        starts.addItem(firstId + 1 + static_cast<int>(i), PluginModel::kStartingPoints[i]);
    menu.addSubMenu("Start from", starts);
    menu.addItem(firstId, "Mutate");
}

void PluginEditor::presetAction(int index) {
    if (index == 0)
        model_.mutateKick();
    else if (index <= static_cast<int>(PluginModel::kStartingPoints.size()))
        model_.applyArchetype(index - 1);
    else
        return;
    model_.triggerAudition(-1, kFullVelocity);
}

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
        if ((ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac") && model_.loadClickFile(f))
            break;
    }
}

} // namespace dt
