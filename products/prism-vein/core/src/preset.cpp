// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/preset.h"

#include "pv/renamed.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace pv {

namespace {
using hba::core::Json;

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}

// A float as the shortest decimal that reads back as the same float: 0.72f is written "0.72".
double cleanFloat(float value) {
    if (!std::isfinite(value))
        return 0.0;
    std::array<char, 32> buf{};
    for (int digits = 1; digits <= 9; ++digits) {
        std::snprintf(buf.data(), buf.size(), "%.*g", digits, static_cast<double>(value));
        if (std::strtof(buf.data(), nullptr) == value)
            break;
    }
    return std::strtod(buf.data(), nullptr);
}

Json cleanPoints(Json points) {
    for (auto& point : points)
        if (point.is_array())
            for (std::size_t i = 0; i < std::min<std::size_t>(3, point.size()); ++i)
                if (point[i].is_number())
                    point[i] = cleanFloat(point[i].get<float>());
    return points;
}

Json writeParam(const ParamSpec& s, float real) {
    Json value = hba::core::writeParamJson(s, real, clampValue);
    if (value.is_number_float())
        return cleanFloat(value.get<float>());
    return value;
}

std::optional<ModDest> findDest(const std::string& key) {
    const auto id = findParam(key);
    return id ? modDestFor(*id) : std::nullopt;
}

std::optional<ModRoute> readRoute(const Json& entry, bool strictMap) {
    return hba::core::readRouteJson<ModRoute>(
        entry, [](const std::string& name) { return findModSource(name); }, findDest, strictMap);
}

Json writeRoutes(const ModRoutes& routes, bool everySlot) {
    Json list = hba::core::writeRoutesJson(
        routes, everySlot, [](ModSource s) { return modSourceInfo(s).name; },
        [](ModDest d) { return spec(modDestInfo(d).param).key; });
    for (auto& entry : list) {
        entry["amount"] = cleanFloat(entry["amount"].get<float>());
        if (entry.contains("map"))
            entry["map"] = cleanPoints(entry["map"]);
    }
    return list;
}

Json writeMacroNames(const MacroNames& names) {
    Json list = Json::array();
    for (const auto& name : names)
        list.push_back(name);
    return list;
}

std::optional<MacroNames> readMacroNames(const Json& value) {
    if (!value.is_array() || value.size() > static_cast<std::size_t>(kMacroCount) ||
        !std::all_of(value.begin(), value.end(), [](const Json& n) { return n.is_string(); }))
        return std::nullopt;
    MacroNames names{};
    for (std::size_t k = 0; k < value.size(); ++k)
        names[k] = value[k].get<std::string>();
    return names;
}

