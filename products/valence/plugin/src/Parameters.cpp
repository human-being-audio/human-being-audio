// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Parameters.h"

#include <algorithm>
#include <cmath>

namespace vl {

void HostText::bind(const juce::AudioProcessorValueTreeState& state) {
    lfoShapes_[0].store(state.getRawParameterValue(hba::host::toJuce(spec(ParamId::lfo1Shape).key)),
                        std::memory_order_release);
    lfoShapes_[1].store(state.getRawParameterValue(hba::host::toJuce(spec(ParamId::lfo2Shape).key)),
                        std::memory_order_release);
}

std::string HostText::format(const ParamSpec& s, float real) const {
    if (s.id == ParamId::lfo1Rate || s.id == ParamId::lfo2Rate) {
        const auto lane = static_cast<std::size_t>(s.id == ParamId::lfo1Rate ? 0 : 1);
        if (const auto* shape = lfoShapes_[lane].load(std::memory_order_acquire)) {
            const int shapeIdx = static_cast<int>(std::lround(shape->load(std::memory_order_relaxed)));
            return formatLfoRate(real, isLfoSynced(shapeIdx));
        }
    }
    return formatValue(s, real);
}

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout(std::shared_ptr<const HostText> text) {
    return hba::host::makeParameterLayout(
        kParams,
        [](const ParamSpec& s) {
            return juce::NormalisableRange<float>(
                s.min, s.max, [s](float, float, float norm) { return fromNormalised(s, std::clamp(norm, 0.0f, 1.0f)); },
                [s](float, float, float val) { return toNormalised(s, val); });
        },
        [text](const ParamSpec& s, float v) { return text != nullptr ? text->format(s, v) : formatValue(s, v); },
        [](const ParamSpec& s, const std::string& value) { return parseValueText(s, value); });
}

ParameterValues::ParameterValues(const juce::AudioProcessorValueTreeState& state) : snap_(state, kParams) {}

Params ParameterValues::snapshot() const noexcept { return snap_.snapshot(); }

} // namespace vl
