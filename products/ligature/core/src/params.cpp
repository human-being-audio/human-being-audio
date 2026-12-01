// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/params.h"

#include "lg/song.h"
#include "param_table.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace lg {

namespace {

const std::array<ParamSpec, kParamCount>& table() noexcept {
    static const std::array<ParamSpec, kParamCount> t = [] {
        auto out = detail::kParamSpecs;
        for (int p = 0; p < kPartCount; ++p) {
            auto& s = out[static_cast<std::size_t>(detail::partParamOf(p, PartField::style))];
            s.choices = styleNames(static_cast<Role>(p));
            s.max = s.choices.empty() ? 0.0f : static_cast<float>(s.choices.size() - 1);
        }
        return out;
    }();
    return t;
}

std::string lowerTrimmed(std::string_view text) {
    std::string out;
    for (const char ch : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}

// The value in range: choices and toggles whole, anything unreadable at the default.
float clampTo(const ParamSpec& s, float value) noexcept {
    if (!std::isfinite(value))
        return s.def;
    const float v = std::clamp(value, s.min, s.max);
    if (s.kind == ParamKind::toggle)
        return v >= 0.5f ? 1.0f : 0.0f;
    if (s.kind == ParamKind::choice)
        return static_cast<float>(std::lround(v));
    return v;
}

bool whole(double v) noexcept { return std::abs(v - std::round(v)) < 5.0e-7; }

// `v` as value_text writes a number (one decimal, more for a small value so it never reads as zero), with more decimals
// while `keep(shown)` fails; a value that shows whole is written without decimals. What it writes reads back to a value
// that writes the same.
template <typename Keep> std::string fewestDecimals(double v, bool sign, Keep&& keep) {
    std::string text;
    for (int d = 1; d <= 9; ++d) {
        text = hba::core::value_text_detail::number(v, d, sign);
        const double shown = std::strtod(text.c_str(), nullptr);
        if (whole(shown)) {
            const double r = std::round(shown);
            return hba::core::value_text_detail::number(r == 0.0 ? 0.0 : r, 0, sign && r != 0.0);
        }
        if (keep(shown))
            break;
    }
    return text;
}

// "+1 oct", "0 oct", "-2 oct"; a value between whole octaves with the decimals it takes to show which octave it plays
// ("+0.4 oct", "+0.46 oct" where "+0.5" would read as the octave above).
std::string formatOctave(float value) {
    const double v = value;
    return fewestDecimals(v, true, [v](double shown) { return std::lround(shown) == std::lround(v); }) + " oct";
}

std::string formatTempo(float value) {
    return fewestDecimals(value, false, [](double) { return true; }) + " BPM";
}

// A number with an optional unit word after it ("+1 oct", "-2", "122 bpm").
std::optional<double> numberWithSuffix(std::string_view text, std::initializer_list<std::string_view> suffixes) {
    const std::string t = lowerTrimmed(text);
    if (t.empty())
        return std::nullopt;
    char* end = nullptr;
    const double value = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || !std::isfinite(value))
        return std::nullopt;
    std::string rest;
    for (const char* c = end; *c != '\0'; ++c)
        if (*c != ' ')
            rest.push_back(*c);
    if (rest.empty() || std::find(suffixes.begin(), suffixes.end(), rest) != suffixes.end())
        return value;
    return std::nullopt;
}

bool isMotionSpeed(ParamId id) noexcept { return id == ParamId::motion1Speed || id == ParamId::motion2Speed; }

bool isOctave(ParamId id) noexcept {
    return static_cast<int>(id) >= static_cast<int>(ParamId::chordsOctave) &&
           static_cast<int>(id) <= static_cast<int>(ParamId::arpOctave);
}

} // namespace

ParamId partParam(int part, PartField field) noexcept { return detail::partParamOf(part, field); }

ParamId motionParam(int motion, MotionField field) noexcept { return detail::motionParamOf(motion, field); }

int partOf(ParamId id) noexcept { return detail::partOfParam(id); }

int motionOf(ParamId id) noexcept { return detail::motionOfParam(id); }

const ParamSpec& spec(ParamId id) noexcept {
    const int i = std::clamp(static_cast<int>(id), 0, kParamCount - 1);
    return table()[static_cast<std::size_t>(i)];
}

std::span<const ParamSpec> paramTable() noexcept { return table(); }

std::optional<ParamId> paramFromKey(std::string_view key) noexcept {
    const auto& t = table();
    for (std::size_t i = 0; i < t.size(); ++i)
        if (t[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

bool isDestination(ParamId id) noexcept {
    const int i = static_cast<int>(id);
    return i >= 0 && i < kParamCount && isDestination(detail::specOf(id));
}

std::string formatValue(ParamId id, float real) {
    const auto& s = spec(id);
    const float v = clampTo(s, real);
    switch (s.kind) {
    case ParamKind::toggle:
        return v >= 0.5f ? "On" : "Off";
    case ParamKind::choice: {
        if (s.choices.empty())
            return std::to_string(static_cast<int>(v));
        const auto i =
            static_cast<std::size_t>(std::clamp(static_cast<int>(v), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[i]);
    }
    case ParamKind::real:
        break;
    }
    if (isOctave(id))
        return formatOctave(v);
    if (isMotionSpeed(id))
        return std::string(hba::dsp::laneSpeedLabel(v));
    if (id == ParamId::tempo)
        return formatTempo(v);
    // A strum in whole milliseconds once it is long enough to hear as one; exactly 0 only when it is off.
    if (id == ParamId::strum && (v == 0.0f || v >= 10.0f)) {
        char out[24];
        std::snprintf(out, sizeof out, "%d ms", static_cast<int>(std::lround(v)));
        return out;
    }
    return hba::core::formatValueText(static_cast<double>(v), s.style());
}

std::optional<float> parseValueText(ParamId id, std::string_view text) {
    const auto& s = spec(id);
    if (s.kind != ParamKind::real) {
        const std::string t = lowerTrimmed(text);
        for (std::size_t i = 0; i < s.choices.size(); ++i)
            if (lowerTrimmed(s.choices[i]) == t)
                return static_cast<float>(i);
        if (s.kind == ParamKind::toggle) {
            if (t == "on" || t == "1" || t == "true" || t == "yes")
                return 1.0f;
            if (t == "off" || t == "0" || t == "false" || t == "no")
                return 0.0f;
        }
        return std::nullopt;
    }
    std::optional<double> value;
    if (isOctave(id))
        value = numberWithSuffix(text, {"oct", "octave", "octaves"});
    else if (isMotionSpeed(id))
        value = hba::dsp::parseLaneSpeed(text);
    else if (id == ParamId::tempo)
        value = numberWithSuffix(text, {"bpm"});
    else
        value = hba::core::parseValueText(text, s.style());
    if (!value)
        return std::nullopt;
    return clampTo(s, static_cast<float>(*value));
}

} // namespace lg
