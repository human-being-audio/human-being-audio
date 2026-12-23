// SPDX-License-Identifier: GPL-3.0-or-later
// Scala .scl (scale) and .kbm (keyboard mapping) parser and TuningTable builder, following the
// official Scala file format specification (Manuel Op de Coul, Huygens-Fokker Foundation).
//
// Pure C++20, JUCE-free, locale-independent decimal parsing, bounded memory, and strict
// validation so untrusted or malformed files return an error rather than crashing or producing
// non-finite frequencies.
#pragma once

#include <hba/dsp/tuning.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hba::core {

inline constexpr std::size_t kMaxScalaBytes = 256u * 1024u;
inline constexpr int kMaxScaleDegrees = 128;
inline constexpr int kMaxKbmSize = 128;

struct ScalaScale {
    std::string description;
    // ratios[0] is always 1.0 (implicit 1/1 unison); ratios[1..noteCount()] are the parsed degrees,
    // with ratios.back() giving the formal octave/period ratio when noteCount() > 0.
    std::vector<double> ratios{1.0};

    [[nodiscard]] int noteCount() const noexcept { return ratios.empty() ? 0 : static_cast<int>(ratios.size()) - 1; }

    [[nodiscard]] double periodRatio() const noexcept { return ratios.size() > 1 ? ratios.back() : 2.0; }
};

struct ScalaKbm {
    int mapSize = 0;     // 0 = linear 1:1 mapping of scale degrees
    int firstNote = 0;   // lowest MIDI key mapped (0..127)
    int lastNote = 127;  // highest MIDI key mapped (0..127)
    int middleNote = 60; // MIDI key where scale degree 0 (1/1) plays
    int refNote = 69;    // MIDI key anchored to refFreqHz
    double refFreqHz = 440.0;
    int formalOctave = 0;     // 0 = use scale.noteCount()
    std::vector<int> entries; // length mapSize when mapSize > 0; -1 means unmapped ('x')

    [[nodiscard]] static ScalaKbm standard() { return ScalaKbm{}; }
};

template <class T> struct ScalaResult {
    std::optional<T> value;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
};

namespace scala_detail {

inline std::string_view trimLeft(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
        s.remove_prefix(1);
    return s;
}

inline std::string_view trim(std::string_view s) noexcept {
    s = trimLeft(s);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}

inline std::string_view firstToken(std::string_view s) noexcept {
    s = trimLeft(s);
    std::size_t end = 0;
    while (end < s.size() && s[end] != ' ' && s[end] != '\t' && s[end] != '\r')
        ++end;
    return s.substr(0, end);
}

inline bool isCommentLine(std::string_view line) noexcept {
    const auto t = trimLeft(line);
    return !t.empty() && t.front() == '!';
}

// Locale-independent unsigned 64-bit integer parser (strict: digits only, non-empty, no overflow).
inline std::optional<std::uint64_t> parseUint64(std::string_view token) noexcept {
    if (token.empty())
        return std::nullopt;
    std::uint64_t val = 0;
    constexpr std::uint64_t kLimit = std::numeric_limits<std::uint64_t>::max();
    for (char c : token) {
        if (c < '0' || c > '9')
            return std::nullopt;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (val > (kLimit - digit) / 10u)
            return std::nullopt;
        val = val * 10u + digit;
    }
    return val;
}

// Locale-independent signed integer parser.
inline std::optional<int> parseInt(std::string_view token) noexcept {
    if (token.empty())
        return std::nullopt;
    bool neg = false;
    if (token.front() == '-' || token.front() == '+') {
        neg = (token.front() == '-');
        token.remove_prefix(1);
    }
    const auto u = parseUint64(token);
    if (!u)
        return std::nullopt;
    if (neg) {
        if (*u > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) + 1u)
            return std::nullopt;
        if (*u == static_cast<std::uint64_t>(std::numeric_limits<int>::max()) + 1u)
            return std::numeric_limits<int>::min();
        return -static_cast<int>(*u);
    }
    if (*u > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
        return std::nullopt;
    return static_cast<int>(*u);
}

// Locale-independent decimal floating-point parser (supports optional sign, digits, '.', optional e/E exponent).
inline std::optional<double> parseDecimal(std::string_view token) noexcept {
    if (token.empty())
        return std::nullopt;
    std::size_t i = 0;
    bool neg = false;
    if (token[i] == '-' || token[i] == '+') {
        neg = (token[i] == '-');
        ++i;
    }
    double intPart = 0.0;
    double fracPart = 0.0;
    double fracScale = 1.0;
    bool sawDigit = false;
    while (i < token.size() && token[i] >= '0' && token[i] <= '9') {
        sawDigit = true;
        intPart = intPart * 10.0 + static_cast<double>(token[i] - '0');
        ++i;
    }
    if (i < token.size() && token[i] == '.') {
        ++i;
        while (i < token.size() && token[i] >= '0' && token[i] <= '9') {
            sawDigit = true;
            fracScale *= 0.1;
            fracPart += static_cast<double>(token[i] - '0') * fracScale;
            ++i;
        }
    }
    if (!sawDigit)
        return std::nullopt;
    double value = intPart + fracPart;
    if (i < token.size() && (token[i] == 'e' || token[i] == 'E')) {
        ++i;
        const auto expVal = parseInt(token.substr(i));
        if (!expVal || *expVal < -300 || *expVal > 300)
            return std::nullopt;
        value *= std::pow(10.0, static_cast<double>(*expVal));
        i = token.size();
    }
    if (i != token.size() || !std::isfinite(value))
        return std::nullopt;
    return neg ? -value : value;
}

inline std::vector<std::string_view> splitLines(std::string_view text) {
    // Strip UTF-8 BOM if present.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return lines;
}

// At most the first `maxBytes` bytes of UTF-8 text, never ending inside a character.
inline std::string_view utf8Prefix(std::string_view s, std::size_t maxBytes) noexcept {
    if (s.size() <= maxBytes)
        return s;
    while (maxBytes > 0 && (static_cast<unsigned char>(s[maxBytes]) & 0xC0u) == 0x80u)
        --maxBytes;
    return s.substr(0, maxBytes);
}

inline int floorDiv(int a, int b) noexcept {
    const int q = a / b;
    const int r = a % b;
    return (r != 0 && ((r < 0) != (b < 0))) ? q - 1 : q;
}

} // namespace scala_detail

