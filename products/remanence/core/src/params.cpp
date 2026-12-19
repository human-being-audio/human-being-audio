// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rm/params.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace rm {

std::optional<ParamId> findParam(std::string_view key) noexcept {
    for (const auto& s : kParams)
        if (s.key == key)
            return s.id;
    return std::nullopt;
}

std::string_view sectionName(Section section) noexcept {
    switch (section) {
    case Section::macros:
        return "Macros";
    case Section::tape:
        return "Tape";
    case Section::heads:
        return "Heads";
    case Section::dub:
        return "Dub Loop";
    case Section::tone:
        return "Tone";
    case Section::output:
        return "Output";
    case Section::motion:
        return "Motion";
    case Section::space:
        return "Space";
    }
    return "Output";
}

std::string formatValue(const ParamSpec& s, float value) {
    const float v = clampParam(s, value);
    if (s.kind != ParamKind::continuous) {
        const auto idx = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[idx]);
    }
    if (isModSpeed(s.id))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, s.min, s.max), valueStyle(s));
}

namespace {
std::string lowerTrimmed(std::string_view text) {
    std::string out;
    for (const char c : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}
} // namespace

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
        return clampParam(s, static_cast<float>(*speed));
    }
    const auto parsed = hba::core::parseValueText(text, valueStyle(s));
    if (!parsed || !std::isfinite(*parsed))
        return std::nullopt;
    return clampParam(s, static_cast<float>(*parsed));
}

} // namespace rm
