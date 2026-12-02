// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/sb_brand.h>
#include <hba/host/accessible_controls.h>
#include <hba/ui/preset_menu.h>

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
                         aboutConfig()) {
    model_.openHostPresetMenu = [this](visage::Frame& anchor) { openStrikePresetMenu(anchor); };
}

// The shared host menu (presets by category, Save, Copy A/B) with the starting points and Mutate between them.
void PluginEditor::openStrikePresetMenu(visage::Frame& anchor) {
    // Item ids: preset index + 1 (JUCE reserves 0 for "dismissed"), then the actions after the presets.
    juce::PopupMenu menu;
    const auto presets = model_.presets();
    const int count = static_cast<int>(presets.size());
    hba::ui::forEachPresetGroup(presets, [&](const auto& category, std::size_t first, std::size_t last) {
        juce::PopupMenu group;
        for (std::size_t i = first; i < last; ++i)
            group.addItem(static_cast<int>(i) + 1, juce::String::fromUTF8(presets[i].name.c_str()));
        menu.addSubMenu(juce::String::fromUTF8(category.c_str()), group);
    });
    menu.addSeparator();
    const int startAt = count + 10;
    juce::PopupMenu starts;
    for (std::size_t i = 0; i < kArchetypes.size(); ++i)
        starts.addItem(startAt + static_cast<int>(i),
                       juce::String(std::string(makeArchetypeRecipe(kArchetypes[i]).name)));
    menu.addSubMenu("Start from", starts);
    menu.addItem(count + 3, "Mutate");
    menu.addSeparator();
    menu.addItem(count + 1, hba::ui::kSaveUserPresetLabel);
    menu.addItem(count + 2, hba::ui::copyABMenuLabel(model_.isSlotB()));
    const auto area = hba::host::controlBounds(anchor, view_.rootFrame(), getWidth());
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(area)),
        [editor = juce::Component::SafePointer<PluginEditor>(this), count, startAt](int selection) {
            if (!editor || selection == 0)
                return;
            auto& model = editor->model_;
            if (selection == count + 1) {
                model.savePreset();
            } else if (selection == count + 2) {
                model.copyAB();
            } else if (selection == count + 3) {
                model.mutateSound();
                model.triggerAudition(Articulation::main, kShownVelocity);
            } else if (selection >= startAt && selection < startAt + static_cast<int>(kArchetypes.size())) {
                model.loadArchetype(kArchetypes[static_cast<std::size_t>(selection - startAt)]);
                model.triggerAudition(Articulation::main, kShownVelocity);
            } else if (selection >= 1 && selection <= count) {
                model.loadPreset(selection - 1);
            }
        });
}

} // namespace sb
