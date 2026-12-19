// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/params.h"

#include <hba/core/param_math.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace cl {

namespace {
std::string lowerTrimmed(std::string_view text) {
    std::string out;
    for (const char ch : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}

bool speedOf(const ParamSpec& s) { return s.key == "motion1Speed" || s.key == "motion2Speed"; }
} // namespace

std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (kParams[i].key == key)
            return static_cast<ParamId>(i);
    }
    return std::nullopt;
}

float clampValue(const ParamSpec& spec, float real) {
    if (spec.kind == ParamKind::toggle && std::isfinite(real))
        return real >= 0.5f ? 1.0f : 0.0f;
    return hba::core::clampParam(real, spec.min, spec.max, spec.def, spec.kind == ParamKind::continuous);
}

float toNormalised(const ParamSpec& spec, float real) {
    const float clamped = clampValue(spec, real);
    return hba::core::toNormalisedLogSkew(clamped, spec.min, spec.max, spec.def, spec.skew,
                                          spec.kind == ParamKind::continuous);
}

float fromNormalised(const ParamSpec& spec, float normalised) {
    const float n = std::clamp(std::isfinite(normalised) ? normalised : 0.0f, 0.0f, 1.0f);
    if (spec.kind == ParamKind::toggle)
        return n >= 0.5f ? 1.0f : 0.0f;
    return hba::core::fromNormalisedLogSkew(n, spec.min, spec.max, spec.def, spec.skew,
                                            spec.kind == ParamKind::continuous);
}

std::string formatValue(const ParamSpec& spec, float real) {
    const float v = clampValue(spec, real);
    if (spec.kind != ParamKind::continuous && !spec.choices.empty()) {
        const auto idx = static_cast<std::size_t>(
            std::clamp(static_cast<int>(v + 0.5f), 0, static_cast<int>(spec.choices.size()) - 1));
        return std::string(spec.choices[idx]);
    }
    // A Motion speed plays the nearest musical step, and reads as it.
    if (speedOf(spec))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    return hba::core::formatValueText(hba::core::withoutRoundTripNoise(static_cast<double>(v),
                                                                       static_cast<double>(spec.min),
                                                                       static_cast<double>(spec.max)),
                                      spec.style());
}

std::optional<float> parseValue(const ParamSpec& spec, std::string_view text) {
    if (spec.kind != ParamKind::continuous) {
        const std::string t = lowerTrimmed(text);
        for (std::size_t i = 0; i < spec.choices.size(); ++i)
            if (lowerTrimmed(spec.choices[i]) == t)
                return static_cast<float>(i);
        if (spec.kind == ParamKind::toggle) {
            if (t == "on" || t == "1" || t == "true" || t == "yes")
                return 1.0f;
            if (t == "off" || t == "0" || t == "false" || t == "no")
                return 0.0f;
        }
        return std::nullopt;
    }
    const std::optional<double> value =
        speedOf(spec) ? hba::dsp::parseLaneSpeed(text) : hba::core::parseValueText(text, spec.style());
    if (!value || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(spec, static_cast<float>(*value));
}

void writeVoice(Params& p, int lane, const kit::Voice& v) {
    const auto put = [&p, lane](kit::Field f, double value) {
        const ParamId id = voiceParam(lane, f);
        p[id] = clampValue(spec(id), static_cast<float>(value));
    };
    put(kit::Field::engine, static_cast<double>(v.engine));
    put(kit::Field::pitch, v.pitchHz);
    put(kit::Field::decay, v.decayMs);
    put(kit::Field::level, v.levelDb);
    put(kit::Field::character, v.character);
    put(kit::Field::toneA, v.toneA);
    put(kit::Field::toneB, v.toneB);
    put(kit::Field::sweep, v.sweepSt);
    put(kit::Field::sweepTime, v.sweepMs);
    put(kit::Field::pan, v.pan);
    put(kit::Field::filter, v.filter ? 1.0 : 0.0);
}

} // namespace cl
