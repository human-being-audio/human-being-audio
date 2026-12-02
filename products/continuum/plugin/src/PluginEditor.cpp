// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include <embedded/cn_brand.h>

namespace cn {

namespace {
hba::host::StudioAboutConfig makeAboutConfig() {
    // brand/logo/continuum-logotype-on-dark.svg is 1779.42 x 334
    auto cfg = hba::host::kitAboutConfig(1779.42f / 334.0f);
    cfg.wordmarkData = ui::brand::continuum_logotype_on_dark_svg.data;
    cfg.wordmarkSize = static_cast<std::size_t>(ui::brand::continuum_logotype_on_dark_svg.size);
    cfg.monogramData = ui::brand::continuum_mark_on_dark_svg.data;
    cfg.monogramSize = static_cast<std::size_t>(ui::brand::continuum_mark_on_dark_svg.size);
    cfg.accessibilitySuffix =
        ". Real-time Optimal Transport, Concatenative Convolution and Giant-FFT Time-Sculpture FX.";
    cfg.headline = "Spectral transport, concatenative corpus & Giant-FFT time sculpture";
    cfg.body =
        "Morph live audio along 1D Wasserstein spectral geodesics so partials glide in pitch instead of "
        "crossfading, convolve through a 6x6 minimum-phase perceptual corpus map tracked live by input "
        "features, or run single-phrase Giant-FFT group-delay reordering, zero-phase palindromes and "
        "Jacobi-Anger spectral echoes — anchored by an exact LR4 mono sub shield and unity-sum transient bypass.";
    return cfg;
}
} // namespace

PluginEditor::PluginEditor(PluginProcessor& processor)
    : StudioPluginEditor(processor, ui::kMinWidth, ui::kMinHeight, ui::kDefaultWidth, ui::kDefaultHeight, 0xff09090bu,
                         makeAboutConfig()) {}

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
        if ((ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac") && model_.loadAudioFile(f))
            break;
    }
}

} // namespace cn
