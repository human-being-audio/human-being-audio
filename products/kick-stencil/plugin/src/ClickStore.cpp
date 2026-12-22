// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ClickStore.h"

#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>

#include <algorithm>
#include <cmath>

namespace dt {

ClickStore::ClickStore(PublishFn onPublish, ClearFn onClear)
    : onPublish_(std::move(onPublish)), onClear_(std::move(onClear)) {}

ClickStore::~ClickStore() { *alive_ = false; }

std::string ClickStore::loadAudioFile(const juce::File& file, const Params& params, const Patch& patch) {
    // Only the first ClickSample::kPlayableSeconds can ever play, so read no more than that.
    auto loaded = hba::host::loadAudioFile(
        file, {.maxSeconds = ClickSample::kPlayableSeconds, .maxFrames = ClickSample::kMaxSamples, .mono = true});
    if (!loaded.ok())
        return loaded.error;
    static_assert(ClickSample::kMinSampleRate <= hba::host::kMinLoadSampleRate &&
                      ClickSample::kMaxSampleRate >= hba::host::kMaxLoadSampleRate,
                  "a click plays at every rate the loader reads: refuse the others here, with a message");

    ClickSample s;
    s.sampleRate = loaded.audio.sampleRate;
    s.name = std::move(loaded.audio.name);
    s.mono = std::move(loaded.audio.channels[0]);
    float peak = 0.0f;
    for (const float v : s.mono)
        peak = std::max(peak, std::abs(v));
    if (peak > 1.0e-5f) {
        const float norm = 0.95f / peak;
        for (float& x : s.mono)
            x *= norm;
    }

    s.trimToPlayable();
    Engine::autoAlignClick(params, patch, s);

    replace(std::move(s));
    return {};
}

void ClickStore::browseLoadWavAsync(std::function<void(const juce::File&)> onChosen) {
    chooser_ = std::make_unique<juce::FileChooser>("Load Click Transient Sample", juce::File{},
                                                   hba::host::audioFileWildcards());
    const auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [alive, cb = std::move(onChosen)](const juce::FileChooser& fc) {
                              if (!*alive)
                                  return;
                              const auto file = fc.getResult();
                              if (file.existsAsFile() && cb)
                                  cb(file);
                          });
}

void ClickStore::alignCurrent(const Params& params, const Patch& patch) {
    const juce::ScopedLock scoped(lock_);
    if (!sample_.valid())
        return;
    auto s = sample_;
    Engine::autoAlignClick(params, patch, s);
    replace(std::move(s));
}

void ClickStore::replace(ClickSample sample) {
    const juce::ScopedLock scoped(lock_);
    sample_ = std::move(sample);
    if (sample_.valid())
        onPublish_(sample_);
    else
        onClear_();
    hasSample_.store(sample_.valid(), std::memory_order_release);
    version_.fetch_add(1, std::memory_order_release);
}

void ClickStore::clear() { replace({}); }

void ClickStore::appendState(juce::ValueTree& session) const {
    const auto sample = copySample();
    if (!sample.valid())
        return;
    juce::MemoryOutputStream pcm;
    for (float v : sample.mono)
        pcm.writeFloat(v);
    juce::ValueTree click("ClickSample");
    click.setProperty("version", 1, nullptr);
    click.setProperty("rate", sample.sampleRate, nullptr);
    click.setProperty("offset", sample.offsetSamples, nullptr);
    click.setProperty("polarity", sample.polarity, nullptr);
    click.setProperty("name", juce::String(sample.name), nullptr);
    click.setProperty("pcm", pcm.getMemoryBlock(), nullptr);
    session.appendChild(click, nullptr);
}

bool ClickStore::decodeState(juce::ValueTree& session, ClickSample& sample) {
    const auto click = session.getChildWithName("ClickSample");
    if (!click.isValid())
        return true;
    // The child never belongs in the APVTS state, whether or not it decodes.
    session.removeChild(click, nullptr);
    ClickSample decoded;
    const auto* pcm = click["pcm"].getBinaryData();
    if (static_cast<int>(click["version"]) != 1 || pcm == nullptr || pcm->isEmpty() ||
        pcm->getSize() % sizeof(float) != 0 || pcm->getSize() > ClickSample::kMaxSamples * sizeof(float))
        return false;
    decoded.sampleRate = click["rate"];
    decoded.offsetSamples = click["offset"];
    decoded.polarity = click["polarity"];
    decoded.name = click["name"].toString().toStdString();
    const auto frames = pcm->getSize() / sizeof(float);
    if (!ClickSample::supportedRate(decoded.sampleRate) || decoded.offsetSamples < -decoded.maxDelaySamples() ||
        (decoded.offsetSamples >= 0 && static_cast<std::size_t>(decoded.offsetSamples) >= frames) ||
        std::abs(decoded.polarity) != 1.0f)
        return false;
    juce::MemoryInputStream stream(*pcm, false);
    decoded.mono.resize(frames);
    for (float& v : decoded.mono) {
        v = stream.readFloat();
        if (!std::isfinite(v))
            return false;
    }
    if (decoded.mono.size() > decoded.playableSamples())
        decoded.trimToPlayable();
    sample = std::move(decoded);
    return true;
}

std::string ClickStore::name() const {
    const juce::ScopedLock scoped(lock_);
    return sample_.name;
}

ClickSample ClickStore::copySample() const {
    const juce::ScopedLock scoped(lock_);
    return sample_;
}

} // namespace dt
