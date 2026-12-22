// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "bn/lut_adaa.h"
#include "bn/modulation.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace bn {

class Matrix {
  public:
    explicit Matrix(juce::AudioProcessorValueTreeState& state);

    ModRoutes routes() const { return mailbox_.get(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const;
    void setMacroNames(const MacroNames& names);

    MapCurve lutCurve() const { return lutMailbox_.get(); }
    void setLutCurve(const MapCurve& curve);
    std::uint64_t lutRevision() const noexcept { return lutRevision_.load(std::memory_order_acquire); }

    void reloadFromState();
    // Moves after each write of the routes or the macros' names.
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    bool pull(ModRoutes& destination) noexcept { return mailbox_.pull(destination); }
    bool pullLut(MapCurve& destination) noexcept { return lutMailbox_.pull(destination); }

  private:
    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<ModRoutes> mailbox_{defaultRoutes()};
    hba::host::StateMailbox<MapCurve> lutMailbox_{defaultLutCurve()};
    mutable juce::CriticalSection namesLock_;
    MacroNames names_ = defaultMacroNames();
    std::atomic<std::uint64_t> revision_{1};
    std::atomic<std::uint64_t> lutRevision_{1};
};

} // namespace bn
