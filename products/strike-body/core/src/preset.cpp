// SPDX-License-Identifier: AGPL-3.0-or-later
#include "sb/preset.h"

#include "sb/performance.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace sb {

namespace {
using hba::core::Json;

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}

int curveOfKey(const std::string& key) {
    for (int c = 0; c < kModCurveCount; ++c)
        if (key == modCurveKey(c))
            return c;
    return -1;
}

std::optional<ModDest> findDest(const std::string& key) {
    if (const auto* s = findParam(key))
        return modDestFor(s->id);
    return std::nullopt;
}
std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }

std::optional<ModRoute> readRoute(const Json& entry, bool strictMap) {
    return hba::core::readRouteJson<ModRoute>(
        entry, [](const std::string& name) { return findModSource(name); }, findDest, strictMap);
}

// ---- Version 2 presets ----------------------------------------------------------------------------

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
        if (const auto read = hba::core::readParamJson(*s, v, clampValue))
            data.params[s->id] = *read;
        else {
            fail(error, "bad value for \"" + key + "\"");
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
    const Json root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        fail(error, "preset is not a JSON object");
        return std::nullopt;
    }
    if (root.contains("params") && root["params"].is_object())
        return parseLegacy(root, root["params"], error);

    PresetData preset;
    for (const auto& [key, value] : root.items()) {
        if (key == "format" || key == "version")
            continue;
        if (key == "name" || key == "category") {
            if (!value.is_string()) {
                fail(error, "\"" + key + "\" must be a string");
                return std::nullopt;
            }
            (key == "name" ? preset.name : preset.category) = value.get<std::string>();
            continue;
        }
        if (const int c = curveOfKey(key); c >= 0) {
            const auto curve = hba::core::readCurveJson(value);
            if (!curve) {
                fail(error, "bad value for \"" + key + "\"");
                return std::nullopt;
            }
            preset.curves[static_cast<std::size_t>(c)] = *curve;
            continue;
        }
        if (key == "macroNames") {
            if (!value.is_array() || value.size() > static_cast<std::size_t>(kMacroCount) ||
                !std::all_of(value.begin(), value.end(), [](const Json& n) { return n.is_string(); })) {
                fail(error, "\"macroNames\" must be a list of up to eight names");
                return std::nullopt;
            }
            preset.macroNames = {};
            for (std::size_t k = 0; k < value.size(); ++k)
                preset.macroNames[k] = value[k].get<std::string>();
            continue;
        }
        if (key == "modMatrix") {
            if (!value.is_array() || value.size() > static_cast<std::size_t>(kModSlotCount)) {
                fail(error, "\"modMatrix\" must be a list of up to " + std::to_string(kModSlotCount) + " routes");
                return std::nullopt;
            }
            preset.routes = {};
            for (std::size_t slot = 0; slot < value.size(); ++slot) {
                const auto route = readRoute(value[slot], true);
                if (!route) {
                    fail(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                    return std::nullopt;
                }
                preset.routes[slot] = *route;
            }
            continue;
        }
        const auto* s = findParam(key);
        if (s == nullptr) {
            fail(error, "unknown parameter \"" + key + "\"");
            return std::nullopt;
        }
        const auto real = hba::core::readParamJson(*s, value, clampValue);
        if (!real) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        preset.params[s->id] = *real;
    }
    return preset;
}

std::string serialisePresetJson(const PresetData& preset) {
    Json root = Json::object();
    root["format"] = "strike-body-preset";
    root["version"] = kPresetVersion;
    root["name"] = preset.name;
    root["category"] = preset.category;
    for (const auto& s : kParams) {
        // Quality and Bypass belong to the session, not the sound.
        if (s.id == ParamId::quality || s.id == ParamId::bypass)
            continue;
        root[std::string(s.key)] = hba::core::writeParamJson(s, preset.params[s.id], clampValue);
    }
    Json names = Json::array();
    for (const auto& name : preset.macroNames)
        names.push_back(name);
    root["macroNames"] = std::move(names);
    root["modMatrix"] = hba::core::writeRoutesJson(preset.routes, false, sourceName, destKey);
    root[modCurveKey(0)] = hba::core::writeCurveJson(preset.curves[0]);
    root[modCurveKey(1)] = hba::core::writeCurveJson(preset.curves[1]);
    if (preset.params.choice(ParamId::lfoShape) == static_cast<int>(hba::dsp::LaneWaveform::custom))
        root[modCurveKey(2)] = hba::core::writeCurveJson(preset.curves[2]);
    return root.dump(4) + "\n";
}

ModRoutes parseRoutes(std::string_view json) {
    ModRoutes routes{};
    const Json list = Json::parse(json, nullptr, false);
    if (!list.is_array())
        return routes;
    for (std::size_t slot = 0; slot < std::min(list.size(), routes.size()); ++slot)
        routes[slot] = readRoute(list[slot], false).value_or(ModRoute{});
    return routes;
}

std::string serialiseRoutes(const ModRoutes& routes) {
    return hba::core::writeRoutesJson(routes, true, sourceName, destKey).dump();
}

std::optional<hba::dsp::Curve> parseCurve(std::string_view json) { return hba::core::parseCurveJson(json); }

std::string serialiseCurve(const hba::dsp::Curve& curve) { return hba::core::serialiseCurveJson(curve); }

} // namespace sb
