// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "SampleStore.h"

#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rc {

namespace {
constexpr float kMaxScale = 1000.0f;
}

SampleStore::SampleStore(PublishFn onPublish, ClearFn onClear)
    : onPublish_(std::move(onPublish)), onClear_(std::move(onClear)) {}

SampleStore::~SampleStore() { *alive_ = false; }

std::string SampleStore::loadAudioFile(const juce::File& file) {
    const auto fail = [&file](const char* why) { return file.getFileName().toStdString() + why; };
    // Read slightly past kMaxSeconds so leading-silence trim still preserves up to 2.0 s of content.
    const auto loaded = hba::host::loadAudioFile(
        file, {.maxSeconds = UserSample::kMaxSeconds + 0.5, .maxFrames = UserSample::kMaxFrames});
    if (!loaded.ok())
        return loaded.error;
    if (!UserSample::supportedRate(loaded.audio.sampleRate))
        return fail(" has a sample rate above 384 kHz; Hitglide plays files from 8 kHz to 384 kHz.");
    const double rate = loaded.audio.sampleRate;
    const auto maxSecondsFrames = static_cast<std::int64_t>(std::ceil(rate * UserSample::kMaxSeconds));
    const int numRead = static_cast<int>(loaded.audio.frames());
    if (numRead < 64)
        return fail(" is too short to play.");
    const auto& inL = loaded.audio.channels[0];
    const auto& inR = loaded.audio.channels[1];

    // Locate first sample above -48 dBFS (0.004) so dropped samples launch tightly on Beat 1.
    int firstAudible = 0;
    float globalPeak = 0.0f;
    for (int i = 0; i < numRead; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        globalPeak = std::max({globalPeak, std::abs(inL[ii]), std::abs(inR[ii])});
    }
    if (globalPeak < 1.0e-5f)
        return fail(" is silent.");

    const float trimThresh = std::max(0.004f, globalPeak * 0.015f);
    for (int i = 0; i < numRead; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        if (std::max(std::abs(inL[ii]), std::abs(inR[ii])) >= trimThresh) {
            const int preRoll = std::max(0, static_cast<int>(0.0012 * rate));
            firstAudible = std::max(0, i - preRoll);
            break;
        }
    }

    const int trimmedLen =
        static_cast<int>(std::min<std::int64_t>({static_cast<std::int64_t>(numRead - firstAudible), maxSecondsFrames,
                                                 static_cast<std::int64_t>(UserSample::kMaxFrames)}));
    if (trimmedLen < 64)
        return fail(" is too short to play.");

    UserSample s;
    s.sampleRate = rate;
    s.name = loaded.audio.name;
    s.left.resize(static_cast<std::size_t>(trimmedLen));
    s.right.resize(static_cast<std::size_t>(trimmedLen));

    // Gently normalize peak to -1.5 dBFS (0.84) when sample is quiet or clipping so loudness stays consistent.
    const float gain = (globalPeak > 0.96f || globalPeak < 0.35f) ? (0.84f / globalPeak) : 1.0f;
    for (int i = 0; i < trimmedLen; ++i) {
        const auto src = static_cast<std::size_t>(firstAudible + i);
        const float l = inL[src] * gain;
        const float r = inR[src] * gain;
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
    return {};
}

void SampleStore::browseLoadAsync(std::function<void(const juce::File&)> onChosen) {
    chooser_ =
        std::make_unique<juce::FileChooser>("Load Transient Sample", juce::File{}, hba::host::audioFileWildcards());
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
    // Input can lift a captured hit above full scale: it is stored at full scale, with the gain that restores it.
    float scale = 1.0f;
    for (int i = 0; i < n; ++i)
        scale = std::max({scale, std::abs(sample.left[static_cast<std::size_t>(i)]),
                          std::abs(sample.right[static_cast<std::size_t>(i)])});
    scale = std::min(scale, kMaxScale);
    juce::MemoryOutputStream pcm(static_cast<std::size_t>(n) * 4u);
    for (int i = 0; i < n; ++i) {
        const auto l = static_cast<std::int16_t>(
            std::lround(std::clamp(sample.left[static_cast<std::size_t>(i)] / scale, -1.0f, 1.0f) * 32767.0f));
        const auto r = static_cast<std::int16_t>(
            std::lround(std::clamp(sample.right[static_cast<std::size_t>(i)] / scale, -1.0f, 1.0f) * 32767.0f));
        pcm.writeShort(l);
        pcm.writeShort(r);
    }
    juce::ValueTree node(tag);
    node.setProperty("version", 1, nullptr);
    node.setProperty("rate", sample.sampleRate, nullptr);
    node.setProperty("name", juce::String::fromUTF8(sample.name.c_str()), nullptr);
    if (scale > 1.0f)
        node.setProperty("scale", scale, nullptr);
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
    const auto scale = static_cast<float>(static_cast<double>(node.getProperty("scale", 1.0)));
    if (!(scale > 0.0f && scale <= kMaxScale))
        return false;
    decoded.name = node["name"].toString().toStdString();
    decoded.left.resize(frames);
    decoded.right.resize(frames);

    juce::MemoryInputStream stream(*pcm, false);
    const float gain = scale / 32767.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        decoded.left[i] = static_cast<float>(stream.readShort()) * gain;
        decoded.right[i] = static_cast<float>(stream.readShort()) * gain;
    }
    decoded.analyse();
    sample = std::move(decoded);
    return true;
}

void SampleStore::appendState(juce::ValueTree& session) const {
    const auto sample = copySample();
    if (sample.valid())
        appendSampleNode(session, "HitglideSample", sample);
}

bool SampleStore::decodeState(juce::ValueTree& session, UserSample& sample) {
    return decodeSampleNode(session, "HitglideSample", sample);
}

} // namespace rc
