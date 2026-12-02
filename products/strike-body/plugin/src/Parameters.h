// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "sb/params.h"

#include <hba/host/parameters.h>

namespace sb {

using hba::host::toJuce;

// One JUCE parameter per entry of the table: the kit's skew (logarithmic where it is 0), the table's text
// both ways (a host's typed "2.4k" reads as 2400 Hz), the setup choices not automatable.
juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout();

class ParameterValues {
  public:
    explicit ParameterValues(const juce::AudioProcessorValueTreeState& state);
    Params snapshot() const noexcept;

  private:
    hba::host::ParameterSnapshotter<Params, std::array<ParamSpec, kParamCount>> snap_;
};

} // namespace sb
