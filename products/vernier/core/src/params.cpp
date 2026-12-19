// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vn/modulation.h"
#include "vn/params.h"

#include <hba/core/scala.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace vn {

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

// Normalize Unicode choice glyphs (×, ÷, ±) to ASCII so host-typed strings like "2x", "/2", or "12 st" parse cleanly.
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

bool isModSpeed(ParamId id) noexcept {
    for (int m = 0; m < kModCount; ++m) {
        if (modParam(m, ModField::speed) == id)
            return true;
    }
    return false;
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
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    if (spec.id == ParamId::bits) {
        char buf[32];
        const float whole = std::round(v);
        if (std::abs(v - whole) < 0.05f)
            std::snprintf(buf, sizeof(buf), "%d-bit", static_cast<int>(whole));
        else
            std::snprintf(buf, sizeof(buf), "%.1f-bit", static_cast<double>(v));
        return buf;
    }
    if (spec.id == ParamId::octave) {
        const int oct = static_cast<int>(std::lround(v));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%+d oct", oct);
        return oct == 0 ? "0 oct" : std::string(buf);
    }
    if (spec.whole)
        return std::to_string(static_cast<int>(v));
    if (spec.id == ParamId::refPitch)
        return hba::core::formatRefPitch(v);
    const bool signedVal = spec.min < 0.0f && spec.max > 0.0f;
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(v, spec.min, spec.max),
                                      {spec.unit, signedVal, false});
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
        const std::string ascii = normalizeChoiceAscii(clean);
        std::string altAscii;
        if (ascii.size() >= 2 && ascii.back() == 'x')
            altAscii = "x" + ascii.substr(0, ascii.size() - 1);
        else if (ascii.size() >= 2 && ascii.front() == 'x')
            altAscii = ascii.substr(1) + "x";
        for (std::size_t i = 0; i < spec.choices.size(); ++i) {
            const std::string norm = normalizeChoiceAscii(spec.choices[i]);
            if (norm == ascii || (!altAscii.empty() && norm == altAscii))
                return static_cast<float>(i);
        }
        if (spec.id == ParamId::bendRange) {
            const std::string bare = stripStSuffix(ascii);
            for (std::size_t i = 0; i < spec.choices.size(); ++i) {
                if (stripStSuffix(normalizeChoiceAscii(spec.choices[i])) == bare)
                    return static_cast<float>(i);
            }
        }
        return std::nullopt;
    }
    if (isModSpeed(spec.id)) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampValue(spec, static_cast<float>(*speed));
    }
    if (spec.id == ParamId::bits) {
        const char* text0 = clean.c_str();
        char* end = nullptr;
        const double b = std::strtod(text0, &end);
        if (end == text0)
            return std::nullopt;
        return clampValue(spec, static_cast<float>(b));
    }
    if (spec.id == ParamId::octave) {
        char* end = nullptr;
        const long oct = std::strtol(clean.c_str(), &end, 10);
        if (end && end != clean.c_str())
            return clampValue(spec, static_cast<float>(oct));
        return std::nullopt;
    }
    const bool signedVal = spec.min < 0.0f && spec.max > 0.0f;
    auto parsed = hba::core::parseValueText(text, {spec.unit, signedVal, false});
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

} // namespace vn
