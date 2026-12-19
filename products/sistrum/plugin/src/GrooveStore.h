// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lock-free StateMailbox + ValueTree persistence for Sistrum's 4-lane polymetric Micro-Groove pattern.
#pragma once

#include "ss/groove.h"
#include "ss/preset.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace ss {

class GrooveStore {
  public:
    explicit GrooveStore(juce::AudioProcessorValueTreeState& state) : state_(state), mailbox_(makeUkgGroovePattern()) {}

    GroovePattern get() const { return mailbox_.get(); }
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    void setLive(const GroovePattern& pat) {
        mailbox_.set(pat);
        revision_.fetch_add(1, std::memory_order_acq_rel);
    }

    void commit() { state_.state.setProperty(kPropKey, juce::String(serialiseGroove(mailbox_.get())), nullptr); }

    void set(const GroovePattern& pat) {
        setLive(pat);
        commit();
    }

    void reloadFromState() {
        GroovePattern loaded = makeUkgGroovePattern();
        if (state_.state.hasProperty(kPropKey)) {
            const auto text = state_.state.getProperty(kPropKey).toString().toStdString();
            if (!text.empty())
                loaded = parseGroove(text);
        }
        mailbox_.set(loaded);
        revision_.fetch_add(1, std::memory_order_acq_rel);
    }

    bool pull(GroovePattern& dest) noexcept { return mailbox_.pull(dest); }

  private:
    static constexpr const char* kPropKey = "SistrumGroove";

    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<GroovePattern> mailbox_;
    std::atomic<std::uint64_t> revision_{1};
};

} // namespace ss
