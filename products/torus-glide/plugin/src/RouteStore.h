// SPDX-License-Identifier: AGPL-3.0-or-later
// The modulation matrix's routes and the macros' names as the session keeps them: in the APVTS state tree (so the host
// saves them with the session) and, for the routes, in a mailbox the audio thread pulls from.
#pragma once

#include "tg/modulation.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace tg {

class RouteStore {
  public:
    explicit RouteStore(juce::AudioProcessorValueTreeState& state);

    ModRoutes routes() const { return mailbox_.get(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const;
    void setMacroNames(const MacroNames& names);
    void reloadFromState();
    // Changes with every edit (routes or names): what an editor watches to redraw.
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    bool pull(ModRoutes& destination) noexcept { return mailbox_.pull(destination); }

  private:
    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<ModRoutes> mailbox_{defaultRoutes()};
    mutable juce::CriticalSection namesLock_;
    MacroNames names_ = defaultMacroNames();
    std::atomic<std::uint64_t> revision_{1};
};

} // namespace tg
