// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cd/params.h"

#include <hba/core/param_math.h>
#include <hba/core/value_text.h>

#include <algorithm>

namespace cd {

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (kParams[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

float clampValue(const ParamSpec& s, float real) {
    return hba::core::clampParam(real, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

float toNormalised(const ParamSpec& s, float real) {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

float fromNormalised(const ParamSpec& s, float normalised) {
    return hba::core::fromNormalisedLogSkew(normalised, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

namespace {
hba::core::ValueStyle valueStyle(const ParamSpec& s) {
    using Studio = hba::core::Unit;
    const bool sign = s.min < 0.0f;
    switch (s.unit) {
    case Unit::percent:
        return {Studio::percent, sign};
    case Unit::ms:
        return {Studio::ms, sign};
    case Unit::degrees:
        return {Studio::degrees, sign};
    case Unit::dB:
        return {Studio::dB, sign};
    case Unit::hz:
        return {Studio::hz, sign};
    case Unit::semitones:
        return {Studio::semitones, sign};
    case Unit::speed:
    case Unit::none:
        break;
    }
    return {Studio::none, sign};
}
} // namespace

std::string formatValue(const ParamSpec& s, float real) {
    real = clampValue(s, real);
    if (s.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(real + 0.5f);
        return std::string(s.choices[std::min(index, s.choices.size() - 1)]);
    }
    if (s.unit == Unit::speed)
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(real)));
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(real, s.min, s.max), valueStyle(s));
}

std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    if (s.kind != ParamKind::continuous) {
        const auto index = hba::core::parseChoiceText(text, s.choices, s.kind == ParamKind::toggle);
        return index ? std::optional<float>(static_cast<float>(*index)) : std::nullopt;
    }
    const auto value =
        s.unit == Unit::speed ? hba::dsp::parseLaneSpeed(text) : hba::core::parseValueText(text, valueStyle(s));
    if (!value)
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

} // namespace cd
