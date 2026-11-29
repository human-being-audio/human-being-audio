// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/preset.h"

#include <hba/core/preset_json.h>

#include <string_view>

namespace pv {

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
        if (key == "chordMask") {
            if (!value.is_number_integer()) {
                fail(error, "\"chordMask\" must be an integer");
                return std::nullopt;
            }
            const auto masked = static_cast<std::uint16_t>(value.get<std::int64_t>() & 0x0FFF);
            preset.chordMask = masked != 0u ? masked : kDefaultChordMask;
            continue;
        }
        if (const int lane = hba::core::laneOfCurveKey(key, kLaneCount); lane >= 0) {
            const auto curve = hba::core::readCurveJson(value);
            if (!curve) {
                fail(error, "bad value for \"" + key + "\"");
                return std::nullopt;
            }
            preset.curves[static_cast<std::size_t>(lane)] = *curve;
            continue;
        }
        const auto id = findParam(key);
        if (!id) {
            fail(error, "unknown parameter \"" + key + "\"");
            return std::nullopt;
        }
        const auto real = hba::core::readParamJson(spec(*id), value, clampParam);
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
    const auto mask = static_cast<std::uint16_t>(preset.chordMask & 0x0FFFu);
    root["chordMask"] = static_cast<int>(mask != 0u ? mask : kDefaultChordMask);
    for (const auto& s : kParamSpecs)
        root[std::string(s.key)] = hba::core::writeParamJson(s, preset.params[s.id], clampParam);
    for (int lane = 0; lane < kLaneCount; ++lane) {
        if (preset.params.choice(laneParam(lane, LaneField::shape)) == static_cast<int>(LaneShape::custom))
            root[hba::core::curveKey(lane)] = hba::core::writeCurveJson(preset.curves[static_cast<std::size_t>(lane)]);
    }
    return root.dump(2) + "\n";
}

} // namespace pv
