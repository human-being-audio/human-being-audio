// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pf/preset.h"

#include "pf/legacy.h"
#include "pf/renamed.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace pf {

namespace {
using Json = hba::core::Json;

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

std::optional<float> readValue(const ParamSpec& spec, const Json& value) {
    return hba::core::readParamJson(spec, value, clampValue, kRenamedLabels);
}

Json writeValue(const ParamSpec& spec, float real) {
    Json value = hba::core::writeParamJson(spec, real, clampValue);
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

std::optional<CornerSpec> readCorner(const Json& value) {
    if (!value.is_object()) return std::nullopt;
    CornerSpec out;
    if (value.contains("makeupDb") && value["makeupDb"].is_number())
        out.makeupDb = std::clamp(value["makeupDb"].get<float>(), -24.0f, 12.0f);
    if (!value.contains("stages") || !value["stages"].is_array() || value["stages"].size() != kNumStages)
        return std::nullopt;
    for (std::size_t i = 0; i < kNumStages; ++i) {
        const auto& s = value["stages"][i];
        if (!s.is_array() || s.size() != 4) return std::nullopt;
        for (std::size_t k = 0; k < 4; ++k)
            if (!s[k].is_number())
                return std::nullopt;
        out.stages[i] = {
            std::clamp(s[0].get<float>(), 30.0f, 18500.0f),
            std::clamp(s[1].get<float>(), 0.55f, 45.0f),
            std::clamp(s[2].get<float>(), 30.0f, 19500.0f),
            std::clamp(s[3].get<float>(), 0.55f, 24.0f),
        };
    }
    return out;
}

Json writeCorner(const CornerSpec& corner) {
    Json obj = Json::object();
    obj["makeupDb"] = corner.makeupDb;
    Json stages = Json::array();
    for (const auto& s : corner.stages)
        stages.push_back(Json::array({ s.poleHz, s.poleQ, s.zeroHz, s.zeroQ }));
    obj["stages"] = std::move(stages);
    return obj;
}

std::optional<ImprintData> readImprint(const Json& value) {
    if (!value.is_object())
        return std::nullopt;
    ImprintData out;
    // Multi-corner layout: { "slots": [ null | { makeupDb, stages }, ... ] }
    if (value.contains("slots") && value["slots"].is_array()) {
        const auto& arr = value["slots"];
        for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kNumImprintSlots); ++i) {
            if (arr[i].is_null())
                continue;
            const auto corner = readCorner(arr[i]);
            if (!corner)
                return std::nullopt;
            out.setSlot(static_cast<int>(i), *corner);
        }
        return out;
    }
    // Single-corner layout (written when only slot 0 is set): { "active": bool, "makeupDb": ..., "stages": [...] }
    const bool active = value.contains("active") && value["active"].is_boolean() && value["active"].get<bool>();
    if (!active)
        return out;
    const auto corner = readCorner(value);
    if (!corner)
        return std::nullopt;
    out.setSlot(0, *corner);
    return out;
}

Json writeImprint(const ImprintData& imprint) {
    Json obj = Json::object();
    const bool anyExtra = imprint.slotEnabled(1) || imprint.slotEnabled(2) || imprint.slotEnabled(3);
    if (!anyExtra) {
        // Single-corner layout: the corner's own fields sit beside "active".
        obj["active"] = imprint.slotEnabled(0);
        if (imprint.slotEnabled(0))
            obj.update(writeCorner(imprint.slotCorner(0)));
        return obj;
    }
    Json slots = Json::array();
    for (int i = 0; i < kNumImprintSlots; ++i) {
        if (imprint.slotEnabled(i))
            slots.push_back(writeCorner(imprint.slotCorner(i)));
        else
            slots.push_back(nullptr);
    }
    obj["slots"] = std::move(slots);
    return obj;
}

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept { return id != ParamId::quality; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const Json root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        fail(error, "preset is not a JSON object");
        return std::nullopt;
    }
    // Pole Field 1.1 wrote neither: its own keys at the top, in its own units, so its file is converted.
    if (!root.contains("version") && !root.contains("params"))
        return parseLegacyPreset(json, error);
    if (!root.contains("version") || !root["version"].is_number_integer() ||
        root["version"].get<int>() < kPresetVersion) {
        fail(error, "not a Pole Field preset (1.1's has no \"version\"; 1.2's has \"version\": 2 and \"params\")");
        return std::nullopt;
    }
    Preset preset;
    preset.name = hba::core::jsonStringOr(root, "name", {});
    preset.category = hba::core::jsonStringOr(root, "category", "General");

    if (!root.contains("params") || !root["params"].is_object()) {
        fail(error, "\"params\" must be an object");
        return std::nullopt;
    }
    for (const auto& [key, value] : root["params"].items()) {
        const auto id = findParam(key);
        if (!id)
            continue; // a key another version wrote
        const auto real = readValue(spec(*id), value);
        if (!real) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        preset.params[*id] = *real;
    }

    if (root.contains("modMatrix")) {
        const auto& list = root["modMatrix"];
        if (!list.is_array() || list.size() > static_cast<std::size_t>(kModSlotCount)) {
            fail(error, "\"modMatrix\" must be a list of up to " + std::to_string(kModSlotCount) + " routes");
            return std::nullopt;
        }
        preset.routes = {};
        for (std::size_t slot = 0; slot < list.size(); ++slot) {
            const auto route = readRoute(list[slot], true);
            if (!route) {
                fail(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                return std::nullopt;
            }
            preset.routes[slot] = *route;
        }
        // A preset with its own routes and no names has no macro jobs to name.
        preset.macroNames = {};
    }
    if (root.contains("macroNames")) {
        const auto names = readMacroNames(root["macroNames"]);
        if (!names) {
            fail(error, "\"macroNames\" must be a list of up to eight names");
            return std::nullopt;
        }
        preset.macroNames = *names;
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
        preset.curves[static_cast<std::size_t>(m)] = *curve;
    }
    if (root.contains("imprint")) {
        const auto imp = readImprint(root["imprint"]);
        if (!imp) {
            fail(error, "bad imprint object");
            return std::nullopt;
        }
        preset.imprint = *imp;
    }
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["format"] = "pole-field-preset";
    root["version"] = kPresetVersion;
    root["name"] = preset.name;
    root["category"] = preset.category;
    Json params = Json::object();
    for (const auto& s : kParams)
        if (presetCarries(s.id))
            params[std::string(s.key)] = writeValue(s, preset.params[s.id]);
    root["params"] = std::move(params);
    root["macroNames"] = writeMacroNames(preset.macroNames);
    root["modMatrix"] = writeRoutes(preset.routes, false);
    for (int m = 0; m < kModCount; ++m)
        if (preset.params.choice(modParam(m, ModField::shape)) == static_cast<int>(ModShape::custom))
            root[modCurveKey(m)] = cleanPoints(hba::core::writeCurveJson(preset.curves[static_cast<std::size_t>(m)]));
    if (preset.imprint.hasAny())
        root["imprint"] = writeImprint(preset.imprint);
    return root.dump(4) + "\n";
}

std::optional<ImprintData> parseImprint(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    return value.is_discarded() ? std::nullopt : readImprint(value);
}

std::string serialiseImprint(const ImprintData& imprint) { return writeImprint(imprint).dump(); }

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

} // namespace pf
