// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rc/params.h"

#include <hba/core/note_name.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace rc {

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
    case Section::trajectory:
        return "Trajectory";
    case Section::fusion:
        return "Fusion";
    case Section::capture:
        return "Capture";
    case Section::filter:
        return "Filter";
    case Section::space:
        return "Space";
    case Section::output:
        return "Output";
    case Section::motion:
        return "Motion";
    }
    return "Output";
}

std::string formatValue(const ParamSpec& s, float value) {
    const float v = clampParam(s, value);
    if (s.kind != ParamKind::continuous) {
        const auto idx = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[idx]);
    }
    if (isModSpeed(s.id))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    if (s.id == ParamId::targetNote) {
        const int nearest = static_cast<int>(std::lround(v));
        const int cents =
            static_cast<int>(std::lround((static_cast<double>(v) - static_cast<double>(nearest)) * 100.0));
        std::string name = hba::core::midiNoteName(nearest);
        if (cents != 0) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), " %+dc", cents);
            name += buf;
        }
        return name;
    }
    if (s.id == ParamId::internalBpm) {
        char buf[24];
        const double rounded = std::round(static_cast<double>(v) * 10.0) / 10.0;
        if (std::abs(rounded - std::round(rounded)) < 0.05)
            std::snprintf(buf, sizeof(buf), "%.0f BPM", std::round(rounded));
        else
            std::snprintf(buf, sizeof(buf), "%.1f BPM", rounded);
        return std::string(buf);
    }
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

std::optional<double> parseNoteNameToMidi(std::string_view text) {
    const std::string t = lowerTrimmed(text);
    if (t.size() < 2)
        return std::nullopt;
    int semitone = -1;
    switch (t[0]) {
    case 'c':
        semitone = 0;
        break;
    case 'd':
        semitone = 2;
        break;
    case 'e':
        semitone = 4;
        break;
    case 'f':
        semitone = 5;
        break;
    case 'g':
        semitone = 7;
        break;
    case 'a':
        semitone = 9;
        break;
    case 'b':
        semitone = 11;
        break;
    default:
        return std::nullopt;
    }
    std::size_t pos = 1;
    if (pos < t.size() && (t[pos] == '#' || t[pos] == 'b')) {
        semitone += (t[pos] == '#') ? 1 : -1;
        ++pos;
    }
    int octave = 0;
    const auto [ptr, ec] = std::from_chars(t.data() + pos, t.data() + t.size(), octave);
    if (ec != std::errc{})
        return std::nullopt;
    double midi = static_cast<double>((octave + 1) * 12 + semitone);
    // Optional "+18c" or "-25c" cent offset
    std::size_t rest = static_cast<std::size_t>(ptr - t.data());
    while (rest < t.size() && t[rest] == ' ')
        ++rest;
    if (rest < t.size()) {
        std::size_t numStart = rest;
        if (t[numStart] == '+') {
            ++numStart;
            if (numStart >= t.size() || t[numStart] == '-')
                return std::nullopt;
        }
        int cents = 0;
        const auto [cPtr, cEc] = std::from_chars(t.data() + numStart, t.data() + t.size(), cents);
        if (cEc == std::errc{}) {
            const std::string_view tail(cPtr, static_cast<std::size_t>((t.data() + t.size()) - cPtr));
            if (tail.empty() || tail == "c" || tail == "ct" || tail == "cents")
                midi += static_cast<double>(cents) / 100.0;
            else
                return std::nullopt;
        } else {
            return std::nullopt;
        }
    }
    return midi;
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
        return clampParam(s, static_cast<float>(*speed));
    }
    if (s.id == ParamId::targetNote) {
        if (const auto midi = parseNoteNameToMidi(text))
            return clampParam(s, static_cast<float>(*midi));
        const std::string t = lowerTrimmed(text);
        if (t.find("hz") != std::string::npos) {
            if (const auto hz = hba::core::parseValueText(text, {Unit::hz, false, false}))
                if (*hz > 10.0)
                    return clampParam(s, static_cast<float>(hba::dsp::hzToMidi(*hz)));
        }
        if (const auto raw = hba::core::parseValueText(text, {Unit::none, false, false}))
            return clampParam(s, static_cast<float>(*raw));
        return std::nullopt;
    }
    if (s.id == ParamId::internalBpm) {
        std::string t = lowerTrimmed(text);
        if (const auto pos = t.find("bpm"); pos != std::string::npos)
            t.erase(pos, 3);
        if (const auto raw = hba::core::parseValueText(t, {Unit::none, false, false}))
            return clampParam(s, static_cast<float>(*raw));
        return std::nullopt;
    }
    const auto parsed = hba::core::parseValueText(text, valueStyle(s));
    if (!parsed || !std::isfinite(*parsed))
        return std::nullopt;
    return clampParam(s, static_cast<float>(*parsed));
}

} // namespace rc
