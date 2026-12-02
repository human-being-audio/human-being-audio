// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Parameters.h"

#include <algorithm>

namespace tg {

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout() {
    // The table's own normalisation (real = min + span * norm^skew, 0 logarithmic), its text and its typed values
    // ("2.4k", "-3 dB", "F#3" for the filter and bell) reach the host as they reach the editor.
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

} // namespace tg
