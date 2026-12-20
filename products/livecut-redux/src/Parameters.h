// SPDX-License-Identifier: GPL-3.0-or-later
// The host's parameters, made from Livecut Redux's one parameter table (lc/params.h): its keys as IDs, its names,
// ranges and text, the macros first and 64 automatable. The audio thread reads them back as lc::Params.
#pragma once

#include "hba/dsp/nonblocking.h"

#include <hba/host/parameters.h>
#include <lc/params.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace livecut {

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout(juce::AudioProcessor::WrapperType wrapper);

// The table's normalisation (real = min + span * norm^skew, 0 logarithmic), as the host's 0..1 reads it. A whole
// number reads back whole.
float toNormalised(const lc::ParamSpec& spec, float real) noexcept;
float fromNormalised(const lc::ParamSpec& spec, float normalised) noexcept;
// A value as the host holds it: to a millionth of its range's decade (fromNormalised settles there, so float's
// arithmetic on the way to 0..1 and back never moves a value). A preset's values, settled, are the values it plays.
float settled(const lc::ParamSpec& spec, float real) noexcept;
lc::Params settled(lc::Params params) noexcept;

// Reads every parameter's current value. It finds each parameter when constructed, so read() is lock- and
// allocation-free on the audio thread. Values come from saved sessions and hosts, so each is checked: a
// non-finite value reads as the parameter's default, any other is held to its range (a whole number rounded).
class ParameterReader {
  public:
    explicit ParameterReader(const juce::AudioProcessorValueTreeState& state);
    lc::Params read() const noexcept HBA_NONBLOCKING;

  private:
    std::array<hba::host::ParameterReadout, lc::kParamCount> read_{};
};

} // namespace livecut
