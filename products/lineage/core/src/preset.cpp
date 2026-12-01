// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ln/preset.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ln {

namespace {
using hba::core::Json;

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}

int modOfCurveKey(const std::string& key) {
    for (int mod = 0; mod < kModCount; ++mod)
        if (key == modCurveKey(mod))
            return mod;
    return -1;
}

std::optional<ModRoute> readRoute(const Json& entry, bool strictMap = true) {
    if (!entry.is_object() || !entry.contains("source") || !entry["source"].is_string() || !entry.contains("dest") ||
        !entry["dest"].is_string() || !entry.contains("amount") || !entry["amount"].is_number())
        return std::nullopt;
    const auto source = findModSource(entry["source"].get<std::string>());
    const auto param = findParam(entry["dest"].get<std::string>());
    const auto dest = param ? modDestFor(*param) : std::nullopt;
    const auto amount = entry["amount"].get<double>();
    if (!source || !dest || !std::isfinite(amount))
        return std::nullopt;
    MapCurve map{};
    if (entry.contains("map") && !(entry["map"].is_array() && entry["map"].empty())) {
        const auto read = hba::core::readMapJson(entry["map"]);
        if (!read && strictMap)
            return std::nullopt;
        if (read)
            map = *read;
    }
    return ModRoute{*source, *dest, static_cast<float>(std::clamp(amount, -1.0, 1.0)), map};
}

Json writeRoutes(const ModRoutes& routes, bool everySlot) {
    Json list = Json::array();
    for (const auto& route : routes) {
        if (!everySlot && !route.active())
            continue;
        Json entry{{"source", std::string(modSourceInfo(route.source).name)},
                   {"dest", std::string(spec(modDestInfo(route.dest).param).key)},
                   {"amount", route.amount}};
        if (!route.map.empty())
            entry["map"] = hba::core::writeMapJson(route.map);
        list.push_back(std::move(entry));
    }
    return list;
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(mod + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const Json root = Json::parse(json, nullptr, false);
    if (!root.is_object()) {
        fail(error, "preset is not a JSON object");
        return std::nullopt;
    }

    Preset preset;
    bool hasRoutes = false, hasNames = false;
    for (const auto& [key, value] : root.items()) {
        if (key == "name" || key == "category") {
            if (!value.is_string()) {
                fail(error, "\"" + key + "\" must be a string");
                return std::nullopt;
            }
            (key == "name" ? preset.name : preset.category) = value.get<std::string>();
            continue;
        }
        if (key == "autoPrint") {
            if (!value.is_boolean()) {
                fail(error, "\"autoPrint\" must be a boolean");
                return std::nullopt;
            }
            preset.autoPrint = value.get<bool>();
            continue;
        }
        if (key == "printRoot") {
            if (!value.is_number_integer()) {
                fail(error, "\"printRoot\" must be an integer MIDI note");
                return std::nullopt;
            }
            preset.printRoot = std::clamp(value.get<int>(), 12, 84);
            continue;
        }
        if (key == "printStacks") {
            if (!value.is_number_integer()) {
                fail(error, "\"printStacks\" must be an integer");
                return std::nullopt;
            }
            preset.printStacks = std::clamp(value.get<int>(), 0, 2);
            continue;
        }
        if (const int mod = modOfCurveKey(key); mod >= 0) {
            const auto curve = hba::core::readCurveJson(value);
            if (!curve) {
                fail(error, "bad value for \"" + key + "\"");
                return std::nullopt;
            }
            preset.curves[static_cast<std::size_t>(mod)] = *curve;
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
            hasNames = true;
            continue;
        }
        if (key == "modMatrix") {
            if (!value.is_array() || value.size() > static_cast<std::size_t>(kModSlotCount)) {
                fail(error, "\"modMatrix\" must be a list of up to " + std::to_string(kModSlotCount) + " routes");
                return std::nullopt;
            }
            preset.routes = {};
            for (std::size_t slot = 0; slot < value.size(); ++slot) {
                const auto route = readRoute(value[slot]);
                if (!route) {
                    fail(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                    return std::nullopt;
                }
                preset.routes[slot] = *route;
            }
            hasRoutes = true;
            continue;
        }
        const auto id = findParam(key);
        if (!id) {
            fail(error, "unknown parameter \"" + key + "\"");
            return std::nullopt;
        }
        const auto real = hba::core::readParamJson(spec(*id), value, clampToRange);
        if (!real) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        preset.params[*id] = *real;
    }
    if (hasRoutes && !hasNames)
        preset.macroNames = {};
    if (preset.params[ParamId::genMix] > 0.01f)
        preset.autoPrint = true;
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["name"] = preset.name;
    root["category"] = preset.category;
    if (preset.autoPrint || preset.params[ParamId::genMix] > 0.01f)
        root["autoPrint"] = true;
    if (preset.printRoot != kDefaultPrintRoot)
        root["printRoot"] = preset.printRoot;
    if (preset.printStacks > 0)
        root["printStacks"] = preset.printStacks;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        root[std::string(kParams[i].key)] =
            hba::core::writeParamJson(kParams[i], preset.params.values[i], clampToRange);
    for (int mod = 0; mod < kModCount; ++mod)
        if (preset.params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom))
            root[modCurveKey(mod)] = hba::core::writeCurveJson(preset.curves[static_cast<std::size_t>(mod)]);
    Json names = Json::array();
    for (const auto& name : preset.macroNames)
        names.push_back(name);
    root["macroNames"] = std::move(names);
    root["modMatrix"] = writeRoutes(preset.routes, false);
    return root.dump(2) + "\n";
}

std::optional<Curve> parseCurve(std::string_view json) { return hba::core::parseCurveJson(json); }
std::string serialiseCurve(const Curve& curve) { return hba::core::serialiseCurveJson(curve); }

ModRoutes parseRoutes(std::string_view json) {
    ModRoutes routes{};
    const Json list = Json::parse(json, nullptr, false);
    if (!list.is_array())
        return routes;
    for (std::size_t slot = 0; slot < std::min(list.size(), routes.size()); ++slot)
        routes[slot] = readRoute(list[slot], false).value_or(ModRoute{});
    return routes;
}

std::string serialiseRoutes(const ModRoutes& routes) { return writeRoutes(routes, true).dump(); }

} // namespace ln
