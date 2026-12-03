// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Parameters.h"

namespace cl {

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout() {
    return hba::host::makeParameterLayout(
        kParams,
        [](const ParamSpec& spec) {
            return juce::NormalisableRange<float>(
                spec.min, spec.max, [&spec](float, float, float norm) { return fromNormalised(spec, norm); },
                [&spec](float, float, float real) { return toNormalised(spec, real); });
        },
        [](const ParamSpec& spec, float real) { return formatValue(spec, real); },
        // What a host's typed entry reads, as the editor's fields read it ("62%", "-4 ms", "x1.5", "8 bars").
        [](const ParamSpec& spec, const std::string& text) { return parseValue(spec, text); });
}

ParameterValues::ParameterValues(juce::AudioProcessorValueTreeState& state) : snap_(state, kParams) {}

Params ParameterValues::snapshot() const noexcept { return snap_.snapshot(); }

} // namespace cl
