// SPDX-License-Identifier: GPL-3.0-or-later
// A parameter's value as text and back: what an editor's value fields and a host's parameter list show,
// and what typing into either accepts. Shared by every product so the same value reads the same way
// everywhere ("2.40 kHz", "-1.5 dB", "20%"), and "2.4k" typed anywhere means 2400 Hz.
//
// Values are in the units a product stores: a percentage is a 0..1 (or -1..1) value shown x100; times
// are in milliseconds; frequencies in Hz. Nothing here clamps: the product clamps to its range.
//
// Text never rounds across a boundary that matters: a value that is not zero never reads as zero (it
// shows its first significant digit instead: -0.04 dB reads "-0.04 dB", not "0.0 dB"), and formatting
// what parsing returns gives the same text again.
#pragma once

#include <hba/core/note_name.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <locale>
#include <optional>
#include <sstream>
#include <span>
#include <string>
#include <string_view>

namespace hba::core {

enum class Unit : std::uint8_t {
    none,      // a plain number: "1.25"
    percent,   // stored 0..1 or -1..1, shown x100: "20%", "4.5%"
    hz,        // "185 Hz", "2.40 kHz", "0.012 Hz"
    ms,        // stored in milliseconds: "0.50 ms", "35.0 ms", "350 ms", "1.25 s"
    dB,        // "-1.5 dB"
    semitones, // "+2.0 st"
    cents,     // "+7.2 ct"
    degrees,   // "90°"
    ratio,     // "2.35×"
};

struct ValueStyle {
    Unit unit = Unit::none;
    // A bipolar range: positive values carry a "+".
    bool sign = false;
    // Hz only: the nearest note follows the frequency ("185 Hz F#3"), and a note name typed alone
    // ("G3", "F#2", "Bb1"; C4 = MIDI 60, A4 = 440 Hz) reads as its frequency.
    bool note = false;
};

// The unit as a value's text writes it ("%", "Hz", "ms", "dB", "st", "ct", "°", "×"); empty for none.
// Times written in seconds ("1.25 s") still have the unit "ms": they are stored in milliseconds.
constexpr std::string_view unitSymbol(Unit unit) noexcept {
    switch (unit) {
    case Unit::percent:
        return "%";
    case Unit::hz:
        return "Hz";
    case Unit::ms:
        return "ms";
    case Unit::dB:
        return "dB";
    case Unit::semitones:
        return "st";
    case Unit::cents:
        return "ct";
    case Unit::degrees:
        return "\xc2\xb0";
    case Unit::ratio:
        return "\xc3\x97";
    case Unit::none:
        break;
    }
    return {};
}

namespace value_text_detail {

// Floating-point charconv is unavailable on the oldest supported macOS. A plug-in cannot change the host locale.
inline int roundedExponent(double value, int decimals) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(decimals);
    out << std::scientific << value;
    const auto text = out.str();
    const auto e = text.find('e');
    return e == std::string::npos ? 0 : std::atoi(text.c_str() + e + 1);
}

inline std::string number(double value, int decimals, bool sign) {
    if (!std::isfinite(value))
        return "0";
    int d = std::max(0, decimals);
    if (value != 0.0)
        d = std::clamp(-roundedExponent(std::abs(value), 0), d, d + 6);
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream.precision(d);
    if (sign)
        stream << std::showpos;
    stream << std::fixed << value;
    std::string out = stream.str();
    if (value == 0.0 && !out.empty() && out[0] == '-')
        out.erase(0, 1);
    if (value == 0.0 && sign && !out.empty() && out[0] != '+')
        out.insert(0, "+");
    return out;
}

// The decimals for a magnitude `a`: `most` below the first threshold, one fewer past each. Judged on `a` as it
// would print, so a value that rounds up to a threshold (99.96 at one decimal) takes the next tier and the
// text reads back to itself.
inline int tierDecimals(double a, int most, std::initializer_list<double> thresholds) {
    int d = most;
    for (const double threshold : thresholds) {
        const double scale = std::pow(10.0, d);
        if (std::round(a * scale) / scale < threshold)
            break;
        --d;
    }
    return std::max(0, d);
}

// The decimals that show `a` to `figures` significant figures, judged on `a` rounded to them (0.0996 at two
// figures is 0.10, two decimals), so the text reads back to a value that prints the same.
inline int significantDecimals(double a, int figures) {
    if (!(a > 0.0) || !std::isfinite(a))
        return 0;
    const int decimals = std::max(0, figures - 1);
    return std::max(0, decimals - roundedExponent(a, decimals));
}

// The nearest note's name, or nothing outside MIDI's notes 0..127.
inline std::string noteName(double hz) {
    const int midi = static_cast<int>(std::lround(hba::dsp::hzToMidi(std::max(hz, 1.0))));
    if (midi < 0 || midi > 127)
        return {};
    return hba::core::midiNoteName(midi);
}

inline std::string lowerTrimmed(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        // U+2212 MINUS SIGN reads as '-'.
        if (i + 2 < text.size() && static_cast<unsigned char>(text[i]) == 0xe2 &&
            static_cast<unsigned char>(text[i + 1]) == 0x88 && static_cast<unsigned char>(text[i + 2]) == 0x92) {
            out.push_back('-');
            i += 2;
            continue;
        }
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(text[i]))));
    }
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}

