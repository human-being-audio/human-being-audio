// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vr/modulation.h"
#include "vr/params.h"
#include "vr/sequencer.h"

#include <hba/core/smf.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <string>

namespace vr {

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
    if (s.id == ParamId::seqPitchLen || s.id == ParamId::seqLockLen) {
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
        if (s.id == ParamId::octave) {
            char* end = nullptr;
            const long val = std::strtol(clean.c_str(), &end, 10);
            if (end && end != clean.c_str())
                return static_cast<float>(std::clamp<long>(val + 2, 0, 4));
        }
        return std::nullopt;
    }
    if (isSpeedParam(s.id)) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampValue(s, static_cast<float>(*speed));
    }
    if (s.id == ParamId::seqPitchLen || s.id == ParamId::seqLockLen) {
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
    const auto id = findParam(key);
    if (!id)
        return std::nullopt;
    return Matrix::destFor(*id);
}

int seqMidiSteps(int pitchLen, int lockLen) noexcept {
    const int pLen = std::clamp(pitchLen, 1, kSeqMaxSteps);
    const int lLen = lockLen > 0 ? std::clamp(lockLen, 1, kSeqMaxSteps) : pLen;
    return std::min(64, std::lcm(pLen, lLen));
}

std::vector<std::uint8_t> buildSeqMidiBytes(const SeqPattern& pattern, int pitchLen, int transposeSt, int rateIdx,
                                            float gateFrac, float swingFrac, double bpm, int lockLen) {
    const SeqTiming timing{static_cast<double>(gateFrac), static_cast<double>(swingFrac)};
    return buildSeqMidiBytes(pattern, pitchLen, transposeSt, rateIdx, {&timing, 1}, 0.0, bpm, lockLen);
}

