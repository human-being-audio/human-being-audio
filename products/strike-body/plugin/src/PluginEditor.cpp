// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/sb_brand.h>

#include "sb/archetypes.h"

namespace sb {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/strike-body-logotype-on-dark.svg is 1849 x 334: the mark beside "strike body" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1849.44f / 334.0f);
    cfg.wordmarkData = ui::brand::strike_body_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::strike_body_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::strike_body_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::strike_body_tile_svg.size);
    cfg.accessibilitySuffix = ". Phase-locked snare and modal percussion synthesizer.";
    cfg.headline = "Phase-locked snare and modal percussion synthesizer";
    cfg.body = "A pitch-dropping body, a 24-mode struck shell and a ducked wire and click, lined up to the sample. "
               "Punch them through a disperser, a scoop and eleven shapers, route envelopes, an LFO, velocity and "
               "eight macros to 40 destinations, and drag the hit out as a WAV.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

// Action 0 is Mutate, 1.. the starting points.
void PluginEditor::addPresetActions(juce::PopupMenu& menu, int firstId) {
    juce::PopupMenu starts;
    for (std::size_t i = 0; i < kArchetypes.size(); ++i)
        starts.addItem(firstId + 1 + static_cast<int>(i),
                       juce::String(std::string(makeArchetypeRecipe(kArchetypes[i]).name)));
    menu.addSubMenu("Start from", starts);
    menu.addItem(firstId, "Mutate");
}

void PluginEditor::presetAction(int index) {
    if (index == 0)
        model_.mutateSound(); // strikes the preview hit itself
    else if (index <= static_cast<int>(kArchetypes.size()))
        model_.loadArchetype(kArchetypes[static_cast<std::size_t>(index - 1)]);
}

} // namespace sb
