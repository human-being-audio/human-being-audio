// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SampleStore.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rc {

SampleStore::SampleStore(PublishFn onPublish, ClearFn onClear)
    : onPublish_(std::move(onPublish)), onClear_(std::move(onClear)) {}

SampleStore::~SampleStore() { *alive_ = false; }

bool SampleStore::loadAudioFile(const juce::File& file) {
    if (!file.existsAsFile())
        return false;
    if (formats_.getNumKnownFormats() == 0)
        formats_.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats_.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        return false;
    if (!UserSample::supportedRate(reader->sampleRate))
        return false;

    const double rate = reader->sampleRate;
    const auto maxSecondsFrames = static_cast<juce::int64>(std::ceil(rate * UserSample::kMaxSeconds));
    // Read slightly past kMaxSeconds so leading-silence trim still preserves up to 2.0 s of content.
    const auto readLimit = static_cast<juce::int64>(std::ceil(rate * (UserSample::kMaxSeconds + 0.5)));
    const int numRead = static_cast<int>(
        std::min<juce::int64>({reader->lengthInSamples, readLimit, static_cast<juce::int64>(UserSample::kMaxFrames)}));
    if (numRead < 64)
        return false;

    juce::AudioBuffer<float> tmp(static_cast<int>(reader->numChannels), numRead);
    if (!reader->read(&tmp, 0, numRead, 0, true, true))
        return false;

    const int chCount = tmp.getNumChannels();
    // Locate first sample above -48 dBFS (0.004) so dropped samples launch tightly on Beat 1.
    int firstAudible = 0;
    float globalPeak = 0.0f;
    for (int i = 0; i < numRead; ++i) {
        const float l = tmp.getSample(0, i);
        const float r = chCount > 1 ? tmp.getSample(1, i) : l;
        if (!std::isfinite(l) || !std::isfinite(r))
            return false;
        const float m = std::max(std::abs(l), std::abs(r));
        globalPeak = std::max(globalPeak, m);
    }
    if (globalPeak < 1.0e-5f)
        return false;

    const float trimThresh = std::max(0.004f, globalPeak * 0.015f);
    for (int i = 0; i < numRead; ++i) {
        const float l = tmp.getSample(0, i);
        const float r = chCount > 1 ? tmp.getSample(1, i) : l;
        if (std::max(std::abs(l), std::abs(r)) >= trimThresh) {
            const int preRoll = std::max(0, static_cast<int>(0.0012 * rate));
            firstAudible = std::max(0, i - preRoll);
            break;
        }
    }

    const int trimmedLen =
        static_cast<int>(std::min<juce::int64>({static_cast<juce::int64>(numRead - firstAudible), maxSecondsFrames,
                                                static_cast<juce::int64>(UserSample::kMaxFrames)}));
    if (trimmedLen < 64)
        return false;

    UserSample s;
    s.sampleRate = rate;
    s.name = file.getFileNameWithoutExtension().toStdString();
    s.left.resize(static_cast<std::size_t>(trimmedLen));
    s.right.resize(static_cast<std::size_t>(trimmedLen));

    // Gently normalize peak to -1.5 dBFS (0.84) when sample is quiet or clipping so loudness stays consistent.
    const float gain = (globalPeak > 0.96f || globalPeak < 0.35f) ? (0.84f / globalPeak) : 1.0f;
    for (int i = 0; i < trimmedLen; ++i) {
        const int src = firstAudible + i;
        const float l = tmp.getSample(0, src) * gain;
        const float r = (chCount > 1 ? tmp.getSample(1, src) : tmp.getSample(0, src)) * gain;
        s.left[static_cast<std::size_t>(i)] = std::clamp(l, -1.0f, 1.0f);
        s.right[static_cast<std::size_t>(i)] = std::clamp(r, -1.0f, 1.0f);
    }
    // 2 ms micro-fade on tail to avoid clicks if truncated at 2.0 s.
    const int fadeN = std::min(trimmedLen / 4, std::max(16, static_cast<int>(0.002 * rate)));
    for (int i = 0; i < fadeN; ++i) {
        const float w = static_cast<float>(fadeN - i) / static_cast<float>(fadeN);
        const auto idx = static_cast<std::size_t>(trimmedLen - fadeN + i);
        s.left[idx] *= w;
        s.right[idx] *= w;
    }

    s.analyse();
    replace(std::move(s));
    return true;
}

