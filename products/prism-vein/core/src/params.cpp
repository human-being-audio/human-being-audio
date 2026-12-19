// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/params.h"

#include "pv/resonator.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace pv {

namespace {

bool perOctave(ParamId id) noexcept { return id == ParamId::tilt || id == ParamId::carrierTilt; }

std::string lowerTrimmed(std::string_view text) { return hba::core::value_text_detail::lowerTrimmed(text); }

// "A", "e", "E-I 40%", "e-i 40": a vowel, or a blend of two neighbours.
std::optional<float> parseVowel(std::string_view text) {
    static constexpr std::string_view kNames = "aeiou";
    const std::string t = lowerTrimmed(text);
    if (t.empty())
        return std::nullopt;
    const auto at = [&](char c) -> int {
        const auto p = kNames.find(c);
        return p == std::string_view::npos ? -1 : static_cast<int>(p);
    };
    if (t.size() == 1 && at(t[0]) >= 0)
        return static_cast<float>(at(t[0]));
    if (t.size() >= 3 && at(t[0]) >= 0 && t[1] == '-' && at(t[2]) == at(t[0]) + 1) {
        const char* start = t.c_str() + 3;
        char* end = nullptr;
        const double pct = std::strtod(start, &end);
        if (end == start)
            return static_cast<float>(at(t[0])) + 0.5f;
        return std::clamp(static_cast<float>(at(t[0])) + static_cast<float>(pct) * 0.01f, 0.0f, 4.0f);
    }
    return std::nullopt;
}

} // namespace

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i)
        if (kParamSpecs[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

std::string formatValue(const ParamSpec& s, float real) {
    const float v = clampValue(s, real);
    if (s.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[index]);
    }
    if (isModSpeed(s.id))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    if (s.id == ParamId::vowel)
        return vowelName(static_cast<double>(v));
    if (s.id == ParamId::bands)
        return std::to_string(static_cast<int>(std::lround(v)));
    if (s.id == ParamId::partials) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(v));
        return buf;
    }
    if (perOctave(s.id))
        return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, s.min, s.max), valueStyle(s)) + "/oct";
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, s.min, s.max), valueStyle(s));
}

std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    if (s.kind != ParamKind::continuous) {
        const std::string t = lowerTrimmed(text);
        if (t.empty())
            return std::nullopt;
        for (std::size_t i = 0; i < s.choices.size(); ++i)
            if (lowerTrimmed(s.choices[i]) == t)
                return static_cast<float>(i);
        if (s.kind == ParamKind::toggle) {
            if (t == "1" || t == "true" || t == "yes")
                return 1.0f;
            if (t == "0" || t == "false" || t == "no")
                return 0.0f;
        }
        return std::nullopt;
    }
    if (isModSpeed(s.id)) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampValue(s, static_cast<float>(*speed));
    }
    if (s.id == ParamId::vowel)
        if (const auto v = parseVowel(text))
            return clampValue(s, *v);
    std::string t(text);
    if (perOctave(s.id)) {
        const std::string lower = lowerTrimmed(text);
        if (const auto at = lower.find("/oct"); at != std::string::npos)
            t = lower.substr(0, at);
    }
    const auto value = hba::core::parseValueText(t, valueStyle(s));
    if (!value || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

} // namespace pv
