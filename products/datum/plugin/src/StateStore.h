// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "dt/patch.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace dt {

// What the audio thread plays besides the parameters: the curves, the kit and pattern, the routes and the
// modulators' curves (a dt::Patch).
using AudioStateBundle = Patch;

// The session's non-parameter state, kept in the parameter tree as JSON properties so the host saves it with
// the parameters: the patch (the kick's curves and the pattern in "DatumStateJson", the routes, every slot in
// place, in "DatumRoutesJson", the modulators' curves in "DatumModCurvesJson"), each part once, and the macros'
// names ("DatumMacroNamesJson"). Message thread, except pull().
class StateStore {
  public:
    explicit StateStore(juce::AudioProcessorValueTreeState& state);

    AudioStateBundle all() const { return mailbox_.get(); }
    hba::dsp::EnvelopeCurve pitchCurve() const { return mailbox_.get().pitchCurve; }
    hba::dsp::EnvelopeCurve ampCurve() const { return mailbox_.get().ampCurve; }
    ComposePattern pattern() const { return mailbox_.get().pattern; }
    ModRoutes routes() const { return mailbox_.get().routes; }
    ModCurves modCurves() const { return mailbox_.get().curves; }
    MacroNames macroNames() const { return macroNames_; }

    void setPitchCurve(hba::dsp::EnvelopeCurve c);
    void setAmpCurve(hba::dsp::EnvelopeCurve c);
    void setPattern(ComposePattern p);
    void setRoutes(const ModRoutes& routes);
    void setModCurves(const ModCurves& curves);
    void setAll(AudioStateBundle bundle);
    void setMacroNames(const MacroNames& names);

    // Reads everything back from the tree (after a session load). A Datum 1.x session has no routes: it
    // plays the routes migrateLegacySession() wrote, or the defaults.
    void reloadFromState();

    // Audio thread non-blocking pull.
    bool pull(AudioStateBundle& dst) noexcept { return mailbox_.pull(dst); }

    // Before a session's tree replaces the parameters: a Datum 1.x session (no routes) has its parameters
    // carried to 2.0's meaning (Vel Punch as the Velocity route on Force, the full-velocity tones, the decays
    // as times to -60 dB) and its routes written. Returns whether it was one.
    static bool migrateLegacySession(juce::ValueTree& session);

  private:
    void writeToTree(const AudioStateBundle& bundle);

    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<AudioStateBundle> mailbox_{AudioStateBundle{}};
    MacroNames macroNames_ = defaultMacroNames();
};

} // namespace dt