inline ScalaResult<ScalaScale> parseScl(std::string_view text) {
    using namespace scala_detail;
    if (text.empty())
        return {{}, "Scala .scl file is empty."};
    if (text.size() > kMaxScalaBytes)
        return {{}, "Scala .scl file exceeds the 256 KB size limit."};

    const auto lines = splitLines(text);
    std::vector<std::string_view> dataLines;
    dataLines.reserve(lines.size());
    for (std::string_view line : lines) {
        if (!isCommentLine(line))
            dataLines.push_back(line);
    }
    if (dataLines.size() < 2)
        return {{}, "Scala .scl file must contain a description line and a note count."};

    ScalaScale scale;
    scale.description = std::string(utf8Prefix(trim(dataLines[0]), 128u));

    const auto countTok = firstToken(dataLines[1]);
    const auto countOpt = parseInt(countTok);
    if (!countOpt || *countOpt < 0 || *countOpt > kMaxScaleDegrees)
        return {{}, "Scala .scl note count must be an integer between 0 and 128."};

    const int count = *countOpt;
    scale.ratios.clear();
    scale.ratios.reserve(static_cast<std::size_t>(count) + 1u);
    scale.ratios.push_back(1.0);

    std::size_t idx = 2;
    for (int degree = 0; degree < count; ++degree) {
        while (idx < dataLines.size() && trim(dataLines[idx]).empty())
            ++idx;
        if (idx >= dataLines.size())
            return {{}, "Scala .scl file ended before listing all " + std::to_string(count) + " notes."};

        const auto tok = firstToken(dataLines[idx++]);
        if (tok.empty())
            return {{}, "Missing pitch value in Scala .scl file."};

        double ratio = 0.0;
        if (tok.find('.') != std::string_view::npos) {
            // Only the last pitch, the scale's period, must not be negative.
            const double lowest = degree + 1 < count ? -120000.0 : 0.0;
            const auto cents = parseDecimal(tok);
            if (!cents || !std::isfinite(*cents) || *cents < lowest || *cents > 120000.0)
                return {{}, "Invalid cents value '" + std::string(tok) + "' in Scala .scl file."};
            ratio = std::exp2(*cents / 1200.0);
        } else if (const auto slash = tok.find('/'); slash != std::string_view::npos) {
            const auto num = parseUint64(tok.substr(0, slash));
            const auto den = parseUint64(tok.substr(slash + 1));
            if (!num || !den || *num == 0 || *den == 0)
                return {{}, "Invalid ratio '" + std::string(tok) + "' in Scala .scl file."};
            ratio = static_cast<double>(*num) / static_cast<double>(*den);
        } else {
            const auto num = parseUint64(tok);
            if (!num || *num == 0)
                return {{}, "Invalid pitch '" + std::string(tok) + "' in Scala .scl file."};
            ratio = static_cast<double>(*num);
        }
        if (!std::isfinite(ratio) || ratio <= 0.0)
            return {{}, "Non-finite or non-positive pitch ratio in Scala .scl file."};
        scale.ratios.push_back(ratio);
    }

    if (scale.periodRatio() <= 0.0 || !std::isfinite(scale.periodRatio()))
        return {{}, "Scala .scl period ratio must be positive and finite."};

    return {std::move(scale), {}};
}

