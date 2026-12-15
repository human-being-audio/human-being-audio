// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/vn_brand.h>
#include <hba/host/audio_files.h>

namespace vn {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/vernier-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1784.35f / 334.0f);
    cfg.wordmarkData = ui::brand::vernier_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::vernier_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::vernier_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::vernier_mark_on_dark_svg.size);
    cfg.accessibilitySuffix =
        ". Twelve-voice sampler synthesizer with a vintage converter and a morphing z-plane filter.";
    cfg.headline = "Sampler synthesizer with a vintage converter & z-plane filter";
    cfg.body = "Twelve voices play a loop window through any of twenty-four sources or your own sample, as a chromatic "
               "instrument, a Wavescan through scan tables, sixteen slices or a looping synth. Each passes a "
               "converter you clock and quantise, its reconstruction filter and preamp, then a morphing z-plane "
               "filter, and the bus a drive, ensemble, dub delay and room.";
    return cfg;
}

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, {ui::kDefaultWidth, ui::kDefaultHeight}, 0xff09090bu, aboutConfig()) {}

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files)
        if (hba::host::isAudioFile(path.toStdString()))
            return true;
    return false;
}

void PluginEditor::fileDragEnter(const juce::StringArray&, int, int) { model_.setSampleDropHover(true); }

void PluginEditor::fileDragExit(const juce::StringArray&) { model_.setSampleDropHover(false); }

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    model_.setSampleDropHover(false);
    for (const auto& path : files)
        if (model_.loadSampleFile(path.toStdString())) {
            view_.setFocus(0); // the Source page, where the window over it is set
            return;
        }
}

} // namespace vn
