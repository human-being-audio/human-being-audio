// SPDX-License-Identifier: GPL-3.0-or-later
// What a player keeps across every session and instance: favourite presets and their own modulation
// shapes. Plain JSON codecs here; the plugin host reads and writes the files (hba/host/user_library.h).
#pragma once

#include <hba/core/preset_json.h>

#include <string>
#include <string_view>
#include <vector>

namespace hba::core {

// A drawn shape the player saved, by name.
struct NamedCurve {
    std::string name;
    hba::dsp::Curve curve;
    bool operator==(const NamedCurve&) const = default;
};

// ["Bass/Coupled Reese", ...]. Anything that is not a string is skipped.
inline std::vector<std::string> parseNameList(std::string_view json) {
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

inline std::string serialiseNameList(const std::vector<std::string>& names) {
    Json root = Json::array();
    for (const auto& n : names)
        root.push_back(n);
    return root.dump(2) + "\n";
}

// {"shapes": [{"name": "Shape 1", "points": [...]}, ...]}. Entries that do not parse are skipped, so one
// bad entry does not lose the rest.
inline std::vector<NamedCurve> parseNamedCurves(std::string_view json) {
    std::vector<NamedCurve> out;
    const Json root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object() || !root.contains("shapes") || !root["shapes"].is_array())
        return out;
    for (const auto& entry : root["shapes"]) {
        if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() || !entry.contains("points"))
            continue;
        if (const auto curve = readCurveJson(entry["points"]))
            out.push_back({entry["name"].get<std::string>(), *curve});
    }
    return out;
}

inline std::string serialiseNamedCurves(const std::vector<NamedCurve>& shapes) {
    Json list = Json::array();
    for (const auto& shape : shapes)
        list.push_back(Json{{"name", shape.name}, {"points", writeCurveJson(shape.curve)}});
    Json root;
    root["shapes"] = std::move(list);
    return root.dump(2) + "\n";
}

} // namespace hba::core
