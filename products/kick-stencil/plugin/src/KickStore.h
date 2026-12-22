// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The kick's drawn pitch and amp envelopes and its kit pattern, kept in the APVTS tree as "KickStencilStateJson"
// and bridged to the audio thread via StateMailbox.
#pragma once

#include "dt/patch.h"
#include "dt/preset.h"

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace dt {

struct KickState {
    hba::dsp::EnvelopeCurve pitchCurve = hba::dsp::defaultKickPitchCurve();
    hba::dsp::EnvelopeCurve ampCurve = hba::dsp::defaultKickAmpCurve();
    ComposePattern pattern = defaultComposePattern();

    bool operator==(const KickState&) const = default;
};

class KickStore {
  public:
    explicit KickStore(juce::AudioProcessorValueTreeState& state) : state_(state) { writeToTree(mailbox_.get()); }

    KickState get() const { return mailbox_.get(); }
    hba::dsp::EnvelopeCurve pitchCurve() const { return mailbox_.get().pitchCurve; }
    hba::dsp::EnvelopeCurve ampCurve() const { return mailbox_.get().ampCurve; }
    ComposePattern pattern() const { return mailbox_.get().pattern; }

    void setPitchCurve(hba::dsp::EnvelopeCurve curve) {
        hba::dsp::sanitizeEnvelope(curve);
        auto cur = mailbox_.get();
        cur.pitchCurve = curve;
        setSanitized(cur);
    }

    void setAmpCurve(hba::dsp::EnvelopeCurve curve) {
        hba::dsp::sanitizeEnvelope(curve);
        auto cur = mailbox_.get();
        cur.ampCurve = curve;
        setSanitized(cur);
    }

    void setPattern(ComposePattern pattern) {
        sanitizePattern(pattern);
        auto cur = mailbox_.get();
        cur.pattern = pattern;
        setSanitized(cur);
    }

    void set(KickState kick) {
        hba::dsp::sanitizeEnvelope(kick.pitchCurve);
        hba::dsp::sanitizeEnvelope(kick.ampCurve);
        sanitizePattern(kick.pattern);
        setSanitized(kick);
    }

    void reloadFromState() {
        KickState next;
        if (state_.state.hasProperty(prop())) {
            const auto text = state_.state.getProperty(prop()).toString().toStdString();
            if (const auto parsed = parseEnvelopesAndPattern(text))
                next = {parsed->pitchCurve, parsed->ampCurve, parsed->pattern};
        }
        mailbox_.set(next);
    }

    bool pull(KickState& destination) noexcept { return mailbox_.pull(destination); }

  private:
    static const juce::Identifier& prop() {
        static const juce::Identifier id{"KickStencilStateJson"};
        return id;
    }

    void setSanitized(const KickState& kick) {
        mailbox_.set(kick);
        writeToTree(kick);
    }

    void writeToTree(const KickState& kick) {
        Patch patch;
        patch.pitchCurve = kick.pitchCurve;
        patch.ampCurve = kick.ampCurve;
        patch.pattern = kick.pattern;
        state_.state.setProperty(prop(), juce::String(serializeEnvelopesAndPattern(patch)), nullptr);
    }

    juce::AudioProcessorValueTreeState& state_;
    hba::host::StateMailbox<KickState> mailbox_{KickState{}};
};

} // namespace dt
