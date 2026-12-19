// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The modulation matrix and the macros' names. Not host parameters: like the drawn curves they live in the
// session state, are edited on the message thread, and the routes reach the audio thread through a mailbox.
#pragma once

#include "sb/modulation.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace sb {

class Matrix {
  public:
    explicit Matrix(juce::AudioProcessorValueTreeState& state);

    // Message thread.
    ModRoutes routes() const { return mailbox_.get(); }
    void setRoutes(const ModRoutes& routes);
    MacroNames macroNames() const;
    void setMacroNames(const MacroNames& names);
    // Re-reads both after the host restores a session. A session without them has the default patch's routes
    // (Velocity -> Force) and the placeholder names.
    void reloadFromState();

    // Audio thread: true when the routes changed since the last pull.
    bool pull(ModRoutes& destination) noexcept { return mailbox_.pull(destination); }

  private:
    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<ModRoutes> mailbox_{defaultRoutes()};
};

} // namespace sb
