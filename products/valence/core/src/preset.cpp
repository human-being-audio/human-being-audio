// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/preset.h"
#include "vl/renamed.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <string>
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
    // A preset's matrix is what its file lists: none when it lists none (serialisePreset leaves an empty
    // matrix out), never the init patch's routes.
    preset.modMatrix = ModMatrix{};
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
                // The route's response map, if it has one: absent (every preset before maps) or empty is
                // straight.
                if (const auto it = entry.find("map"); it != entry.end() && !(it->is_array() && it->empty())) {
                    const auto map = hba::core::readMapJson(*it);
                    if (!map) {
                        fail(error, "bad map for modMatrix slot " + std::to_string(slotIdx + 1));
                        return std::nullopt;
                    }
                    slot.map = *map;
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
        const auto real = hba::core::readParamJson(spec(*id), value, clampToRange, kRenamedLabels);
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
        if ((slot.source != ModSource::off && std::abs(slot.amount) > 1.0e-4f) || !slot.map.empty()) {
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
            Json entry{{"source", std::string(modSourceName(slot.source))},
                       {"dest", std::string(modDestName(slot.dest))},
                       {"amount", slot.amount}};
            if (!slot.map.empty())
                entry["map"] = hba::core::writeMapJson(slot.map);
            arr.push_back(std::move(entry));
        }
        root["modMatrix"] = std::move(arr);
    }
    return root.dump(2) + "\n";
}

std::string serialiseMatrixMaps(const ModMatrix& matrix) {
    if (std::all_of(matrix.begin(), matrix.end(), [](const ModSlot& slot) { return slot.map.empty(); }))
        return {};
    Json arr = Json::array();
    for (const auto& slot : matrix)
        arr.push_back(hba::core::writeMapJson(slot.map));
    return arr.dump();
}

void parseMatrixMaps(std::string_view json, ModMatrix& matrix) {
    const Json root = json.empty() ? Json() : Json::parse(json, nullptr, false);
    std::size_t i = 0;
    if (root.is_array()) {
        for (const auto& entry : root) {
            if (i >= matrix.size())
                break;
            matrix[i++].map = hba::core::readMapJson(entry).value_or(hba::dsp::MapCurve{});
        }
    }
    for (; i < matrix.size(); ++i)
        matrix[i].map = {};
}

} // namespace vl
