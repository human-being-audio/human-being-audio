// SPDX-License-Identifier: AGPL-3.0-or-later
// Message-thread owner of Recoil's dropped/loaded stereo transient sample (and session-persisted
// frozen live captures): decodes WAV/AIFF/FLAC/OGG, trims leading silence, runs spectral imprint
// analysis, publishes lock-free into Engine's SampleExchange, and serializes compactly into ValueTree.
#pragma once

#include "rc/sample.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace rc {

class SampleStore {
  public:
    using PublishFn = std::function<void(const UserSample&)>;
    using ClearFn = std::function<void()>;

    SampleStore(PublishFn onPublish, ClearFn onClear);
    ~SampleStore();

    bool loadAudioFile(const juce::File& file);
    void browseLoadAsync(std::function<void(const juce::File&)> onChosen);
    void replace(UserSample sample);
    void clear();
    void republish() const;

    bool hasSample() const noexcept { return hasSample_.load(std::memory_order_acquire); }
    std::uint64_t version() const noexcept { return version_.load(std::memory_order_acquire); }
    std::string name() const;
    UserSample copySample() const;

    // Appends/decodes compact 16-bit stereo PCM child nodes on the processor ValueTree.
    void appendState(juce::ValueTree& session) const;
    static bool decodeState(juce::ValueTree& session, UserSample& sample);

    static void appendSampleNode(juce::ValueTree& session, const juce::Identifier& tag, const UserSample& sample);
    static bool decodeSampleNode(juce::ValueTree& session, const juce::Identifier& tag, UserSample& sample);

  private:
    PublishFn onPublish_;
    ClearFn onClear_;
    juce::AudioFormatManager formats_;
    mutable juce::CriticalSection lock_;
    UserSample sample_{};
    std::atomic<bool> hasSample_{false};
    std::atomic<std::uint64_t> version_{0};
    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace rc
