// SPDX-License-Identifier: AGPL-3.0-or-later
#include "tg/params.h"

#include <cctype>
#include <cmath>

namespace tg {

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
    return hba::core::formatValueText(static_cast<double>(v), valueStyle(s));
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
        return clampValue(s, static_cast<float>(*speed));
    }
    const auto value = hba::core::parseValueText(text, valueStyle(s));
    if (!value || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

PadCaptions padCaptions(PadProgram program) noexcept HBA_NONBLOCKING {
    switch (program) {
    case PadProgram::spiral:
        return {"Spiral", "Velocity", "Bell & Air"};
    case PadProgram::mobius:
        return {"M\xc3\xb6"
                "bius",
                "Torus Flow", "Gravity & Halo"};
    case PadProgram::copedent:
        return {"Copedent", "Chord Morph", "Stagger & Air"};
    case PadProgram::abyss:
        return {"Abyss", "Sub Dive", "Drive & Bite"};
    case PadProgram::risset:
        return {"Risset", "Pulse Gate", "Filter Focus"};
    case PadProgram::voidSpace:
        return {"Void", "Manifold Halo", "Detune & Width"};
    }
    return {"Spiral", "Velocity", "Bell & Air"};
}

} // namespace tg
