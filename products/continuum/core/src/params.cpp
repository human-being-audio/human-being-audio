// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cn/params.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace cn {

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
    case Section::glide:
        return "Glide";
    case Section::target:
        return "Target";
    case Section::stack:
        return "Stack";
    case Section::echo:
        return "Echo";
    case Section::output:
        return "Output";
    case Section::motion:
        return "Motion";
    }
    return "Output";
}

namespace {
// A Custom Notes set as the intervals of its notes from the root.
constexpr std::array<std::string_view, 12> kIntervals{"1", "b2", "2", "b3", "3", "4", "#4", "5", "b6", "6", "b7", "7"};

std::string intervalsText(float value) {
    const unsigned set = (static_cast<unsigned>(std::lround(value)) & 0x0fffu) | 1u;
    std::string out;
    for (std::size_t i = 0; i < kIntervals.size(); ++i)
        if ((set >> i) & 1u)
            out += (out.empty() ? "" : " ") + std::string(kIntervals[i]);
    return out;
}

std::optional<float> parseIntervals(std::string_view text) {
    unsigned set = 1u;
    std::size_t at = 0;
    bool any = false;
    while (at < text.size()) {
        const std::size_t end = text.find_first_of(" ,", at);
        const std::string_view word = text.substr(at, end == std::string_view::npos ? text.size() - at : end - at);
        at = end == std::string_view::npos ? text.size() : end + 1;
        if (word.empty())
            continue;
        const auto it = std::find(kIntervals.begin(), kIntervals.end(), word);
        if (it == kIntervals.end())
            return std::nullopt;
        set |= 1u << static_cast<unsigned>(it - kIntervals.begin());
        any = true;
    }
    return any ? std::optional<float>(static_cast<float>(set)) : std::nullopt;
}
} // namespace

std::string formatValue(const ParamSpec& s, float value) {
    const float v = clampParam(s, value);
    if (s.id == ParamId::customNotes)
        return intervalsText(v);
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
    if (s.id == ParamId::customNotes)
        if (const auto set = parseIntervals(text))
            return set;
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

} // namespace cn