int modOfCurveKey(const std::string& key) {
    for (int m = 0; m < kModCount; ++m)
        if (key == modCurveKey(m))
            return m;
    return -1;
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::latencyMode && id != ParamId::demo;
}

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error) {
    const auto root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        fail(error, "preset is not a JSON object");
        return std::nullopt;
    }
    if (!root.contains("version") || !root["version"].is_number_integer() ||
        root["version"].get<int>() < kPresetVersion) {
        fail(error, "made by Prism Vein 1: its engines and parameters are not this one's");
        return std::nullopt;
    }
    PresetData data;
    data.name = hba::core::jsonStringOr(root, "name", {});
    data.category = hba::core::jsonStringOr(root, "category", "Color");

    if (root.contains("params")) {
        const auto& paramsObj = root["params"];
        if (!paramsObj.is_object()) {
            fail(error, "\"params\" must be an object");
            return std::nullopt;
        }
        for (const auto& [key, val] : paramsObj.items()) {
            const auto id = findParam(key);
            if (!id) {
                fail(error, "unknown parameter \"" + key + "\"");
                return std::nullopt;
            }
            const auto parsed = hba::core::readParamJson(spec(*id), val, clampValue, kRenamedLabels);
            if (!parsed) {
                fail(error, "bad value for \"" + key + "\"");
                return std::nullopt;
            }
            data.params[*id] = *parsed;
        }
    }
    if (root.contains("chords")) {
        const auto chords = parseChordsJson(root["chords"].dump());
        if (!chords) {
            fail(error, "\"chords\" must be up to four lists of note names, root first");
            return std::nullopt;
        }
        data.chords = *chords;
    }
    if (root.contains("modMatrix")) {
        const auto& list = root["modMatrix"];
        if (!list.is_array() || list.size() > static_cast<std::size_t>(kModSlotCount)) {
            fail(error, "\"modMatrix\" must be a list of up to " + std::to_string(kModSlotCount) + " routes");
            return std::nullopt;
        }
        data.routes = {};
        for (std::size_t slot = 0; slot < list.size(); ++slot) {
            const auto route = readRoute(list[slot], true);
            if (!route) {
                fail(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                return std::nullopt;
            }
            data.routes[slot] = *route;
        }
        // A preset with its own routes and no names has no macro jobs to name.
        data.macroNames = {};
    }
    if (root.contains("macroNames")) {
        const auto names = readMacroNames(root["macroNames"]);
        if (!names) {
            fail(error, "\"macroNames\" must be a list of up to eight names");
            return std::nullopt;
        }
        data.macroNames = *names;
    }
    for (const auto& [key, value] : root.items()) {
        const int m = modOfCurveKey(key);
        if (m < 0)
            continue;
        const auto curve = hba::core::readCurveJson(value);
        if (!curve) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        data.curves[static_cast<std::size_t>(m)] = *curve;
    }
    return data;
}

std::string serialisePresetJson(const PresetData& preset) {
    Json root = Json::object();
    root["format"] = "prism-vein-preset";
    root["version"] = kPresetVersion;
    root["name"] = preset.name;
    root["category"] = preset.category;

    Json params = Json::object();
    for (const auto& s : kParamSpecs)
        if (presetCarries(s.id))
            params[std::string(s.key)] = writeParam(s, preset.params[s.id]);
    root["params"] = std::move(params);
    root["chords"] = Json::parse(serialiseChordsJson(preset.chords));
    root["macroNames"] = writeMacroNames(preset.macroNames);
    root["modMatrix"] = writeRoutes(preset.routes, false);
    for (int m = 0; m < kModCount; ++m)
        if (preset.params.choice(modParam(m, ModField::shape)) == static_cast<int>(ModShape::custom))
            root[modCurveKey(m)] = cleanPoints(hba::core::writeCurveJson(preset.curves[static_cast<std::size_t>(m)]));
    return root.dump(4) + "\n";
}

ModRoutes parseRoutes(std::string_view json) {
    ModRoutes routes{};
    const Json list = Json::parse(json, nullptr, false);
    if (!list.is_array())
        return defaultRoutes(); // unreadable: the default routes rather than none
    for (std::size_t slot = 0; slot < std::min(list.size(), routes.size()); ++slot)
        routes[slot] = readRoute(list[slot], false).value_or(ModRoute{});
    return routes;
}

std::string serialiseRoutes(const ModRoutes& routes) { return writeRoutes(routes, true).dump(); }

std::optional<MacroNames> parseMacroNames(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    return value.is_discarded() ? std::nullopt : readMacroNames(value);
}

std::string serialiseMacroNames(const MacroNames& names) { return writeMacroNames(names).dump(); }

std::optional<ModCurves> parseModCurves(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    if (!value.is_object())
        return std::nullopt;
    ModCurves curves = defaultModCurves();
    for (int m = 0; m < kModCount; ++m) {
        const auto it = value.find(modCurveKey(m));
        if (it == value.end())
            continue;
        if (const auto curve = hba::core::readCurveJson(*it))
            curves[static_cast<std::size_t>(m)] = *curve;
    }
    return curves;
}

std::string serialiseModCurves(const ModCurves& curves) {
    Json j = Json::object();
    for (int m = 0; m < kModCount; ++m)
        j[modCurveKey(m)] = hba::core::writeCurveJson(curves[static_cast<std::size_t>(m)]);
    return j.dump();
}

} // namespace pv