inline ScalaResult<ScalaKbm> parseKbm(std::string_view text) {
    using namespace scala_detail;
    if (text.empty())
        return {{}, "Scala .kbm file is empty."};
    if (text.size() > kMaxScalaBytes)
        return {{}, "Scala .kbm file exceeds the 256 KB size limit."};

    const auto lines = splitLines(text);
    std::vector<std::string_view> dataLines;
    dataLines.reserve(lines.size());
    for (std::string_view line : lines) {
        if (!isCommentLine(line) && !trim(line).empty())
            dataLines.push_back(line);
    }
    if (dataLines.size() < 7)
        return {{}, "Scala .kbm file must contain at least the 7 header lines."};

    const auto mapSize = parseInt(firstToken(dataLines[0]));
    const auto firstNote = parseInt(firstToken(dataLines[1]));
    const auto lastNote = parseInt(firstToken(dataLines[2]));
    const auto middleNote = parseInt(firstToken(dataLines[3]));
    const auto refNote = parseInt(firstToken(dataLines[4]));
    const auto refFreq = parseDecimal(firstToken(dataLines[5]));
    const auto formalOctave = parseInt(firstToken(dataLines[6]));

    if (!mapSize || *mapSize < 0 || *mapSize > kMaxKbmSize)
        return {{}, "Scala .kbm map size must be between 0 and 128."};
    if (!firstNote || *firstNote < 0 || *firstNote > 127)
        return {{}, "Scala .kbm first note must be between 0 and 127."};
    if (!lastNote || *lastNote < 0 || *lastNote > 127 || *lastNote < *firstNote)
        return {{}, "Scala .kbm last note must be between first note and 127."};
    if (!middleNote || *middleNote < 0 || *middleNote > 127)
        return {{}, "Scala .kbm middle note must be between 0 and 127."};
    if (!refNote || *refNote < 0 || *refNote > 127)
        return {{}, "Scala .kbm reference note must be between 0 and 127."};
    if (!refFreq || !std::isfinite(*refFreq) || *refFreq < 1.0 || *refFreq > 24000.0)
        return {{}, "Scala .kbm reference frequency must be between 1 Hz and 24000 Hz."};
    if (!formalOctave || *formalOctave < 0 || *formalOctave > kMaxScaleDegrees)
        return {{}, "Scala .kbm formal octave degree must be between 0 and 128."};

    ScalaKbm kbm;
    kbm.mapSize = *mapSize;
    kbm.firstNote = *firstNote;
    kbm.lastNote = *lastNote;
    kbm.middleNote = *middleNote;
    kbm.refNote = *refNote;
    kbm.refFreqHz = *refFreq;
    kbm.formalOctave = *formalOctave;

    if (kbm.mapSize > 0) {
        kbm.entries.assign(static_cast<std::size_t>(kbm.mapSize), -1);
        for (int i = 0; i < kbm.mapSize; ++i) {
            const std::size_t lineIdx = 7u + static_cast<std::size_t>(i);
            if (lineIdx >= dataLines.size())
                break; // Per Scala spec, omitted trailing entries default to unmapped ('x').
            const auto tok = firstToken(dataLines[lineIdx]);
            if (tok == "x" || tok == "X") {
                kbm.entries[static_cast<std::size_t>(i)] = -1;
            } else {
                const auto deg = parseInt(tok);
                if (!deg || *deg < 0 || *deg > kMaxScaleDegrees)
                    return {{}, "Invalid mapping entry '" + std::string(tok) + "' in Scala .kbm file."};
                kbm.entries[static_cast<std::size_t>(i)] = *deg;
            }
        }
    }

    return {std::move(kbm), {}};
}

