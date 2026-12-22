// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"

#include <embedded/vn_brand.h>
#include <hba/host/audio_files.h>

namespace vn {

hba::host::StudioAboutConfig aboutConfig() {
    // Aspect ratio of brand/logo/kymogram-logotype-on-dark.svg (width / 334).
    auto cfg = hba::host::kitAboutConfig(1784.35f / 334.0f);
    cfg.wordmarkData = ui::brand::kymogram_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::kymogram_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::kymogram_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::kymogram_mark_on_dark_svg.size);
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

namespace {
// A host can supply several items. Show precisely the source that release will load, without
// opening any files on drag enter. Live supplies the backing file even for a trimmed clip.
juce::String droppedSource(const juce::StringArray& files) {
    for (const auto& path : files)
        if (juce::File::isAbsolutePath(path) && hba::host::isAudioFile(path.toStdString()))
            return path;
    return {};
}
} // namespace

bool PluginEditor::isInterestedInFileDrag(const juce::StringArray& files) { return droppedSource(files).isNotEmpty(); }

void PluginEditor::fileDragEnter(const juce::StringArray& files, int, int) {
    model_.setSampleDropName(juce::File(droppedSource(files)).getFileName().toStdString());
}

void PluginEditor::fileDragExit(const juce::StringArray&) { model_.setSampleDropName({}); }

void PluginEditor::filesDropped(const juce::StringArray& files, int, int) {
    model_.setSampleDropName({});
    if (const auto path = droppedSource(files); path.isNotEmpty() && model_.loadSampleFile(path.toStdString()))
        view_.setFocus(0); // the Source page, where the window over it is set
}

} // namespace vn
