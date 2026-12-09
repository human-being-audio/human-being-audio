// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/params.h"

#include <hba/core/param_math.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace cn {

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (kParams[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

float clampToRange(const ParamSpec& s, float real) {
    return hba::core::clampParam(real, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}

float toNormalised(const ParamSpec& s, float real) {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

float fromNormalised(const ParamSpec& s, float normalised) {
    return hba::core::fromNormalisedLogSkew(normalised, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

namespace {
std::string print(const char* format, double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, format, value);
    return buffer;
}

std::string lowerTrimmed(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const auto uc = static_cast<unsigned char>(c);
        out.push_back((uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc + ('a' - 'A')) : c);
    }
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}
} // namespace

std::string formatValue(const ParamSpec& s, float real) {
    real = clampToRange(s, real);
    if (s.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(real + 0.5f);
        return std::string(s.choices[std::min(index, s.choices.size() - 1)]);
    }
    const bool isSigned = s.min < 0.0f;
    switch (s.unit) {
    case Unit::percent: {
        const double pct = static_cast<double>(real) * 100.0;
        if (isSigned && std::abs(pct) < 0.5)
            return "0 %";
        return print(isSigned ? "%+.0f %%" : "%.0f %%", pct);
    }
    case Unit::ms:
        return print(real < 100.0f ? "%.1f ms" : "%.0f ms", real);
    case Unit::degrees:
        return print("%.0f\xc2\xb0", real);
    case Unit::dB: {
        if (std::abs(real) < 0.005f)
            return "0.0 dB";
        // Never round a small negative ceiling/trim (e.g. -0.04 dB) up to 0.0 dB.
        if (real < 0.0f && real > -0.05f)
            return print("%.2f dB", real);
        if (s.max <= 0.0f)
            return print("%.1f dB", real);
        if (std::abs(real) < 0.05f)
            return "0.0 dB";
        return print("%+.1f dB", real);
    }
    case Unit::hz:
        if (real < 1.0f) {
            const int decimals = std::clamp(1 - static_cast<int>(std::floor(std::log10(std::max(real, 1e-6f)))), 2, 6);
            char format[16];
            std::snprintf(format, sizeof format, "%%.%df Hz", decimals);
            return print(format, real);
        }
        if (real < 10.0f)
            return print("%.2f Hz", real);
        if (real < 30.0f)
            return print("%.1f Hz", real);
        if (real >= 1000.0f)
            return print(real >= 10000.0f ? "%.1f kHz" : "%.2f kHz", real * 0.001);
        return print("%.0f Hz", real);
    case Unit::semitones:
        if (std::abs(real) < 0.05f)
            return "0.0 st";
        return print(isSigned ? "%+.1f st" : "%.1f st", real);
    case Unit::speed:
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(real)));
    case Unit::cycles:
        if (std::abs(real - std::round(real)) < 0.05f)
            return print("%.0f div", std::round(real));
        return print("%.1f div", real);
    case Unit::none:
        break;
    }
    return print("%.2f", real);
}

std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    if (s.kind == ParamKind::continuous && s.unit == Unit::speed) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampToRange(s, static_cast<float>(*speed));
    }
    std::string t = lowerTrimmed(text);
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

    char* end = nullptr;
    const double number = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(number))
        return std::nullopt;
    std::string suffix;
    for (const char* c = end; *c != '\0'; ++c)
        if (*c != ' ')
            suffix.push_back(*c);

    double value = number;
    const auto is = [&suffix](std::initializer_list<std::string_view> forms) {
        return suffix.empty() || std::find(forms.begin(), forms.end(), suffix) != forms.end();
    };
    switch (s.unit) {
    case Unit::percent:
        if (!is({"%"}))
            return std::nullopt;
        value *= 0.01;
        break;
    case Unit::ms:
        if (suffix == "s" || suffix == "sec")
            value *= 1000.0;
        else if (!is({"ms"}))
            return std::nullopt;
        break;
    case Unit::degrees:
        if (!is({"\xc2\xb0", "deg", "degrees"}))
            return std::nullopt;
        break;
    case Unit::dB:
        if (!is({"db"}))
            return std::nullopt;
        break;
    case Unit::hz:
        if (suffix == "k" || suffix == "khz")
            value *= 1000.0;
        else if (!is({"hz"}))
            return std::nullopt;
        break;
    case Unit::semitones:
        if (!is({"st", "semi", "semitones"}))
            return std::nullopt;
        break;
    case Unit::cycles:
        if (!is({"div", "x", "\xc3\x97", "cyc", "cycles"}))
            return std::nullopt;
        break;
    case Unit::speed:
    case Unit::none:
        if (!suffix.empty())
            return std::nullopt;
        break;
    }
    return clampToRange(s, static_cast<float>(value));
}

} // namespace cn
