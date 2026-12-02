// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Parameters.h"

#include <algorithm>

namespace dt {

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout() {
    return hba::host::makeParameterLayout(
        kParamSpecs,
        [](const ParamSpec& s) {
            return juce::NormalisableRange<float>(
                s.min, s.max, [s](float, float, float norm) { return fromNormalised(s, std::clamp(norm, 0.0f, 1.0f)); },
                [s](float, float, float val) { return toNormalised(s, val); });
        },
        [](const ParamSpec& s, float v) { return formatValue(s, v); },
        [](const ParamSpec& s, std::string_view text) { return parseValueText(s, text); });
}

ParameterValues::ParameterValues(const juce::AudioProcessorValueTreeState& state) : snap_(state, kParamSpecs) {}

Params ParameterValues::snapshot() const noexcept { return snap_.snapshot(); }

} // namespace dt
