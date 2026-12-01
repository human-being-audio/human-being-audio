// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/params.h"

#include <hba/host/parameters.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>

namespace vl {

// What the host shows for a parameter. A tempo-synced LFO's rate shows the note value it plays ("1/8"), so
// the text reads the LFO's shape: bind() hands it the state once the state exists (until then, and for every
// other parameter, it is formatValue).
class HostText {
  public:
    void bind(const juce::AudioProcessorValueTreeState& state);
    std::string format(const ParamSpec& spec, float real) const;

  private:
    std::array<std::atomic<const std::atomic<float>*>, 2> lfoShapes_{};
};

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout(std::shared_ptr<const HostText> text);

class ParameterValues {
  public:
    explicit ParameterValues(const juce::AudioProcessorValueTreeState& state);
    Params snapshot() const noexcept;

  private:
    hba::host::ParameterSnapshotter<Params, decltype(kParams)> snap_;
};

} // namespace vl
