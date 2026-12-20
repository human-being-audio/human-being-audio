// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ts/modulation.h"
#include "ts/params.h"

#include <hba/core/scala.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace ts {

namespace {

std::string lowerTrim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.remove_suffix(1);
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool isModSpeed(ParamId id) {
    return id == ParamId::mod1Speed || id == ParamId::mod2Speed || id == ParamId::mod3Speed || id == ParamId::mod4Speed;
}

} // namespace

std::string formatValue(const ParamSpec& spec, float real) {
    const float v = clampValue(spec, real);
    if (spec.kind == ParamKind::toggle)
        return v >= 0.5f ? "On" : "Off";
    if (spec.kind == ParamKind::choice && !spec.choices.empty()) {
        const auto idx = static_cast<std::size_t>(
            std::clamp<int>(static_cast<int>(std::lround(v)), 0, static_cast<int>(spec.choices.size()) - 1));
        return std::string(spec.choices[idx]);
    }
    if (isModSpeed(spec.id))
        return std::string(hba::dsp::laneSpeedLabel(hba::dsp::laneSpeedStep(v)));
    if (spec.id == ParamId::octave) {
        const int oct = static_cast<int>(std::lround(v));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%+d oct", oct);
        return oct == 0 ? "0 oct" : std::string(buf);
    }
    if (spec.id == ParamId::refPitch)
        return hba::core::formatRefPitch(v);
    const bool showSign = spec.min < 0.0f && spec.max > 0.0f;
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, spec.min, spec.max),
                                      {spec.unit, showSign, false});
}

std::optional<float> parseValue(const ParamSpec& spec, std::string_view text) {
    const std::string clean = lowerTrim(text);
    if (clean.empty())
        return std::nullopt;
    if (spec.kind == ParamKind::toggle) {
        if (clean == "on" || clean == "1" || clean == "true" || clean == "yes")
            return 1.0f;
        if (clean == "off" || clean == "0" || clean == "false" || clean == "no")
            return 0.0f;
        return std::nullopt;
    }
    if (spec.kind == ParamKind::choice) {
        for (std::size_t i = 0; i < spec.choices.size(); ++i) {
            if (lowerTrim(spec.choices[i]) == clean)
                return static_cast<float>(i);
        }
        return std::nullopt;
    }
    if (isModSpeed(spec.id)) {
        if (const auto spd = hba::dsp::parseLaneSpeed(text))
            return clampValue(spec, static_cast<float>(*spd));
        return std::nullopt;
    }
    if (spec.id == ParamId::octave) {
        char* end = nullptr;
        const long oct = std::strtol(clean.c_str(), &end, 10);
        if (end && end != clean.c_str())
            return clampValue(spec, static_cast<float>(oct));
        return std::nullopt;
    }
    const bool showSign = spec.min < 0.0f && spec.max > 0.0f;
    auto parsed = hba::core::parseValueText(text, {spec.unit, showSign, false});
    if (!parsed)
        return std::nullopt;
    return clampValue(spec, static_cast<float>(*parsed));
}

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParamCount; ++i) {
        if (kParams[i].key == key)
            return kParams[i].id;
    }
    return std::nullopt;
}

std::optional<ModSource> findModSource(std::string_view name) {
    const std::string target = lowerTrim(name);
    for (int i = 0; i < kModSourceCount; ++i) {
        const auto s = static_cast<ModSource>(i);
        const auto& info = modSourceInfo(s);
        if (lowerTrim(info.name) == target || (!info.tag.empty() && lowerTrim(info.tag) == target))
            return s;
    }
    return std::nullopt;
}

std::optional<ModDest> findModDest(std::string_view key) {
    const auto id = findParam(key);
    if (!id)
        return std::nullopt;
    return Matrix::destFor(*id);
}

} // namespace ts
