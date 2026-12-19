// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/params.h"

#include "ln/dsp_law.h"

#include <hba/core/param_math.h>
#include <hba/core/value_text.h>

#include <algorithm>

namespace ln {

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (kParams[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

float clampValue(const ParamSpec& spec, float real) {
    return hba::core::clampParam(real, spec.min, spec.max, spec.def, spec.kind == ParamKind::continuous);
}

float toNormalised(const ParamSpec& spec, float real) {
    return hba::core::toNormalisedLogSkew(real, spec.min, spec.max, spec.def, spec.skew,
                                          spec.kind == ParamKind::continuous);
}

float fromNormalised(const ParamSpec& spec, float normalised) {
    return hba::core::fromNormalisedLogSkew(normalised, spec.min, spec.max, spec.def, spec.skew,
                                            spec.kind == ParamKind::continuous);
}

namespace {
constexpr std::array<std::string_view, 1> kFreeze{"freeze"};

hba::core::ValueStyle valueStyle(const ParamSpec& s) {
    using Studio = hba::core::Unit;
    const bool sign = s.min < 0.0f;
    switch (s.unit) {
    case Unit::percent:
        return {Studio::percent, sign};
    case Unit::ms:
        return {Studio::ms, sign};
    case Unit::cents:
        return {Studio::cents, sign};
    case Unit::degrees:
        return {Studio::degrees, sign};
    case Unit::dB:
        return {Studio::dB, sign};
    case Unit::hz:
        return {Studio::hz, sign};
    case Unit::semitones:
        return {Studio::semitones, sign};
    case Unit::multiplier:
        return {Studio::ratio, sign};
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
    if (s.key == "grainLen") // a sync division ("1/16T") reads as the length it names
        for (std::size_t i = 0; i < law::kGrainSyncDivs.size(); ++i) {
            const std::string_view label = law::kGrainSyncDivs[i].label;
            if (hba::core::parseChoiceText(text, {&label, 1}))
                return law::grainSyncParamMs(static_cast<int>(i));
        }
    // A bipolar multiplier stops at zero: "freeze".
    if (s.unit == Unit::multiplier && s.min < 0.0f && hba::core::parseChoiceText(text, kFreeze))
        return 0.0f;
    const auto value =
        s.unit == Unit::speed ? hba::dsp::parseLaneSpeed(text) : hba::core::parseValueText(text, valueStyle(s));
    if (!value)
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

} // namespace ln
