// SPDX-License-Identifier: AGPL-3.0-or-later
#include "sb/params.h"

#include <hba/core/note_name.h>
#include <hba/core/param_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace sb {

const std::array<ParamSpec, kParamCount>& paramSpecs() { return kParams; }

const ParamSpec& specOf(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

const ParamSpec* findParam(std::string_view key) {
    for (const auto& s : kParams)
        if (s.key == key)
            return &s;
    return nullptr;
}

float clampValue(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING {
    if (spec.kind == ParamKind::toggle && std::isfinite(real))
        return real >= 0.5f ? 1.0f : 0.0f;
    return hba::core::clampParam(real, spec.min, spec.max, spec.def, spec.kind == ParamKind::continuous);
}

float toNormalised(const ParamSpec& spec, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, spec.min, spec.max, spec.def, spec.skew,
                                          spec.kind == ParamKind::continuous);
}

float fromNormalised(const ParamSpec& spec, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, spec.min, spec.max, spec.def, spec.skew,
                                            spec.kind == ParamKind::continuous);
}

std::string hzToNoteTag(float hz) { return hba::core::hzToNoteName(hz, false); }

std::string formatValue(const ParamSpec& spec, float real) {
    const float c = clampValue(spec, real);
    if (spec.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(c)), 0, static_cast<int>(spec.choices.size()) - 1));
        return std::string(spec.choices[index]);
    }
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(c, spec.min, spec.max), spec.style());
}

namespace {
std::string lowerTrimmed(std::string_view text) {
    std::string out;
    for (const char ch : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}
} // namespace

std::optional<float> parseValueText(const ParamSpec& spec, std::string_view text) {
    if (spec.kind != ParamKind::continuous) {
        const std::string t = lowerTrimmed(text);
        for (std::size_t i = 0; i < spec.choices.size(); ++i)
            if (lowerTrimmed(spec.choices[i]) == t)
                return static_cast<float>(i);
        if (spec.kind == ParamKind::toggle) {
            if (t == "1" || t == "true" || t == "yes")
                return 1.0f;
            if (t == "0" || t == "false" || t == "no")
                return 0.0f;
        }
        return std::nullopt;
    }
    const auto value = hba::core::parseValueText(text, spec.style());
    if (!value)
        return std::nullopt;
    return clampValue(spec, static_cast<float>(*value));
}

} // namespace sb
