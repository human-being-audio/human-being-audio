// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// APVTS-backed 12-slot Time & Gate bank bridged lock-free to the audio thread via StateMailbox.
#pragma once

#include "tl/preset.h"
#include "tl/timeslip_math.h"

#include <hba/host/parameters.h>
#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstdint>

namespace tl {

class SlotStore {
  public:
    explicit SlotStore(juce::AudioProcessorValueTreeState& state) : state_(state), mailbox_(defaultSlotBank()) {
        writeToTree(defaultSlotBank());
    }

    SlotBank all() const { return mailbox_.get(); }
    std::uint64_t revision() const noexcept { return mailbox_.revision(); }

    SlotData get(int index) const {
        const int i = std::clamp(index, 0, kSlotCount - 1);
        return mailbox_.read([i](const SlotBank& bank) { return bank[static_cast<std::size_t>(i)]; });
    }

    void set(int index, const SlotData& data) {
        const int i = std::clamp(index, 0, kSlotCount - 1);
        mailbox_.modify([i, &data](SlotBank& bank) { bank[static_cast<std::size_t>(i)] = data; });
        writeToTree(mailbox_.get());
    }

    void setAll(const SlotBank& bank) {
        mailbox_.set(bank);
        writeToTree(bank);
    }

    void reloadFromState() {
        SlotBank loaded = defaultSlotBank();
        if (state_.state.hasProperty(kProperty)) {
            const auto text = state_.state.getProperty(kProperty).toString();
            if (text.isNotEmpty())
                loaded = parseSlotBank(text.toStdString());
        }
        mailbox_.set(loaded);
    }

    bool pull(SlotBank& dest) noexcept { return mailbox_.pull(dest); }

  private:
    static inline const juce::Identifier kProperty{"TimeslipSlots"};

    void writeToTree(const SlotBank& bank) {
        state_.state.setProperty(kProperty, hba::host::toJuce(serialiseSlotBank(bank)), nullptr);
    }

    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<SlotBank> mailbox_;
};

} // namespace tl
