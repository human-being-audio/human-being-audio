// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Parameters.h"

#include <algorithm>

namespace lg {

const std::array<ParamSpec, kHostParamCount>& hostParams() {
    static const auto specs = [] {
        std::array<ParamSpec, kHostParamCount> out{};
        const auto table = paramTable();
        std::copy_n(table.begin(), kHostParamCount, out.begin());
        return out;
    }();
    return specs;
}

namespace {
// The shared layout helper hands each lambda its own copy of the spec, so the parameter is found by its key.
ParamId idOf(const ParamSpec& s) { return paramFromKey(s.key).value_or(ParamId::macro1); }
} // namespace

// The host shows and reads what the editor does ("35%", "Phrase").
juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout() {
    return hba::host::makeParameterLayout(
        hostParams(), [](const ParamSpec& spec) { return juce::NormalisableRange<float>(spec.min, spec.max); },
        [](const ParamSpec& spec, float real) { return formatValue(idOf(spec), real); },
        [](const ParamSpec& spec, const juce::String& text) { return parseValueText(idOf(spec), text.toStdString()); });
}

} // namespace lg
