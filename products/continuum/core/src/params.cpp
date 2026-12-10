// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/params.h"

#include <hba/core/param_math.h>
#include <hba/core/value_text.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace cn {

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
    case Unit::cycles:
    case Unit::none:
        break;
    }
    return {Studio::none, sign};
}

// Echo Div's count of divisions: whole counts read without decimals ("4 div").
std::string formatDivisions(float real) {
    const float whole = std::round(real);
    const bool isWhole = std::abs(real - whole) < 0.05f;
    char buffer[24];
    std::snprintf(buffer, sizeof buffer, isWhole ? "%.0f div" : "%.1f div",
                  static_cast<double>(isWhole ? whole : real));
    return buffer;
}

// "4 div", "4 cyc", "4 cycles", "4x" or "4": a count of divisions.
std::optional<double> parseDivisions(std::string_view text) {
    std::string t(text);
    std::ranges::transform(t, t.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t'))
        t.pop_back();
    for (const std::string_view unit : {"cycles", "cyc", "div"})
        if (t.ends_with(unit)) {
            t.resize(t.size() - unit.size());
            break;
        }
    return hba::core::parseValueText(t, {hba::core::Unit::ratio});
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
    if (s.unit == Unit::cycles)
        return formatDivisions(real);
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(real, s.min, s.max), valueStyle(s));
}

std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    if (s.kind != ParamKind::continuous) {
        const auto index = hba::core::parseChoiceText(text, s.choices, s.kind == ParamKind::toggle);
        return index ? std::optional<float>(static_cast<float>(*index)) : std::nullopt;
    }
    if (s.unit == Unit::cycles) {
        const auto divisions = parseDivisions(text);
        return divisions ? std::optional<float>(clampValue(s, static_cast<float>(*divisions))) : std::nullopt;
    }
    const auto value =
        s.unit == Unit::speed ? hba::dsp::parseLaneSpeed(text) : hba::core::parseValueText(text, valueStyle(s));
    if (!value)
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

} // namespace cn