// "g3", "f#2", "bb1", "c-1" (lower case): the note's frequency.
inline std::optional<double> noteHz(const std::string& t) {
    if (t.empty() || t[0] < 'a' || t[0] > 'g')
        return std::nullopt;
    static constexpr std::array<int, 7> kSemis{9, 11, 0, 2, 4, 5, 7}; // a b c d e f g
    int pc = kSemis[static_cast<std::size_t>(t[0] - 'a')];
    std::size_t i = 1;
    if (i < t.size() && (t[i] == '#' || t[i] == 'b')) {
        // "b" after the letter is a flat only when an octave number follows.
        if (t[i] == '#' ||
            (i + 1 < t.size() && (std::isdigit(static_cast<unsigned char>(t[i + 1])) || t[i + 1] == '-'))) {
            pc += t[i] == '#' ? 1 : -1;
            ++i;
        }
    }
    if (i >= t.size())
        return std::nullopt;
    char* end = nullptr;
    const long octave = std::strtol(t.c_str() + i, &end, 10);
    if (end == t.c_str() + i || *end != '\0' || octave < -1 || octave > 9)
        return std::nullopt;
    return hba::dsp::midiToHz(static_cast<double>((octave + 1) * 12 + pc));
}

} // namespace value_text_detail

// Within this share of a range's span, a value of a range that runs through zero is zero. A host keeps a value
// as a float 0..1, where zero inside a range rarely falls exactly (Peak Mantle's Output, -24..+12 dB, has it at 2/3),
// so it comes back as about span x 1e-7 (+0.00000072 dB): float noise, which no control can set apart from zero.
inline constexpr double kRoundTripNoise = 1.0e-6;

// `value` of a parameter ranging `min`..`max`, with a host's round-trip noise about zero taken off: what a
// product's formatValue shows, so 0 dB reads "+0.0 dB" in a host as in the editor. A range that starts or ends
// at zero holds it exactly, so it keeps its small values.
inline double withoutRoundTripNoise(double value, double min, double max) {
    const bool throughZero = min < 0.0 && max > 0.0;
    return throughZero && std::abs(value) <= (max - min) * kRoundTripNoise ? 0.0 : value;
}

// The text for `value` (in the stored units) in `style`.
inline std::string formatValueText(double value, ValueStyle style) {
    using value_text_detail::number;
    const bool sign = style.sign;
    switch (style.unit) {
    case Unit::percent: {
        const double p = value * 100.0;
        return number(p, value_text_detail::tierDecimals(std::abs(p), 1, {10.0}), sign) + "%";
    }
    case Unit::hz: {
        const double a = std::abs(value);
        const bool khz = std::round(a) >= 1000.0;
        // A slow rate keeps two significant figures: 0.012 Hz does not read as 0.01 Hz.
        const int decimals = khz ? value_text_detail::tierDecimals(a * 0.001, 2, {10.0})
                                 : std::max(value_text_detail::tierDecimals(a, 2, {10.0, 100.0}),
                                            value_text_detail::significantDecimals(a, 2));
        std::string text = number(khz ? value * 0.001 : value, decimals, sign);
        // The note is named from the number as printed, so the text reads back to itself: 119.91 Hz prints
        // "120 Hz B2" (what 120 is), not the A#2 that 119.91 rounds down to.
        text += khz ? " kHz" : " Hz";
        if (style.note) {
            std::istringstream input(text);
            input.imbue(std::locale::classic());
            double shown = 0;
            if (input >> shown && shown > 0.0)
                if (const auto name = value_text_detail::noteName(shown * (khz ? 1000.0 : 1.0)); !name.empty())
                    text += " " + name;
        }
        return text;
    }
    case Unit::ms: {
        const double a = std::abs(value);
        if (std::round(a) >= 1000.0)
            return number(value * 0.001, value_text_detail::tierDecimals(a * 0.001, 2, {10.0}), sign) + " s";
        return number(value, value_text_detail::tierDecimals(a, 2, {10.0, 100.0}), sign) + " ms";
    }
    case Unit::dB:
        return number(value, 1, sign) + " dB";
    case Unit::semitones:
        return number(value, 1, sign) + " st";
    case Unit::cents:
        return number(value, 1, sign) + " ct";
    case Unit::degrees:
        return number(value, 0, sign) + "\xc2\xb0";
    case Unit::ratio:
        return number(value, 2, sign) + "\xc3\x97";
    case Unit::none:
        break;
    }
    return number(value, 2, sign);
}