inline hba::dsp::TuningTable buildTuningTable(const ScalaScale& scale, const ScalaKbm& kbm = ScalaKbm::standard(),
                                              double refPitchHz = hba::dsp::TuningTable::kDefaultRefPitchHz) {
    using scala_detail::floorDiv;

    hba::dsp::TuningTable table = hba::dsp::TuningTable::equal12(refPitchHz);
    table.custom = true;

    const int n = scale.noteCount();
    const double scalePeriod = scale.periodRatio();
    const int formalDeg = (kbm.formalOctave > 0) ? kbm.formalOctave : n;

    // Resolve any absolute scale degree (positive, zero, or negative) through the scale's own period.
    const auto ratioForScaleDegree = [&](int absDeg) -> double {
        if (n <= 0)
            return 1.0;
        const int periods = floorDiv(absDeg, n);
        const int rem = absDeg - periods * n;
        return std::pow(scalePeriod, static_cast<double>(periods)) * scale.ratios[static_cast<std::size_t>(rem)];
    };

    // Relative ratio from middleNote (degree 0) for a given MIDI key, or nullopt if unmapped.
    const auto relRatioFor = [&](int midiNote) -> std::optional<double> {
        if (n <= 0)
            return 1.0;
        const int step = midiNote - kbm.middleNote;
        if (kbm.mapSize == 0)
            return ratioForScaleDegree(step);
        const int oct = floorDiv(step, kbm.mapSize);
        const int idx = step - oct * kbm.mapSize;
        if (idx < 0 || static_cast<std::size_t>(idx) >= kbm.entries.size())
            return std::nullopt;
        const int deg = kbm.entries[static_cast<std::size_t>(idx)];
        if (deg < 0)
            return std::nullopt;
        return ratioForScaleDegree(oct * formalDeg + deg);
    };

    // Anchor frequency at middleNote degree 0 using refNote / refFreqHz.
    double refRel = 1.0;
    if (const auto mappedRef = relRatioFor(kbm.refNote); mappedRef && *mappedRef > 0.0 && std::isfinite(*mappedRef)) {
        refRel = *mappedRef;
    } else if (n > 0) {
        // Fallback when a custom .kbm leaves its reference key unmapped: use linear step ratio.
        refRel = ratioForScaleDegree(kbm.refNote - kbm.middleNote);
    }
    const double anchorHz = (refRel > 0.0 && std::isfinite(refRel)) ? (kbm.refFreqHz / refRel) : kbm.refFreqHz;

    for (int note = 0; note < hba::dsp::TuningTable::kNotes; ++note) {
        if (note < kbm.firstNote || note > kbm.lastNote) {
            table.setNoteHz(note, hba::dsp::midiToHz(static_cast<double>(note)), false);
            continue;
        }
        const auto rel = relRatioFor(note);
        if (!rel) {
            table.setNoteHz(note, hba::dsp::midiToHz(static_cast<double>(note)), false);
            continue;
        }
        table.setNoteHz(note, anchorHz * (*rel), true);
    }

    return table;
}

inline std::string formatRefPitch(double hz) {
    char buf[32];
    const double clamped =
        std::isfinite(hz) ? std::clamp(hz, hba::dsp::TuningTable::kMinRefPitchHz, hba::dsp::TuningTable::kMaxRefPitchHz)
                          : hba::dsp::TuningTable::kDefaultRefPitchHz;
    std::snprintf(buf, sizeof buf, "%.1f Hz", clamped);
    return buf;
}

inline std::string displayNameFromScl(std::string_view fileStem, const ScalaScale& scale) {
    std::string_view chosen = !fileStem.empty() ? fileStem : std::string_view(scale.description);
    chosen = scala_detail::trim(chosen);
    if (chosen.empty())
        return "Scala";
    constexpr std::size_t kMaxChars = 28u;
    if (chosen.size() <= kMaxChars)
        return std::string(chosen);
    return std::string(scala_detail::utf8Prefix(chosen, kMaxChars - 1u)) + "\xe2\x80\xa6";
}

} // namespace hba::core
