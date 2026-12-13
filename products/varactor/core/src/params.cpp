// SPDX-License-Identifier: AGPL-3.0-or-later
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
    return id == ParamId::mod1Speed || id == ParamId::mod2Speed || id == ParamId::mod3Speed ||
           id == ParamId::mod4Speed;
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

std::vector<std::uint8_t> buildSeqMidiBytes(const SeqPattern& pattern, int pitchLen, int transposeSt, int rateIdx,
                                            float gateFrac, float swingFrac, double bpm, int lockLen) {
    constexpr std::uint16_t kPpq = 480u;
    const int pLen = std::clamp(pitchLen, 1, kSeqMaxSteps);
    const int lLen = (lockLen > 0) ? std::clamp(lockLen, 1, kSeqMaxSteps) : pLen;
    // Unroll polymetric pitch x lock loop up to 64 steps (capped so MIDI clips stay crisp and musical).
    const int g = std::gcd(pLen, lLen);
    const int totalSteps = std::min(64, (pLen / std::max(1, g)) * lLen);
    const double stepQ = kSeqRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 7))];
    const double gate = std::clamp(static_cast<double>(gateFrac), 0.05, 1.0);
    const double swing = std::clamp(static_cast<double>(swingFrac), 0.0, 1.0) * 0.32;
    const int baseNote = std::clamp(48 + transposeSt, 12, 96);
    const auto endTick = static_cast<std::uint32_t>(std::max<long long>(1, std::llround(totalSteps * stepQ * kPpq)));

    std::vector<hba::core::SmfEvent> events;
    events.reserve(static_cast<std::size_t>(totalSteps) * 4u);
    for (int i = 0; i < totalSteps; ++i) {
        const int pIdx = i % pLen;
        const int lIdx = i % lLen;
        const auto& pSt = pattern.steps[static_cast<std::size_t>(pIdx)];
        const auto& lSt = pattern.steps[static_cast<std::size_t>(lIdx)];
        if (!pSt.active)
            continue;
        if (lSt.prob < 100) {
            const std::uint32_t h = (static_cast<std::uint32_t>(i) * 2654435761u) ^
                                    (static_cast<std::uint32_t>(lIdx) * 1597334677u);
            if (static_cast<int>(h % 100u) >= static_cast<int>(lSt.prob))
                continue;
        }
        const bool odd = (i & 1) != 0;
        const double startQ = static_cast<double>(i) * stepQ + (odd ? swing * stepQ : 0.0);
        const double stepSpanQ = stepQ * (odd ? (1.0 - swing) : (1.0 + swing));
        const int ratch = std::clamp<int>(lSt.ratchet, 1, 4);
        const double subStepQ = stepSpanQ / static_cast<double>(ratch);
        const auto midiNote = static_cast<std::uint8_t>(std::clamp(baseNote + static_cast<int>(pSt.semi), 0, 127));
        const std::uint8_t vel = lSt.accent ? 122u : 94u;
        for (int r = 0; r < ratch; ++r) {
            const bool slideTail = lSt.slide && (r == ratch - 1);
            const double durQ = slideTail ? (subStepQ * 1.08)
                                          : std::max(0.03, subStepQ * (ratch > 1 ? std::min(gate, 0.90) : gate));
            const auto tOn = static_cast<std::uint32_t>(
                std::clamp<long long>(std::llround((startQ + static_cast<double>(r) * subStepQ) * kPpq), 0, endTick - 1));
            const auto nextSubTick = (r + 1 < ratch)
                                         ? static_cast<std::uint32_t>(std::clamp<long long>(
                                               std::llround((startQ + static_cast<double>(r + 1) * subStepQ) * kPpq),
                                               tOn + 1, endTick))
                                         : endTick;
            const auto tOff = static_cast<std::uint32_t>(std::clamp<long long>(
                std::llround((startQ + static_cast<double>(r) * subStepQ + durQ) * kPpq), tOn + 1, nextSubTick));
            events.push_back(hba::core::SmfEvent::msg(tOn, 1, 0x90u, midiNote, vel));
            events.push_back(hba::core::SmfEvent::msg(tOff, 0, 0x80u, midiNote, 0u));
        }
    }
    return hba::core::encodeSmf(std::array{hba::core::SmfTrack{"Varactor Pattern", std::move(events)}}, kPpq,
                                std::clamp(bpm, 30.0, 300.0), endTick);
}

} // namespace vr
