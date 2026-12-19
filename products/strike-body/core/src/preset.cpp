// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sb/preset.h"

#include "sb/performance.h"
#include "sb/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace sb {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = sb::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::refused;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;

    // Quality and Bypass belong to the session, not the sound.
    static bool carries(ParamId id) { return id != ParamId::quality && id != ParamId::bypass; }
    static std::optional<ParamId> findParam(std::string_view key) {
        const auto* s = sb::findParam(key);
        return s != nullptr ? std::optional<ParamId>(s->id) : std::nullopt;
    }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto* s = sb::findParam(key);
        return s != nullptr ? modDestFor(s->id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int curve) { return modCurveKey(curve); }
    // The envelopes' curves always shape them; the LFO's only when it plays it.
    static bool playsCurve(const Params& params, int curve) {
        return curve < 2 || params.choice(ParamId::lfoShape) == static_cast<int>(hba::dsp::LaneWaveform::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

// Stored 0..100 then; 0..1 now.
constexpr std::array<std::string_view, 19> kLegacyPercent{
    "pitchCurve",  "bodyFm",       "bodyLevel", "shellTension", "strikePos", "shellStretch", "shellDamp",
    "shellSpread", "shellLevel",   "wireBuzz",  "clickAmt",     "wireDuck",  "wireWidth",    "wireLevel",
    "humanize",    "disperserAmt", "drive",     "scoopAmt",     "roomAmt"};
// The built-in macros, now performance parameters (0..100 then).
constexpr std::array<std::pair<std::string_view, ParamId>, 4> kLegacyMacros{{{"macroPunch", ParamId::punch},
                                                                             {"macroTight", ParamId::tight},
                                                                             {"macroMetal", ParamId::metal},
                                                                             {"macroSmack", ParamId::smack}}};
// Choice labels renamed.
constexpr std::array<std::pair<std::string_view, std::string_view>, 3> kLegacyLabels{
    {{"Kit Map", "Kit"}, {"Poly 4x", "Poly 4"}, {"Mono Cut", "Mono"}}};

// A version 2 preset's parameters, as the engine of that version played them, in today's parameters.
std::optional<PresetData> parseLegacy(const Json& root, const Json& params, std::string* error) {
    PresetData data;
    data.name = hba::core::jsonStringOr(root, "name", {});
    data.category = hba::core::jsonStringOr(root, "category", "Snare");
    double legacyCurve = 55.0; // the old default, for the drop's time
    for (const auto& [key, value] : params.items()) {
        const auto macro =
            std::find_if(kLegacyMacros.begin(), kLegacyMacros.end(), [&key](const auto& m) { return m.first == key; });
        if (macro != kLegacyMacros.end()) {
            if (value.is_number())
                data.params[macro->second] = clampValue(spec(macro->second), value.get<float>() * 0.01f);
            continue;
        }
        const auto* s = findParam(key);
        if (s == nullptr || s->id == ParamId::quality || s->id == ParamId::bypass)
            continue;
        Json v = value;
        if (v.is_string())
            for (const auto& [from, to] : kLegacyLabels)
                if (v.get<std::string>() == from)
                    v = std::string(to);
        if (v.is_number() && s->kind == ParamKind::continuous) {
            const double old = v.get<double>();
            if (std::find(kLegacyPercent.begin(), kLegacyPercent.end(), key) != kLegacyPercent.end())
                v = old * 0.01;
            else if (s->id == ParamId::bodyDecay || s->id == ParamId::shellDecay || s->id == ParamId::wireDecay ||
                     s->id == ParamId::wireDuckMs)
                v = old * kLn1000; // a time constant then; the -60 dB point now
            if (s->id == ParamId::pitchCurve)
                legacyCurve = old;
        }
        if (const auto read = hba::core::readParamJson(*s, v, clampValue, kRenamedLabels))
            data.params[s->id] = *read;
        else {
            hba::core::setPresetError(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
    }
    // The drop's time constant then, its curve steepening an exponential; now an exponential is the curve's
    // middle and Drop Time is its -60 dB point.
    data.params[ParamId::pitchCurve] = 0.5f;
    if (params.contains("pitchTime") && params["pitchTime"].is_number()) {
        const double tau = params["pitchTime"].get<double>();
        data.params[ParamId::pitchTime] =
            clampValue(spec(ParamId::pitchTime),
                       static_cast<float>(perf::legacyDropTimeMs(tau, std::clamp(legacyCurve * 0.01, 0.0, 1.0))));
    }
    return data;
}
} // namespace

std::string modCurveKey(int curve) {
    static constexpr std::array<std::string_view, kModCurveCount> kKeys{"env1Curve", "env2Curve", "lfoCurve"};
    return std::string(kKeys[static_cast<std::size_t>(std::clamp(curve, 0, kModCurveCount - 1))]);
}

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (root->contains("params") && (*root)["params"].is_object())
        return parseLegacy(*root, (*root)["params"], error);

    PresetData preset;
    for (const auto& [key, value] : root->items())
        if (key != "format" && key != "version" && !Codec::readFlat(key, value, preset, error))
            return std::nullopt;
    return preset;
}

std::string serialisePresetJson(const PresetData& preset) {
    Json root = Json::object();
    root["format"] = "strike-body-preset";
    root["version"] = kPresetVersion;
    root["name"] = preset.name;
    root["category"] = preset.category;
    Codec::writeParams(root, preset.params);
    Codec::writeMatrix(root, preset);
    Codec::writeCurves(root, preset);
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

std::optional<hba::dsp::Curve> parseCurve(std::string_view json) { return hba::core::parseCurveJson(json); }

std::string serialiseCurve(const hba::dsp::Curve& curve) { return hba::core::serialiseCurveJson(curve); }

} // namespace sb
