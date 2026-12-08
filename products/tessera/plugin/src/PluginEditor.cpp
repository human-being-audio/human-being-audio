// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/ts_brand.h>

namespace ts {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/tessera-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1382.04f / 334.0f);
    cfg.wordmarkData = ui::brand::tessera_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::tessera_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::tessera_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::tessera_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". 2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer.";
    cfg.headline = "2D Voronoi timbre-terrain granular synthesizer";
    cfg.body = "Tessellates any audio sample or six built-in soundscapes into a playable 2D Voronoi map. "
               "Rate-aware WSOLA and extrema-locked Silk, Cloud and Prism grain engines feed 23 studio filters, "
               "lowest-note mono sub lock, ADAA2 warmth and an 8x8 Kronecker Halo, with full MPE and drag-out WAV.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files) {
        if (SampleStore::isSupportedFile(juce::File(path)))
            return true;
    }
    return false;
}

void PluginEditor::fileDragEnter(const juce::StringArray& files, int, int) {
    if (isInterestedInFileDrag(files))
        model_.setDraggingFileOver(true);
}

void PluginEditor::fileDragExit(const juce::StringArray&) { model_.setDraggingFileOver(false); }

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    model_.setDraggingFileOver(false);
    for (const auto& path : files) {
        const juce::File f(path);
        if (SampleStore::isSupportedFile(f)) {
            if (model_.importSampleFile(f))
                break;
        }
    }
}

} // namespace ts
