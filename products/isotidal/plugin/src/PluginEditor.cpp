// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/so_brand.h>
#include <hba/host/audio_files.h>

namespace so {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/isotidal-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1354.11f / 334.0f);
    cfg.wordmarkData = ui::brand::isotidal_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::isotidal_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::isotidal_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::isotidal_mark_on_dark_svg.size);
    cfg.accessibilitySuffix = ". Additive polyphonic synthesizer.";
    cfg.headline = "A still centre in a moving spectrum";
    cfg.body = "Each note starts with a mono fundamental. Above it, up to 511 partials bend through a prism, "
               "flow into their neighbours and dissolve into breath. Drag across the field to conduct the wave. "
               "Drop an audio file or PNG to play its spectrum, then automate Position to travel through it.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    return files.size() == 1 &&
           (hba::host::isAudioFile(files[0].toStdString()) || juce::File(files[0]).hasFileExtension("png"));
}

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    model_.dropHover = false;
    if (!isInterestedInFileDrag(files))
        return;
    model_.importFile(juce::File(files[0]));
    view_.setFocus(1);
}

} // namespace so
