#include "tf/preset.h"

#include "tf/renamed.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace tf {

namespace {
using hba::core::Json;

void fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}

int modOfCurveKey(const std::string& key) {
    for (int mod = 0; mod < kModCount; ++mod)
        if (key == modCurveKey(mod))
            return mod;
    return -1;
}

enum class RouteRead : std::uint8_t { ok, retired, invalid };

// `strictMap`: a preset with an unreadable response is rejected; a session keeps the route, straight, so a
// newer build's response never costs an older one the whole route.
RouteRead readRoute(const Json& entry, ModRoute& out, bool strictMap = true) {
    if (!entry.is_object() || !entry.contains("source") || !entry["source"].is_string() || !entry.contains("dest") ||
        !entry["dest"].is_string() || !entry.contains("amount") || !entry["amount"].is_number())
        return RouteRead::invalid;
    const auto source = findModSource(entry["source"].get<std::string>());
    const auto rawDest = entry["dest"].get<std::string>();
    const auto amount = entry["amount"].get<double>();
    if (!source || !std::isfinite(amount))
        return RouteRead::invalid;
    // Tract Form 2.1.4 retired Reach and replaced Morph with the 2D Vocal Field's Morph X.
    if (rawDest == "reach") {
        out = {};
        return RouteRead::retired;
    }
    const std::string_view destKey = (rawDest == "morph") ? std::string_view{"morphX"} : std::string_view{rawDest};
    const auto param = findParam(destKey);
    const auto dest = param ? modDestFor(*param) : std::nullopt;
    if (!dest)
        return RouteRead::invalid;
    // A route without a map (every route before maps) reads its source straight; so does an empty list.
    MapCurve map{};
    if (entry.contains("map") && !(entry["map"].is_array() && entry["map"].empty())) {
        const auto read = hba::core::readMapJson(entry["map"]);
        if (!read && strictMap)
            return RouteRead::invalid;
        if (read)
            map = *read;
    }
    ModSource via = ModSource::off;
    if (entry.contains("via")) {
        if (!entry["via"].is_string()) {
            if (strictMap)
                return RouteRead::invalid;
        } else if (const auto v = findModSource(entry["via"].get<std::string>())) {
            via = *v;
        } else if (strictMap) {
            return RouteRead::invalid;
        }
    }
    out = ModRoute{*source, *dest, static_cast<float>(std::clamp(amount, -1.0, 1.0)), map, via};
    return RouteRead::ok;
}

// The routes in slot order: every slot (the session keeps each route where the player put it), or only
// the active ones (a preset). A route's map and via are written only when present.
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
        if (route.scaled())
            entry["via"] = std::string(modSourceInfo(route.via).name);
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
            std::size_t outSlot = 0;
            for (std::size_t slot = 0; slot < value.size(); ++slot) {
                ModRoute route{};
                const auto status = readRoute(value[slot], route);
                if (status == RouteRead::invalid) {
                    fail(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                    return std::nullopt;
                }
                if (status == RouteRead::ok)
                    preset.routes[outSlot++] = route;
            }
            hasRoutes = true;
            continue;
        }
        // Retired 2.1.4 keys: Reach was replaced by the Hz filter, Morph moved to Morph X.
        if (key == "reach") {
            if (!value.is_number()) {
                fail(error, "bad value for \"reach\"");
                return std::nullopt;
            }
            continue;
        }
        if (key == "morph") {
            if (!root.contains("morphX")) {
                const auto real = hba::core::readParamJson(spec(ParamId::morphX), value, clampToRange, kRenamedLabels);
                if (!real) {
                    fail(error, "bad value for \"morph\"");
                    return std::nullopt;
                }
                preset.params[ParamId::morphX] = *real;
            }
            continue;
        }
        const auto id = findParam(key);
        if (!id) {
            fail(error, "unknown parameter \"" + key + "\"");
            return std::nullopt;
        }
        const auto real = hba::core::readParamJson(spec(*id), value, clampToRange, kRenamedLabels);
        if (!real) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        preset.params[*id] = *real;
    }
    if (hasRoutes && !hasNames)
        preset.macroNames = {};
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["name"] = preset.name;
    root["category"] = preset.category;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        root[std::string(kParams[i].key)] =
            hba::core::writeParamJson(kParams[i], preset.params.values[i], clampToRange);
    // A curve is only part of the sound while its modulator plays it.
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

ModRoutes parseRoutes(std::string_view json) {
    ModRoutes routes{};
    const Json list = Json::parse(json, nullptr, false);
    if (!list.is_array())
        return routes;
    for (std::size_t slot = 0; slot < std::min(list.size(), routes.size()); ++slot) {
        ModRoute route{};
        if (readRoute(list[slot], route, false) == RouteRead::ok)
            routes[slot] = route;
    }
    return routes;
}

std::string serialiseRoutes(const ModRoutes& routes) { return writeRoutes(routes, true).dump(); }
}
