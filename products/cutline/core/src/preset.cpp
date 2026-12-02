// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cl/preset.h"

#include "cl/groove_json.h"
#include "groove_json_detail.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace cl {

namespace {
using Json = hba::core::Json;

std::optional<float> readValue(const ParamSpec& spec, const Json& value) {
    return hba::core::readParamJson(spec, value, clampToRange);
}

Json writeValue(const ParamSpec& spec, float real) { return hba::core::writeParamJson(spec, real, clampToRange); }

int motionOfCurveKey(const std::string& key) {
    for (int m = 0; m < kMotionCount; ++m)
        if (key == motionCurveKey(m))
            return m;
    return -1;
}

std::optional<ModRoute> readRoute(const Json& entry, bool strictMap) {
    return hba::core::readRouteJson<ModRoute>(
        entry, [](const std::string& name) { return findModSource(name); },
        [](const std::string& key) { return findDest(key); }, strictMap);
}

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}
} // namespace

std::string motionCurveKey(int motion) { return "motion" + std::to_string(motion + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const Json root = Json::parse(json, nullptr, false);
    if (!root.is_object()) {
        fail(error, "preset is not a JSON object");
        return std::nullopt;
    }
    const auto format = root.find("format");
    if (format == root.end() || !format->is_number_integer() || format->get<int>() < kGrooveFormat) {
        fail(error, std::string(kOldFormatError));
        return std::nullopt;
    }

    Preset preset;
    for (const auto& [key, value] : root.items()) {
        if (key == "format")
            continue;
        if (key == "name" || key == "category") {
            if (!value.is_string()) {
                fail(error, "\"" + key + "\" must be a string");
                return std::nullopt;
            }
            (key == "name" ? preset.name : preset.category) = value.get<std::string>();
            continue;
        }
        if (key == "bank") {
            const auto bank = detail::readGrooveBank(value, error);
            if (!bank)
                return std::nullopt;
            preset.bank = *bank;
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
        if (const int m = motionOfCurveKey(key); m >= 0) {
            const auto curve = hba::core::readCurveJson(value);
            if (!curve) {
                fail(error, "bad value for \"" + key + "\"");
                return std::nullopt;
            }
            preset.curves[static_cast<std::size_t>(m)] = *curve;
            continue;
        }
        const auto id = findParam(key);
        if (!id) {
            fail(error, "unknown parameter \"" + key + "\"");
            return std::nullopt;
        }
        const auto real = readValue(spec(*id), value);
        if (!real) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        preset.params[*id] = *real;
    }
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["format"] = kGrooveFormat;
    if (!preset.name.empty())
        root["name"] = preset.name;
    if (!preset.category.empty())
        root["category"] = preset.category;
    const Params defaults;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (preset.params.values[i] != defaults.values[i])
            root[std::string(kParams[i].key)] = writeValue(kParams[i], preset.params.values[i]);
    }
    if (std::any_of(preset.macroNames.begin(), preset.macroNames.end(), [](const auto& n) { return !n.empty(); })) {
        Json names = Json::array();
        for (const auto& name : preset.macroNames)
            names.push_back(name);
        root["macroNames"] = std::move(names);
    }
    if (std::any_of(preset.routes.begin(), preset.routes.end(), [](const ModRoute& r) { return r.active(); }))
        root["modMatrix"] = hba::core::writeRoutesJson(preset.routes, false, sourceName, destKey);
    const MotionCurves defaultCurves = defaultMotionCurves();
    for (int m = 0; m < kMotionCount; ++m) {
        const auto idx = static_cast<std::size_t>(m);
        if (!(preset.curves[idx] == defaultCurves[idx]))
            root[motionCurveKey(m)] = hba::core::writeCurveJson(preset.curves[idx]);
    }
    root["bank"] = detail::writeGrooveBank(preset.bank);
    return root.dump(2) + "\n";
}

std::optional<Curve> parseCurve(std::string_view json) {
    const Json root = Json::parse(json, nullptr, false);
    return hba::core::readCurveJson(root);
}

std::string serialiseCurve(const Curve& curve) { return hba::core::writeCurveJson(curve).dump(); }

std::string serialiseRoutes(const ModRoutes& routes) {
    return hba::core::writeRoutesJson(routes, true, sourceName, destKey).dump();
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

} // namespace cl
