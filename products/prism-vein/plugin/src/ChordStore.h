// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The four chords as the session keeps them: in the APVTS state tree and in a mailbox the audio thread pulls from.
#pragma once

#include "pv/chords.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace pv {

class ChordStore {
  public:
    explicit ChordStore(juce::AudioProcessorValueTreeState& state);

    Chords get() const { return mailbox_.get(); }
    void set(const Chords& chords);
    void reloadFromState();
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }
    bool pull(Chords& destination) noexcept { return mailbox_.pull(destination); }

  private:
    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<Chords> mailbox_{defaultChords()};
    std::atomic<std::uint64_t> revision_{1};
};

} // namespace pv