std::vector<std::uint8_t> buildSeqMidiBytes(const SeqPattern& pattern, int pitchLen, int transposeSt, int rateIdx,
                                            std::span<const SeqTiming> timing, double timingBeats, double bpm,
                                            int lockLen) {
    constexpr std::uint16_t kPpq = 480u;
    const int pLen = std::clamp(pitchLen, 1, kSeqMaxSteps);
    const int lLen = (lockLen > 0) ? std::clamp(lockLen, 1, kSeqMaxSteps) : pLen;
    const int totalSteps = seqMidiSteps(pitchLen, lockLen);
    const double stepQ = kSeqRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 7))];
    const int baseNote = std::clamp(48 + transposeSt, 12, 96);
    const auto endTick = static_cast<std::uint32_t>(std::max<long long>(1, std::llround(totalSteps * stepQ * kPpq)));

    // The first beat from `from` on by which `place` has come, read with the timing that plays there.
    const auto firstBeat = [&](double from, const auto& place) {
        auto k = timingBeats > 0.0 ? static_cast<std::size_t>(std::max(0.0, from / timingBeats)) : 0u;
        for (k = std::min(k, timing.size() - 1);; ++k) {
            const double at = std::max({from, static_cast<double>(k) * timingBeats, place(timing[k])});
            if (k + 1 >= timing.size() || at < static_cast<double>(k + 1) * timingBeats)
                return at;
        }
    };

    std::vector<hba::core::SmfEvent> events;
    events.reserve(static_cast<std::size_t>(totalSteps) * 4u);
    const auto lockStep = [&](int i) -> const SeqStep& { return pattern.steps[static_cast<std::size_t>(i % lLen)]; };
    const auto ratchets = [&](int i) { return std::clamp<int>(lockStep(i).ratchet, 1, 4); };
    const auto skipped = [&](int i) { // its chance doesn't come up
        const int prob = lockStep(i).prob;
        const std::uint32_t h =
            (static_cast<std::uint32_t>(i) * 2654435761u) ^ (static_cast<std::uint32_t>(i % lLen) * 1597334677u);
        return prob < 100 && static_cast<int>(h % 100u) >= prob;
    };
    const auto noteAt = [&](int i) -> std::optional<std::uint8_t> {
        const auto& pSt = pattern.steps[static_cast<std::size_t>(i % pLen)];
        if (!pSt.active || skipped(i))
            return std::nullopt;
        return static_cast<std::uint8_t>(std::clamp(baseNote + static_cast<int>(pSt.semi), 0, 127));
    };
    // The place `lengths` of a ratchet after ratchet `r` of step `i` starts; ratchet and step may be one past their
    // last.
    const auto after = [&](int i, int r, const auto& lengths) {
        return [&, i, r](const SeqTiming& t) {
            const bool odd = (i & 1) != 0;
            const double swing = std::clamp(t.swing, 0.0, 1.0) * 0.32;
            const double startQ = static_cast<double>(i) * stepQ + (odd ? swing * stepQ : 0.0);
            const double lengthQ = stepQ * (odd ? (1.0 - swing) : (1.0 + swing)) / static_cast<double>(ratchets(i));
            return startQ + (static_cast<double>(r) + lengths(t)) * lengthQ;
        };
    };
    constexpr auto start = [](const SeqTiming&) { return 0.0; };
    constexpr auto gate = [](const SeqTiming& t) { return std::clamp(t.gate, 0.05, 1.0); };
    constexpr auto overlap = [](const SeqTiming&) { return 1.08; }; // tells a synth that plays the file to glide
    const auto tickAt = [&](double beat, std::uint32_t low, std::uint32_t high) {
        return static_cast<std::uint32_t>(std::clamp<long long>(std::llround(beat * kPpq), low, high));
    };
    bool tied = false; // the note before holds on into this one
    for (int i = 0; i < totalSteps; ++i) {
        const auto note = noteAt(i);
        if (!note)
            continue;
        const auto& lSt = lockStep(i);
        const int ratch = ratchets(i);
        const std::uint8_t vel = lSt.accent ? 122u : 94u;
        double onQ = firstBeat(static_cast<double>(i) * stepQ, after(i, 0, start));
        for (int r = 0; r < ratch; ++r) {
            const bool last = r + 1 == ratch;
            const double nextQ = last ? 0.0 : firstBeat(onQ, after(i, r + 1, start));
            const auto tOn = tickAt(onQ, 0, endTick - 1);
            const auto tNext = last ? endTick : tickAt(nextQ, tOn + 1, endTick);
            const bool slides = last && lSt.slide && i + 1 < totalSteps;
            const auto into = slides ? noteAt(i + 1) : std::nullopt;
            // A full gate never closes in a step, so not after its first ratchet either.
            const auto skippedGate = [&](const SeqTiming& t) {
                return gate(t) < 1.0 ? gate(t) : static_cast<double>(ratchets(i + 1));
            };
            // A slide keeps the gate open: from one ratchet to the next, into the next note, and over a step whose
            // chance doesn't come up to where that one's gate would close.
            const double offQ = !lSt.slide                 ? firstBeat(onQ, after(i, r, gate))
                                : !last                    ? nextQ
                                : into                     ? firstBeat(onQ, after(i, r, overlap))
                                : slides && skipped(i + 1) ? firstBeat(onQ, after(i + 1, 0, skippedGate))
                                                           : firstBeat(onQ, after(i, ratch, start));
            if (!tied)
                events.push_back(hba::core::SmfEvent::msg(tOn, 1, 0x90u, *note, vel));
            // Two notes of one pitch can't overlap: the first to end would cut the other short.
            tied = into == note;
            if (!tied)
                events.push_back(hba::core::SmfEvent::msg(tickAt(offQ, tOn + 1, tNext), 0, 0x80u, *note, 0u));
            onQ = nextQ;
        }
    }
    return hba::core::encodeSmf(std::array{hba::core::SmfTrack{"Varactor Pattern", std::move(events)}}, kPpq,
                                std::clamp(bpm, kMinBpm, kMaxBpm), endTick);
}

} // namespace vr
