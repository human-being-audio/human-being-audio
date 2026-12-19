// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lock-free StateMailbox + ValueTree persistence for Varactor's 32-step polymetric sequence.
#pragma once

#include "vr/preset.h"
#include "vr/sequencer.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace vr {

class SeqStore {
  public:
    explicit SeqStore(juce::AudioProcessorValueTreeState& state) : state_(state), mailbox_(defaultSeqPattern()) {}

    SeqPattern get() const { return mailbox_.get(); }
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    void setLive(const SeqPattern& seq) {
        mailbox_.set(seq);
        revision_.fetch_add(1, std::memory_order_acq_rel);
    }

    void commit() { state_.state.setProperty(kPropKey, juce::String(serialiseSequence(mailbox_.get())), nullptr); }

    void set(const SeqPattern& seq) {
        setLive(seq);
        commit();
    }

    void reloadFromState() {
        SeqPattern loaded = defaultSeqPattern();
        if (state_.state.hasProperty(kPropKey)) {
            const auto text = state_.state.getProperty(kPropKey).toString().toStdString();
            if (!text.empty())
                loaded = parseSequence(text);
        }
        mailbox_.set(loaded);
        revision_.fetch_add(1, std::memory_order_acq_rel);
    }

    bool pull(SeqPattern& dest) noexcept { return mailbox_.pull(dest); }

  private:
    static constexpr const char* kPropKey = "VaractorSequence";

    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<SeqPattern> mailbox_;
    std::atomic<std::uint64_t> revision_{1};
};

} // namespace vr
