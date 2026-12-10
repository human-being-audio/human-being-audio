// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include "pf/renamed.h"

#include <hba/core/test_signals.h>

#include <hba/kit/library.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pf {

namespace {
// Undo and A/B hold the sound, not the CPU: Quality is never recorded, restored or compared.
bool inHistory(ParamId id) { return id != ParamId::quality; }

} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory, kRenamedFavourites) {
    refreshVisuals();
}

PluginModel::~PluginModel() { *alive_ = false; }

void PluginModel::refreshVisuals() {
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    invalidateRest();
}

void PluginModel::switchToImprintCube() {
    // Part of the imprint's undo step: the cube joins it.
    if (std::lround(get(ParamId::cube)) == kNumCubes - 1)
        return;
    applyingSnapshot_ = true;
    begin(ParamId::cube);
    set(ParamId::cube, static_cast<float>(kNumCubes - 1));
    end(ParamId::cube);
    applyingSnapshot_ = false;
}

bool PluginModel::imprintFileToSlot(const juce::File& file, int slot) {
    if (!file.existsAsFile() || slot < 0 || slot >= kNumImprintSlots)
        return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0 || reader->numChannels > 16 ||
        reader->sampleRate < 8000.0 || reader->sampleRate > 768000.0)
        return false;
    // Up to 4 seconds is plenty for the analysis, so even a long file imprints at once.
    const int maxSamples = static_cast<int>(
        std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 4.0)));
    if (maxSamples <= 0)
        return false;
    juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), maxSamples);
    reader->read(&audio, 0, maxSamples, 0, true, true);
    std::vector<float> mono(static_cast<std::size_t>(maxSamples), 0.0f);
    const int channels = audio.getNumChannels();
    const float invCh = 1.0f / static_cast<float>(std::max(1, channels));
    for (int c = 0; c < channels; ++c) {
        const float* src = audio.getReadPointer(c);
        for (int i = 0; i < maxSamples; ++i)
            mono[static_cast<std::size_t>(i)] += src[i] * invCh;
    }
    const CornerSpec corner = imprintFromAudio(mono, reader->sampleRate);
    recordUndoBoundary();
    // The whole name: each place that draws it fits it to its own width (a screen reader hears it all).
    processor_.imprint.setSlot(slot, corner, file.getFileNameWithoutExtension().toStdString());
    switchToImprintCube();
    return true;
}

void PluginModel::browseImprintAudioSlot(int slot) {
    const int clampedSlot = std::clamp(slot, 0, kNumImprintSlots - 1);
    static constexpr std::array<const char*, kNumImprintSlots> kCornerLetters{"A", "B", "C", "D"};
    fileChooser_ = std::make_unique<juce::FileChooser>(
        juce::String("Imprint corner ") + kCornerLetters[static_cast<std::size_t>(clampedSlot)] + " from audio",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.aiff;*.aif;*.flac");
    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    auto alive = alive_;
    fileChooser_->launchAsync(flags, [this, alive, clampedSlot](const juce::FileChooser& chooser) {
        if (!*alive)
            return;
        imprintFileToSlot(chooser.getResult(), clampedSlot);
    });
}

bool PluginModel::captureLiveImprint(int slot) {
    const int clampedSlot = std::clamp(slot, 0, kNumImprintSlots - 1);
    std::vector<float> mono;
    double sr = 48000.0;
    processor_.analysis.snapshotInput(mono, sr);
    if (mono.size() < 256)
        return false;
    double energy = 0.0;
    for (float s : mono)
        energy += static_cast<double>(s) * static_cast<double>(s);
    if (std::sqrt(energy / static_cast<double>(mono.size())) < 1.0e-5)
        return false;
    const CornerSpec corner = imprintFromAudio(mono, sr);
    recordUndoBoundary();
    static constexpr std::array<const char*, kNumImprintSlots> kLiveNames{"Live A", "Live B", "Live C", "Live D"};
    processor_.imprint.setSlot(clampedSlot, corner, kLiveNames[static_cast<std::size_t>(clampedSlot)]);
    switchToImprintCube();
    return true;
}

void PluginModel::clearImprintSlot(int slot) {
    if (!processor_.imprint.get().slotEnabled(slot))
        return;
    recordUndoBoundary();
    processor_.imprint.clearSlot(slot);
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(serialisePreset(preset));
    // Half a second of the test material through the preset at 172 BPM; the print reads its settled end.
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock, 2);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        engine->setImprint(preset.imprint);
        const auto audio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = audio[i * 2];
            right[i] = audio[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.imprint = processor_.imprint.get();
    s.imprintLabels = processor_.imprint.slotLabels();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.imprint.get() == snapshot.imprint) || processor_.imprint.slotLabels() != snapshot.imprintLabels) {
        if (snapshot.imprint.hasAny())
            processor_.imprint.setAll(snapshot.imprint, snapshot.imprintLabels);
        else
            processor_.imprint.clear();
    }
}

} // namespace pf
