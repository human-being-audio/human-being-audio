// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cd/modulation.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace cd {

class Matrix {
  public:
    explicit Matrix(juce::AudioProcessorValueTreeState& state);

    ModRoutes routes() const { return mailbox_.get(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const;
    void setMacroNames(const MacroNames& names);

    void reloadFromState();
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    bool pull(ModRoutes& destination) noexcept { return mailbox_.pull(destination); }

  private:
    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<ModRoutes> mailbox_{defaultRoutes()};
    mutable juce::CriticalSection namesLock_;
    MacroNames names_ = defaultMacroNames();
    std::atomic<std::uint64_t> revision_{1};
};

} // namespace cd
