// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/sb_brand.h>

#include "sb/archetypes.h"
#include "sb/modulation.h"

#include <string>

namespace sb {

hba::host::StudioAboutConfig aboutConfig() {
    auto cfg = hba::host::kitAboutConfig(1849.44f / 334.0f);
    cfg.wordmarkData = ui::brand::strike_body_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::strike_body_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::strike_body_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::strike_body_tile_svg.size);
    cfg.accessibilitySuffix = ". Phase-locked snare and modal percussion synthesizer.";
    cfg.headline = "Phase-locked snare and modal percussion synthesizer";
    static const std::string body =
        "A pitch-dropping body, a 24-mode struck shell and a ducked wire and click, lined up to the sample. "
        "Punch them through a disperser, a scoop and eleven shapers, route envelopes, an LFO, velocity and "
        "eight macros to " +
        std::to_string(kModDestCount) + " destinations, and drag the hit out as a WAV.";
    cfg.body = body.c_str();
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

// The actions are the starting points; Mutate follows them (hba::host::StudioPluginEditor).
void PluginEditor::addPresetActions(juce::PopupMenu& menu, int firstId) {
    juce::PopupMenu starts;
    for (std::size_t i = 0; i < kArchetypes.size(); ++i)
        starts.addItem(firstId + static_cast<int>(i),
                       juce::String(std::string(makeArchetypeRecipe(kArchetypes[i]).name)));
    menu.addSubMenu("Start from", starts);
}

void PluginEditor::presetAction(int index) {
    if (index >= 0 && index < static_cast<int>(kArchetypes.size()))
        model_.loadArchetype(kArchetypes[static_cast<std::size_t>(index)]);
}

} // namespace sb
