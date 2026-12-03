// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/params.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace lc {

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParamSpecs.size(); ++i)
        if (kParamSpecs[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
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

bool octaves(ParamId id) { return id == ParamId::filterEnv || id == ParamId::filterRepeat; }

std::string signedNumber(double v, int decimals, bool sign) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, sign && v > 0.0 ? "+%.*f" : "%.*f", decimals, v);
    std::string text(buffer);
    if (text == "-0" || text.rfind("-0.", 0) == 0) { // "-0.0": the sign of nothing
        bool zero = true;
        for (const char c : text)
            zero = zero && (c == '-' || c == '0' || c == '.');
        if (zero)
            text.erase(0, 1);
    }
    return text;
}

} // namespace

std::string formatValue(const ParamSpec& s, float real) {
    const float v = clampValue(s, real);
    if (s.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[index]);
    }
    if (isModSpeed(s.id))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    if (s.id == ParamId::subAnchor && v < kSubAnchorOffBelowHz)
        return "Off";
    const bool sign = s.min < 0.0f;
    if (s.integer) {
        const std::string n = signedNumber(static_cast<double>(v), 0, sign);
        if (s.unit == Unit::semitones)
            return n + " st";
        if (s.id == ParamId::phraseMin || s.id == ParamId::phraseMax)
            return n + (v == 1.0f ? " bar" : " bars");
        if (s.id == ParamId::rollBeats)
            return n + (v == 1.0f ? " beat" : " beats");
        return n;
    }
    if (octaves(s.id))
        return signedNumber(static_cast<double>(v), 1, true) + " oct";
    if (s.unit == Unit::cents)
        return signedNumber(static_cast<double>(v), 0, sign) + " ct";
    if (s.unit == Unit::none)
        return signedNumber(static_cast<double>(v), s.id == ParamId::filterQ ? 2 : 1, sign);
    return hba::core::formatValueText(static_cast<double>(v), valueStyle(s));
}

std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    const std::string t = lowerTrimmed(text);
    if (t.empty())
        return std::nullopt;
    if (s.kind != ParamKind::continuous) {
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
    if (s.id == ParamId::subAnchor && t == "off")
        return 0.0f;
    // The forms the shared parser does not know: whole numbers with their words, octaves, plain numbers.
    if (s.integer || octaves(s.id) || s.unit == Unit::none) {
        char* end = nullptr;
        const double number = std::strtod(t.c_str(), &end);
        if (end == t.c_str() || !std::isfinite(number))
            return std::nullopt;
        std::string suffix;
        for (const char* c = end; *c != '\0'; ++c)
            if (*c != ' ')
                suffix.push_back(*c);
        static constexpr std::array<std::string_view, 9> kWords{"",      "st",  "bar", "bars", "beat",
                                                                "beats", "oct", "q",   "x"};
        if (std::find(kWords.begin(), kWords.end(), suffix) == kWords.end())
            return std::nullopt;
        return clampValue(s, static_cast<float>(number));
    }
    const auto value = hba::core::parseValueText(text, valueStyle(s));
    if (!value || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

} // namespace lc
