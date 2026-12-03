// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/dt_brand.h>
#include <hba/host/accessible_controls.h>
#include <hba/ui/preset_menu.h>

#include <array>

namespace dt {

namespace {
// The starting points PluginModel::applyArchetype builds, in its order.
constexpr std::array<const char*, 7> kStartingPoints{"Neuro Core 52", "Twin-T 808",  "Analog 909",  "Tech Membrane",
                                                     "Halftime 41",   "Pure Sub 46", "Scalpel Snap"};
} // namespace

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
                         aboutConfig()) {
    model_.openHostPresetMenu = [this](visage::Frame& anchor) { openDatumPresetMenu(anchor); };
}

// The shared host menu (presets by category, Save, Copy A/B) with Datum's preset-level actions between them.
void PluginEditor::openDatumPresetMenu(visage::Frame& anchor) {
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
    for (std::size_t i = 0; i < kStartingPoints.size(); ++i)
        starts.addItem(startAt + static_cast<int>(i), kStartingPoints[i]);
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
                model.mutateKick();
                model.triggerAudition(-1, kFullVelocity);
            } else if (selection >= startAt && selection < startAt + static_cast<int>(kStartingPoints.size())) {
                model.applyArchetype(selection - startAt);
                model.triggerAudition(-1, kFullVelocity);
            } else if (selection >= 1 && selection <= count) {
                model.loadPreset(selection - 1);
            }
        });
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
