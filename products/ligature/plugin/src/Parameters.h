// SPDX-License-Identifier: AGPL-3.0-or-later
// Host parameters: the first entries of Ligature's one parameter table (lg/params.h): the eight macros (the first
// bank Push and Live show), then the performance settings and the automatable Scene launcher. The song itself, and
// every value it plays with, lives in the state.
#pragma once

#include "lg/params.h"

#include <hba/host/parameters.h>

#include <array>

namespace lg {

// The table's host part, as an array the shared JUCE helpers walk.
const std::array<ParamSpec, kHostParamCount>& hostParams();

struct ParamValues {
    std::array<float, kHostParamCount> values{};
    float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }
    int choice(ParamId id) const noexcept { return static_cast<int>(values[static_cast<std::size_t>(id)] + 0.5f); }
    bool on(ParamId id) const noexcept { return values[static_cast<std::size_t>(id)] >= 0.5f; }
};

inline juce::String toJuce(std::string_view utf8) { return hba::host::toJuce(utf8); }
juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout();

class ParameterValues {
  public:
    explicit ParameterValues(juce::AudioProcessorValueTreeState& state) : snap_(state, hostParams()) {}
    ParamValues snapshot() const noexcept { return snap_.snapshot(); }

  private:
    hba::host::ParameterSnapshotter<ParamValues, std::array<ParamSpec, kHostParamCount>> snap_;
};

} // namespace lg
