#include "tf/preset.h"

#include "tf/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace tf {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = tf::kParams;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;

    static std::optional<ParamId> findParam(std::string_view key) { return tf::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = tf::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    // A curve is only part of the sound while its modulator plays it.
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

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

} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(mod + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;

    Preset preset;
    for (const auto& [key, value] : root->items()) {
        if (key == "modMatrix") {
            if (!value.is_array() || value.size() > static_cast<std::size_t>(kModSlotCount)) {
                hba::core::setPresetError(error, "\"modMatrix\" must be a list of up to " +
                                                     std::to_string(kModSlotCount) + " routes");
                return std::nullopt;
            }
            preset.routes = {};
            std::size_t outSlot = 0;
            for (std::size_t slot = 0; slot < value.size(); ++slot) {
                ModRoute route{};
                const auto status = readRoute(value[slot], route);
                if (status == RouteRead::invalid) {
                    hba::core::setPresetError(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                    return std::nullopt;
                }
                if (status == RouteRead::ok)
                    preset.routes[outSlot++] = route;
            }
            continue;
        }
        // Retired 2.1.4 keys: Reach was replaced by the Hz filter, Morph moved to Morph X.
        if (key == "reach") {
            if (!value.is_number()) {
                hba::core::setPresetError(error, "bad value for \"reach\"");
                return std::nullopt;
            }
            continue;
        }
        if (key == "morph") {
            if (!root->contains("morphX")) {
                const auto real = Codec::readValue(spec(ParamId::morphX), value);
                if (!real) {
                    hba::core::setPresetError(error, "bad value for \"morph\"");
                    return std::nullopt;
                }
                preset.params[ParamId::morphX] = *real;
            }
            continue;
        }
        if (!Codec::readFlat(key, value, preset, error))
            return std::nullopt;
    }
    if (root->contains("modMatrix") && !root->contains("macroNames"))
        preset.macroNames = {};
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["name"] = preset.name;
    root["category"] = preset.category;
    Codec::writeParams(root, preset.params);
    Codec::writeCurves(root, preset);
    Codec::writeMatrix(root, preset);
    return Codec::dump(root);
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

std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

} // namespace tf
