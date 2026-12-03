// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/params.h"

#include <hba/host/parameters.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace vl {

// The host's parameters: the text a host shows and reads back is formatValue's and parseValueText's (an LFO's
// rate is always its free rate in Hz; its note value is its Length, its speed shows the step it plays).
juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout();

class ParameterValues {
  public:
    explicit ParameterValues(const juce::AudioProcessorValueTreeState& state);
    Params snapshot() const noexcept;

  private:
    hba::host::ParameterSnapshotter<Params, decltype(kParams)> snap_;
};

} // namespace vl