// A typed value in `style`, in the stored units: the text formatValueText writes, the bare number in the
// units it shows ("20" is 20%, "350" is 350 ms), or another way of writing the unit ("2.4k", "2.4 kHz",
// "0.35 s", "-3db", "45deg", "x2.5"). Nothing when it cannot be read.
inline std::optional<double> parseValueText(std::string_view text, ValueStyle style) {
    std::string t = value_text_detail::lowerTrimmed(text);
    if (t.empty())
        return std::nullopt;
    if (style.unit == Unit::hz && style.note)
        if (const auto hz = value_text_detail::noteHz(t))
            return hz;
    // A ratio may be written "×2.5" or "x2.5".
    if (style.unit == Unit::ratio) {
        for (const std::string_view times : {std::string_view("\xc3\x97"), std::string_view("x")})
            if (t.rfind(times, 0) == 0) {
                t = t.substr(times.size());
                break;
            }
    }
    // Some numeric facets consume the d of dB or the x of a ratio as hexadecimal syntax.
    const auto start = t.find_first_not_of(" \t");
    if (start == std::string::npos)
        return std::nullopt;
    const auto end = std::min(t.size(), t.find_first_not_of("0123456789.,e+-", start));
    auto digits = t.substr(start, end - start);
    std::replace(digits.begin(), digits.end(), ',', '.');
    std::istringstream input(digits);
    input.imbue(std::locale::classic());
    double number = 0;
    if (!(input >> number) || !input.eof() || !std::isfinite(number))
        return std::nullopt;
    std::string suffix = t.substr(end);
    std::erase(suffix, ' ');
    // A frequency shown with its note ("185 hz f#3"): the note is a comment on the number.
    if (style.unit == Unit::hz && style.note)
        for (const std::string_view unit : {std::string_view("khz"), std::string_view("hz")})
            if (const auto at = suffix.find(unit); at != std::string::npos && at + unit.size() < suffix.size() &&
                                                   value_text_detail::noteHz(suffix.substr(at + unit.size()))) {
                suffix.resize(at + unit.size());
                break;
            }
    const auto is = [&suffix](std::initializer_list<std::string_view> forms) {
        return suffix.empty() || std::find(forms.begin(), forms.end(), suffix) != forms.end();
    };
    double value = number;
    switch (style.unit) {
    case Unit::percent:
        if (!is({"%"}))
            return std::nullopt;
        value *= 0.01;
        break;
    case Unit::hz:
        if (suffix == "k" || suffix == "khz")
            value *= 1000.0;
        else if (!is({"hz"}))
            return std::nullopt;
        break;
    case Unit::ms:
        if (suffix == "s" || suffix == "sec")
            value *= 1000.0;
        else if (!is({"ms"}))
            return std::nullopt;
        break;
    case Unit::dB:
        if (!is({"db"}))
            return std::nullopt;
        break;
    case Unit::semitones:
        if (!is({"st", "semi", "semis", "semitones"}))
            return std::nullopt;
        break;
    case Unit::cents:
        if (!is({"ct", "c", "cent", "cents"}))
            return std::nullopt;
        break;
    case Unit::degrees:
        if (!is({"\xc2\xb0", "deg", "degrees"}))
            return std::nullopt;
        break;
    case Unit::ratio:
        if (!is({"\xc3\x97", "x"}))
            return std::nullopt;
        break;
    case Unit::none:
        if (!suffix.empty())
            return std::nullopt;
        break;
    }
    return value;
}

// A typed choice: the index of the name in `choices` it spells, in any case and spacing round it ("lowpass" is
// "Lowpass"). An on/off switch also reads "1", "true", "yes", "on" and "0", "false", "no", "off". Nothing when it
// names none.
inline std::optional<int> parseChoiceText(std::string_view text, std::span<const std::string_view> choices,
                                          bool onOff = false) {
    const std::string t = value_text_detail::lowerTrimmed(text);
    if (t.empty())
        return std::nullopt;
    for (std::size_t i = 0; i < choices.size(); ++i)
        if (value_text_detail::lowerTrimmed(choices[i]) == t)
            return static_cast<int>(i);
    if (onOff) {
        if (t == "1" || t == "true" || t == "yes" || t == "on")
            return 1;
        if (t == "0" || t == "false" || t == "no" || t == "off")
            return 0;
    }
    return std::nullopt;
}

} // namespace hba::core
