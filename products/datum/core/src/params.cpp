// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/params.h"

#include <hba/core/note_name.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace dt {

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i)
        if (kParamSpecs[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

std::string noteNameForHz(float hz) {
    if (!(hz > 10.0f) || !std::isfinite(hz))
        return "--";
    const int midi = std::clamp(static_cast<int>(std::lround(hba::dsp::hzToMidi(static_cast<double>(hz)))), 0, 127);
    return hba::core::midiNoteName(midi, false);
}

std::string formatValue(const ParamSpec& s, float real) {
    const float v = clampValue(s, real);
    if (s.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[index]);
    }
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
    const auto value = hba::core::parseValueText(text, valueStyle(s));
    if (!value || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

} // namespace dt