void SampleStore::browseLoadAsync(std::function<void(const juce::File&)> onChosen) {
    chooser_ =
        std::make_unique<juce::FileChooser>("Load Transient Sample", juce::File{}, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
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

void SampleStore::replace(UserSample sample) {
    const juce::ScopedLock scoped(lock_);
    sample_ = std::move(sample);
    if (sample_.valid())
        onPublish_(sample_);
    else
        onClear_();
    hasSample_.store(sample_.valid(), std::memory_order_release);
    version_.fetch_add(1, std::memory_order_release);
}

void SampleStore::clear() { replace({}); }

void SampleStore::republish() const {
    const juce::ScopedLock scoped(lock_);
    if (sample_.valid())
        onPublish_(sample_);
    else
        onClear_();
}

std::string SampleStore::name() const {
    const juce::ScopedLock scoped(lock_);
    return sample_.name;
}

UserSample SampleStore::copySample() const {
    const juce::ScopedLock scoped(lock_);
    return sample_;
}

void SampleStore::appendSampleNode(juce::ValueTree& session, const juce::Identifier& tag, const UserSample& sample) {
    if (!sample.valid())
        return;
    const int n = sample.frames();
    // Compact 16-bit interleaved stereo PCM (>96 dB SNR, half the XML/Base64 footprint of float32).
    juce::MemoryOutputStream pcm(static_cast<std::size_t>(n) * 4u);
    for (int i = 0; i < n; ++i) {
        const auto l = static_cast<std::int16_t>(
            std::lround(std::clamp(sample.left[static_cast<std::size_t>(i)], -1.0f, 1.0f) * 32767.0f));
        const auto r = static_cast<std::int16_t>(
            std::lround(std::clamp(sample.right[static_cast<std::size_t>(i)], -1.0f, 1.0f) * 32767.0f));
        pcm.writeShort(l);
        pcm.writeShort(r);
    }
    juce::ValueTree node(tag);
    node.setProperty("version", 1, nullptr);
    node.setProperty("rate", sample.sampleRate, nullptr);
    node.setProperty("name", juce::String::fromUTF8(sample.name.c_str()), nullptr);
    node.setProperty("pcm16", pcm.getMemoryBlock(), nullptr);
    session.appendChild(node, nullptr);
}

bool SampleStore::decodeSampleNode(juce::ValueTree& session, const juce::Identifier& tag, UserSample& sample) {
    const auto node = session.getChildWithName(tag);
    if (!node.isValid())
        return true;
    session.removeChild(node, nullptr);

    const auto* pcm = node["pcm16"].getBinaryData();
    if (static_cast<int>(node["version"]) != 1 || pcm == nullptr || pcm->isEmpty() || (pcm->getSize() % 4u) != 0u)
        return false;
    const std::size_t frames = pcm->getSize() / 4u;
    if (frames < 64u || frames > static_cast<std::size_t>(UserSample::kMaxFrames))
        return false;

    UserSample decoded;
    decoded.sampleRate = node["rate"];
    if (!UserSample::supportedRate(decoded.sampleRate))
        return false;
    decoded.name = node["name"].toString().toStdString();
    decoded.left.resize(frames);
    decoded.right.resize(frames);

    juce::MemoryInputStream stream(*pcm, false);
    constexpr float kInv = 1.0f / 32767.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        decoded.left[i] = static_cast<float>(stream.readShort()) * kInv;
        decoded.right[i] = static_cast<float>(stream.readShort()) * kInv;
    }
    decoded.analyse();
    sample = std::move(decoded);
    return true;
}

void SampleStore::appendState(juce::ValueTree& session) const {
    const auto sample = copySample();
    if (sample.valid())
        appendSampleNode(session, "RecoilSample", sample);
}

bool SampleStore::decodeState(juce::ValueTree& session, UserSample& sample) {
    return decodeSampleNode(session, "RecoilSample", sample);
}

} // namespace rc
