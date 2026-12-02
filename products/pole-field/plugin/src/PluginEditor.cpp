// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/pf_brand.h>

#include <algorithm>

namespace pf {

hba::host::StudioAboutConfig aboutConfig() {
    // brand/logo/pole-field-logotype-on-dark.svg is 1611.7 x 334: the mark beside "pole field" (brand/build.py).
    auto cfg = hba::host::kitAboutConfig(1611.7f / 334.0f);
    cfg.wordmarkData = ui::brand::pole_field_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::pole_field_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::pole_field_tile_svg.data; // the app icon's tile, as every kit product's About
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::pole_field_tile_svg.size);
    cfg.accessibilitySuffix = ". 14-pole Z-plane morphing filterbank.";
    cfg.headline = "14-pole Z-plane morphing filterbank";
    cfg.body = "Seven pole-zero sections morphed between the eight corners of twelve filter cubes, with drive between "
               "them, a mono sub lock, audio-rate FM and resonances imprinted from any sound. Move it with four Motion "
               "modulators, the envelope follower, MIDI, eight macros and 32 routes.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         aboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files) {
        const auto ext = juce::File(path).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac")
            return true;
    }
    return false;
}

void PluginEditor::filesDropped(const juce::StringArray& files, int x, int y) {
    // Onto the Imprint page's corner under the pointer; anywhere else, corner A.
    const float sx = static_cast<float>(ui::kDefaultWidth) / static_cast<float>(std::max(1, getWidth()));
    const float sy = static_cast<float>(ui::kDefaultHeight) / static_cast<float>(std::max(1, getHeight()));
    const int slot = std::max(0, view_.imprintSlotAt(static_cast<float>(x) * sx, static_cast<float>(y) * sy));
    for (const auto& path : files) {
        const juce::File file(path);
        const auto ext = file.getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".flac") {
            if (model_.imprintFileToSlot(file, slot))
                view_.setFocus(5); // the Imprint page, so the corner it went to shows
            return;
        }
    }
}

} // namespace pf
