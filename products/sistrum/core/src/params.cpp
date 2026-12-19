// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ss/modulation.h"
#include "ss/params.h"

#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>

namespace ss {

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

std::string normalizeChoiceAscii(std::string_view s) {
    std::string low = lowerTrim(s);
    auto replaceAll = [](std::string& str, std::string_view from, std::string_view to) {
        std::size_t pos = 0;
        while ((pos = str.find(from, pos)) != std::string::npos) {
            str.replace(pos, from.size(), to);
            pos += to.size();
        }
    };
    replaceAll(low, "\xc3\x97", "x");
    replaceAll(low, "\xc3\xb7", "/");
    replaceAll(low, "\xc2\xb1", "");
    replaceAll(low, "+/-", "");
    replaceAll(low, "+-", "");
    return lowerTrim(low);
}

std::string stripStSuffix(std::string s) {
    if (s.size() >= 2 && s.substr(s.size() - 2) == "st") {
        s.resize(s.size() - 2);
        return lowerTrim(s);
    }
    return s;
}

bool isSpeedParam(ParamId id) noexcept {
    return id == ParamId::mod1Speed || id == ParamId::mod2Speed || id == ParamId::mod3Speed || id == ParamId::mod4Speed;
}

bool isStepCountParam(ParamId id) noexcept {
    return id == ParamId::grooveHatLen || id == ParamId::grooveShkLen || id == ParamId::grooveCymLen ||
           id == ParamId::grooveMetLen;
}

} // namespace

std::string formatValue(const ParamSpec& s, float real) {
    const float v = clampValue(s, real);
    if (s.kind == ParamKind::toggle)
        return v >= 0.5f ? "On" : "Off";
    if (s.kind == ParamKind::choice && !s.choices.empty()) {
        const auto idx = static_cast<std::size_t>(
            std::clamp<int>(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[idx]);
    }
    if (isSpeedParam(s.id))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    if (isStepCountParam(s.id)) {
        const int n = static_cast<int>(std::lround(v));
        return std::to_string(n) + (n == 1 ? " step" : " steps");
    }
    const bool signedVal = s.min < 0.0f && s.max > 0.0f;
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, s.min, s.max), {s.unit, signedVal, false});
}

std::optional<float> parseValue(const ParamSpec& s, std::string_view text) {
    const std::string clean = lowerTrim(text);
    if (clean.empty())
        return std::nullopt;
    if (s.kind == ParamKind::toggle) {
        if (clean == "on" || clean == "1" || clean == "true" || clean == "yes")
            return 1.0f;
        if (clean == "off" || clean == "0" || clean == "false" || clean == "no")
            return 0.0f;
        return std::nullopt;
    }
    if (s.kind == ParamKind::choice) {
        for (std::size_t i = 0; i < s.choices.size(); ++i) {
            if (lowerTrim(s.choices[i]) == clean)
                return static_cast<float>(i);
        }
        const std::string ascii = normalizeChoiceAscii(clean);
        std::string altAscii;
        if (ascii.size() >= 2 && ascii.back() == 'x')
            altAscii = "x" + ascii.substr(0, ascii.size() - 1);
        else if (ascii.size() >= 2 && ascii.front() == 'x')
            altAscii = ascii.substr(1) + "x";
        for (std::size_t i = 0; i < s.choices.size(); ++i) {
            const std::string norm = normalizeChoiceAscii(s.choices[i]);
            if (norm == ascii || (!altAscii.empty() && norm == altAscii))
                return static_cast<float>(i);
        }
        if (s.id == ParamId::bendRange) {
            const std::string bare = stripStSuffix(ascii);
            for (std::size_t i = 0; i < s.choices.size(); ++i) {
                if (stripStSuffix(normalizeChoiceAscii(s.choices[i])) == bare)
                    return static_cast<float>(i);
            }
        }
        return std::nullopt;
    }
    if (isSpeedParam(s.id)) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampValue(s, static_cast<float>(*speed));
    }
    if (isStepCountParam(s.id)) {
        char* end = nullptr;
        const long val = std::strtol(clean.c_str(), &end, 10);
        if (end && end != clean.c_str())
            return clampValue(s, static_cast<float>(val));
        return std::nullopt;
    }
    const bool signedVal = s.min < 0.0f && s.max > 0.0f;
    auto parsed = hba::core::parseValueText(text, {s.unit, signedVal, false});
    if (!parsed)
        return std::nullopt;
    return clampValue(s, static_cast<float>(*parsed));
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
    const auto p = findParam(key);
    if (!p)
        return std::nullopt;
    return Matrix::destFor(*p);
}

} // namespace ss
