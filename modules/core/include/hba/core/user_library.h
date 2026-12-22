// SPDX-License-Identifier: GPL-3.0-or-later
// What a player keeps across every session and instance: favourite presets and their own modulation
// shapes. Plain JSON codecs here; the plugin host reads and writes the files (hba/host/user_library.h).
#pragma once

#include <hba/core/preset_json.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hba::core {

// A fingerprint key belongs to a row only until the next scan. Saving over a preset can change
// the sound without changing its name, position or category.
struct PresetScan {
    std::uint64_t revision = 0;
    std::vector<std::optional<std::uint64_t>> printKeys;

    void changed() {
        ++revision;
        printKeys.clear();
    }
};

// A drawn shape the player saved, by name. `quarters` is the cycle length it was made for, in quarter notes
// (16: four bars); 0 when it fits any length.
struct NamedCurve {
    std::string name;
    hba::dsp::Curve curve;
    double quarters = 0.0;
    bool operator==(const NamedCurve&) const = default;
};

// The player's shapes and their favourite shapes, factory ones included ("Gates/Trance", "Yours/Mine").
struct ShapeLibrary {
    std::vector<NamedCurve> shapes;
    std::vector<std::string> favourites;
    bool operator==(const ShapeLibrary&) const = default;
};

// The strings of a JSON array. Anything that is not a string is skipped; anything that is not an array has none.
inline std::vector<std::string> readNameList(const Json& list) {
    std::vector<std::string> out;
    if (!list.is_array())
        return out;
    for (const auto& entry : list) {
        if (entry.is_string())
            out.push_back(entry.get<std::string>());
    }
    return out;
}

// ["Bass/Coupled Reese", ...]. Anything that is not a string is skipped.
inline std::vector<std::string> parseNameList(std::string_view json) {
    return readNameList(Json::parse(json, nullptr, false));
}

inline std::string serialiseNameList(const std::vector<std::string>& names) {
    Json root = Json::array();
    for (const auto& n : names)
        root.push_back(n);
    return root.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

// The favourites' keys ("Category/Name") as the bank names them now: a key a factory preset had before a rename
// is the one it has now, unless a preset in `bank` (each with a `category` and a `name`) has it. A renamed factory
// preset no longer does, so that preset is the player's own, and its star stays on it.
template <typename Bank>
std::vector<std::string> favouritesNow(std::vector<std::string> keys, std::span<const Renamed> renamed,
                                       const Bank& bank) {
    const auto inBank = [&bank](std::string_view key) {
        for (const auto& preset : bank)
            if (key.size() == preset.category.size() + 1 + preset.name.size() && key.starts_with(preset.category) &&
                key[preset.category.size()] == '/' && key.ends_with(preset.name))
                return true;
        return false;
    };
    for (auto& key : keys)
        key = std::string(renamedUnlessOwned(key, renamed, inBank));
    return keys;
}

// {"shapes": [{"name": "Shape 1", "points": [...], "quarters": 16}, ...], "favourites": ["Gates/Trance"]}.
// Entries that do not parse are skipped, so one bad entry does not lose the rest; "quarters" is written only
// when the shape has a length, and "favourites" only when there are some.
inline ShapeLibrary readShapeLibrary(const Json& root) {
    ShapeLibrary out;
    if (root.is_discarded() || !root.is_object())
        return out;
    if (root.contains("shapes") && root["shapes"].is_array()) {
        for (const auto& entry : root["shapes"]) {
            if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() ||
                !entry.contains("points"))
                continue;
            const auto curve = readCurveJson(entry["points"]);
            if (!curve)
                continue;
            double quarters = 0.0;
            if (entry.contains("quarters") && entry["quarters"].is_number()) {
                const double q = entry["quarters"].get<double>();
                quarters = std::isfinite(q) && q > 0.0 && q <= 4096.0 ? q : 0.0;
            }
            out.shapes.push_back({entry["name"].get<std::string>(), *curve, quarters});
        }
    }
    if (root.contains("favourites"))
        out.favourites = readNameList(root["favourites"]);
    return out;
}

inline std::optional<ShapeLibrary> editableShapeLibrary(const Json& root) {
    const auto shapes = root.find("shapes");
    if (shapes == root.end() || !shapes->is_array())
        return std::nullopt;
    auto library = readShapeLibrary(root);
    if (shapes->size() != library.shapes.size())
        return std::nullopt;
    // Display treats a damaged length like an absent legacy length. Saving would erase the original field.
    for (std::size_t i = 0; i < library.shapes.size(); ++i)
        if ((*shapes)[i].contains("quarters") && library.shapes[i].quarters == 0.0)
            return std::nullopt;
    if (const auto stars = root.find("favourites");
        stars != root.end() && (!stars->is_array() || stars->size() != library.favourites.size()))
        return std::nullopt;
    return library;
}

inline ShapeLibrary parseShapeLibrary(std::string_view json) {
    return readShapeLibrary(Json::parse(json, nullptr, false));
}

inline std::string serialiseShapeLibrary(const ShapeLibrary& library) {
    Json list = Json::array();
    for (const auto& shape : library.shapes) {
        Json entry{{"name", shape.name}, {"points", writeCurveJson(shape.curve)}};
        if (shape.quarters > 0.0 && std::isfinite(shape.quarters))
            entry["quarters"] = shape.quarters;
        list.push_back(std::move(entry));
    }
    Json root;
    root["shapes"] = std::move(list);
    if (!library.favourites.empty()) {
        Json favourites = Json::array();
        for (const auto& key : library.favourites)
            favourites.push_back(key);
        root["favourites"] = std::move(favourites);
    }
    return root.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

inline std::vector<NamedCurve> parseNamedCurves(std::string_view json) { return parseShapeLibrary(json).shapes; }

inline std::string serialiseNamedCurves(const std::vector<NamedCurve>& shapes) {
    return serialiseShapeLibrary({shapes, {}});
}

} // namespace hba::core
