// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/preset.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <string_view>

namespace vl {

namespace {
using Json = hba::core::Json;

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}
} // namespace

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const Json root = Json::parse(json, nullptr, false);
    if (!root.is_object()) {
        fail(error, "preset is not a JSON object");
        return std::nullopt;
    }

    Preset preset;
    for (const auto& [key, value] : root.items()) {
        if (key == "name" || key == "category") {
            if (!value.is_string()) {
                fail(error, "\"" + key + "\" must be a string");
                return std::nullopt;
            }
            (key == "name" ? preset.name : preset.category) = value.get<std::string>();
            continue;
        }
        const int curveLane = hba::core::laneOfCurveKey(key, kLfoLaneCount);
        if (curveLane >= 0) {
            const auto parsed = hba::core::readCurveJson(value);
            if (!parsed) {
                fail(error, "bad curve for \"" + key + "\"");
                return std::nullopt;
            }
            preset.curves[static_cast<std::size_t>(curveLane)] = *parsed;
            continue;
        }
        if (key == "macroNames") {
            if (!value.is_array()) {
                fail(error, "\"macroNames\" must be an array");
                return std::nullopt;
            }
            std::size_t k = 0;
            for (const auto& entry : value) {
                if (k >= preset.macroNames.size())
                    break;
                preset.macroNames[k++] = entry.is_string() ? entry.get<std::string>() : std::string();
            }
            continue;
        }
        if (key == "modMatrix") {
            if (!value.is_array()) {
                fail(error, "\"modMatrix\" must be an array");
                return std::nullopt;
            }
            std::size_t slotIdx = 0;
            for (const auto& entry : value) {
                if (slotIdx >= static_cast<std::size_t>(kModSlotCount))
                    break;
                if (!entry.is_object())
                    continue;
                ModSlot slot{};
                if (entry.contains("source") && entry["source"].is_string()) {
                    if (const auto s = findModSource(entry["source"].get<std::string>()))
                        slot.source = *s;
                }
                if (entry.contains("dest") && entry["dest"].is_string()) {
                    if (const auto d = findModDest(entry["dest"].get<std::string>()))
                        slot.dest = *d;
                }
                if (entry.contains("amount") && entry["amount"].is_number()) {
                    const float a = entry["amount"].get<float>();
                    slot.amount = std::isfinite(a) ? std::clamp(a, -1.0f, 1.0f) : 0.0f;
                }
                preset.modMatrix[slotIdx++] = slot;
            }
            continue;
        }
        const auto id = findParam(key);
        if (!id) {
            fail(error, "unknown parameter \"" + key + "\"");
            return std::nullopt;
        }
        // Back-compat: v1.0/v1.1 JSON presets stored vintageAir (the Character choice) as a boolean toggle.
        if (*id == ParamId::vintageAir && value.is_boolean()) {
            preset.params[*id] = value.get<bool>() ? 1.0f : 0.0f;
            continue;
        }
        const auto real = hba::core::readParamJson(spec(*id), value, clampToRange);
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
    root["name"] = preset.name;
    root["category"] = preset.category;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        root[std::string(kParams[i].key)] =
            hba::core::writeParamJson(kParams[i], preset.params.values[i], clampToRange);
    const auto defaults = defaultLfoCurves();
    for (int lane = 0; lane < kLfoLaneCount; ++lane) {
        const auto idx = static_cast<std::size_t>(lane);
        if (!(preset.curves[idx] == defaults[idx]))
            root[hba::core::curveKey(lane)] = hba::core::writeCurveJson(preset.curves[idx]);
    }
    bool hasMatrix = false;
    for (const auto& slot : preset.modMatrix) {
        if (slot.source != ModSource::off && std::abs(slot.amount) > 1.0e-4f) {
            hasMatrix = true;
            break;
        }
    }
    if (std::any_of(preset.macroNames.begin(), preset.macroNames.end(), [](const auto& n) { return !n.empty(); })) {
        Json names = Json::array();
        for (const auto& n : preset.macroNames)
            names.push_back(n);
        root["macroNames"] = std::move(names);
    }
    if (hasMatrix) {
        Json arr = Json::array();
        for (const auto& slot : preset.modMatrix) {
            arr.push_back(Json{{"source", std::string(modSourceName(slot.source))},
                               {"dest", std::string(modDestName(slot.dest))},
                               {"amount", slot.amount}});
        }
        root["modMatrix"] = std::move(arr);
    }
    return root.dump(2) + "\n";
}

std::vector<std::string> parseNameList(std::string_view json) {
    std::vector<std::string> out;
    const Json root = Json::parse(json, nullptr, false);
    if (!root.is_array())
        return out;
    for (const auto& entry : root) {
        if (entry.is_string())
            out.push_back(entry.get<std::string>());
    }
    return out;
}

std::string serialiseNameList(const std::vector<std::string>& names) {
    Json root = Json::array();
    for (const auto& n : names)
        root.push_back(n);
    return root.dump(2) + "\n";
}

std::vector<CurveShape> parseCurveShapes(std::string_view json) {
    std::vector<CurveShape> out;
    const Json root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object() || !root.contains("shapes") || !root["shapes"].is_array())
        return out;
    for (const auto& entry : root["shapes"]) {
        if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() || !entry.contains("points"))
            continue;
        if (const auto curve = hba::core::readCurveJson(entry["points"]))
            out.push_back({entry["name"].get<std::string>(), *curve});
    }
    return out;
}

std::string serialiseCurveShapes(const std::vector<CurveShape>& shapes) {
    Json list = Json::array();
    for (const auto& shape : shapes)
        list.push_back(Json{{"name", shape.name}, {"points", hba::core::writeCurveJson(shape.curve)}});
    Json root;
    root["shapes"] = std::move(list);
    return root.dump(2) + "\n";
}

} // namespace vl
