// SPDX-License-Identifier: GPL-3.0-or-later
// A product's presets and session state as JSON (on preset_json.h): parameter values, the modulation matrix's
// routes, the macros' names and the Motion modulators' drawn curves. A product keeps its own file layout,
// either the studio layout (`parse`, `write`, `serialise`):
//   {"format"?, "version", "name", "category", "params": {key: value, ...}, "macroNames", "modMatrix",
//    "mod1Curve".. for each modulator that plays its drawn curve}
// or one it composes from the parts below (a flat one reads its keys with `readFlat`). What differs between
// products' files is declared in `Traits`, and a file's bytes depend on nothing else:
//
//   struct Traits {
//       static constexpr const auto& kParams = ...;   the parameter table, in ParamId order
//       static constexpr int kIndent = 4;             a preset file's indent
//       static constexpr Floats kFloats = ...;        how a number is written
//       static constexpr Via kVia = ...;              what a route's second source does
//       static std::optional<ParamId> findParam(std::string_view key);
//       static float clamp(const ParamSpec& spec, float value);
//       static std::optional<Source> findSource(std::string_view name);
//       static std::string_view sourceName(Source source);
//       static std::optional<Dest> findDest(std::string_view key);
//       static std::string_view destKey(Dest dest);
//       static std::string curveKey(int mod);
//     where the product has them:
//       static constexpr std::span<const Renamed> kRenamed;   choice labels a release renamed
//       static bool carries(ParamId id);                      what a preset keeps (the rest is the session's)
//       static bool playsCurve(const Params& params, int mod); whether a modulator's drawn curve is written
//     and for the studio layout:
//       static constexpr std::string_view kFormat;   "format" ("" writes none)
//       static constexpr int kVersion;               "version": an older one is refused with kOlder
//       static constexpr std::string_view kOlder;
//       static constexpr std::string_view kCategory; the category of a preset that names none
//   };
#pragma once

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace hba::core {

// The shortest decimal that reads back as the same float: 0.72f is written 0.72, not 0.7200000286102295.
inline double cleanFloat(float value) {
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

// A curve's or a map's [x, y, tension, segment] points with their numbers as cleanFloat writes them.
inline Json cleanPoints(Json points) {
    for (auto& point : points)
        if (point.is_array())
            for (std::size_t i = 0; i < std::min<std::size_t>(3, point.size()); ++i)
                if (point[i].is_number())
                    point[i] = cleanFloat(point[i].get<float>());
    return points;
}

inline void setPresetError(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}

// How a preset writes a number: as the float widened to a double (0.7200000286102295), or as cleanFloat.
enum class Floats : std::uint8_t { widened, shortest };

// A route's "via" (the second source scaling it): read and written; refused by a preset and dropped by a session
// (preset_json.h's readRouteJson); or read as if absent and never written.
enum class Via : std::uint8_t { read, refused, ignored };

// What a parameter key no parameter has does to a preset: nothing, or the preset is refused.
enum class Unknown : std::uint8_t { skip, refuse };

template <typename Traits> struct PresetCodec {
    using ParamId = typename decltype(Traits::findParam(std::string_view{}))::value_type;

    static constexpr bool carries(ParamId id) {
        if constexpr (requires { Traits::carries(id); })
            return Traits::carries(id);
        else
            return true;
    }

    static constexpr std::span<const Renamed> renamed() {
        if constexpr (requires { Traits::kRenamed; })
            return Traits::kRenamed;
        else
            return {};
    }

    // One parameter's value: a choice by its label, a toggle as true or false, a number as Traits::kFloats says.
    template <typename Spec> static Json writeValue(const Spec& spec, float real) {
        Json value = writeParamJson(spec, real, Traits::clamp);
        if constexpr (Traits::kFloats == Floats::shortest)
            if (value.is_number_float())
                return cleanFloat(value.get<float>());
        return value;
    }

    template <typename Spec> static std::optional<float> readValue(const Spec& spec, const Json& value) {
        return readParamJson(spec, value, Traits::clamp, renamed());
    }

    // Every parameter the preset carries into `object`, by key, in table order.
    template <typename Params> static void writeParams(Json& object, const Params& params) {
        for (std::size_t i = 0; i < Traits::kParams.size(); ++i)
            if (carries(static_cast<ParamId>(i)))
                object[std::string(Traits::kParams[i].key)] = writeValue(Traits::kParams[i], params.values[i]);
    }

    // `key`'s value into `params`. False, with the error set, if it is not one; a key that names no parameter
    // is skipped or refused as `unknown` says.
    template <typename Params>
    static bool readParam(const std::string& key, const Json& value, Params& params, std::string* error,
                          Unknown unknown) {
        const auto id = Traits::findParam(key);
        if (!id) {
            if (unknown == Unknown::skip)
                return true;
            setPresetError(error, "unknown parameter \"" + key + "\"");
            return false;
        }
        const auto real = readValue(Traits::kParams[static_cast<std::size_t>(*id)], value);
        if (!real) {
            setPresetError(error, "bad value for \"" + key + "\"");
            return false;
        }
        params[*id] = *real;
        return true;
    }

    template <typename Params>
    static bool readParams(const Json& object, Params& params, std::string* error, Unknown unknown) {
        for (const auto& [key, value] : object.items())
            if (!readParam(key, value, params, error, unknown))
                return false;
        return true;
    }

    // The routes in slot order: every slot (a session keeps each route where the player put it), or only the
    // active ones (a preset).
    template <typename Routes> static Json writeRoutes(const Routes& routes, bool everySlot) {
        Json list = writeRoutesJson(routes, everySlot, Traits::sourceName, Traits::destKey);
        for (auto& entry : list) {
            if constexpr (Traits::kVia == Via::ignored)
                entry.erase("via");
            if constexpr (Traits::kFloats == Floats::shortest) {
                entry["amount"] = cleanFloat(entry["amount"].template get<float>());
                if (entry.contains("map"))
                    entry["map"] = cleanPoints(entry["map"]);
            }
        }
        return list;
    }

    // `strict`: a preset's route is refused for anything it cannot read; a session's keeps what it can.
    template <typename Route> static std::optional<Route> readRoute(const Json& entry, bool strict) {
        const auto source = [](const std::string& name) { return Traits::findSource(name); };
        const auto dest = [](const std::string& key) { return Traits::findDest(key); };
        if constexpr (Traits::kVia == Via::ignored) {
            if (entry.is_object() && entry.contains("via")) {
                Json straight = entry;
                straight.erase("via");
                return readRouteJson<Route>(straight, source, dest, strict);
            }
        }
        return readRouteJson<Route, Traits::kVia == Via::read>(entry, source, dest, strict);
    }

    // A preset's "modMatrix" list into `routes` (the rest of them empty).
    template <typename Routes> static bool readRoutes(const Json& list, Routes& routes, std::string* error) {
        if (!list.is_array() || list.size() > routes.size()) {
            setPresetError(error, "\"modMatrix\" must be a list of up to " + std::to_string(routes.size()) + " routes");
            return false;
        }
        routes = {};
        for (std::size_t slot = 0; slot < list.size(); ++slot) {
            const auto route = readRoute<typename Routes::value_type>(list[slot], true);
            if (!route) {
                setPresetError(error, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                return false;
            }
            routes[slot] = *route;
        }
        return true;
    }

    template <typename Names> static Json writeNames(const Names& names) {
        Json list = Json::array();
        for (const auto& name : names)
            list.push_back(name);
        return list;
    }

    template <typename Names> static std::optional<Names> readNames(const Json& value) {
        Names names{};
        if (!value.is_array() || value.size() > names.size() ||
            !std::all_of(value.begin(), value.end(), [](const Json& n) { return n.is_string(); }))
            return std::nullopt;
        for (std::size_t k = 0; k < value.size(); ++k)
            names[k] = value[k].template get<std::string>();
        return names;
    }

    template <typename Names> static bool readNames(const Json& value, Names& names, std::string* error) {
        const auto read = readNames<Names>(value);
        if (!read) {
            setPresetError(error, "\"macroNames\" must be a list of up to eight names");
            return false;
        }
        names = *read;
        return true;
    }

    // A preset's "modMatrix" and "macroNames": a preset with its own routes and no names has no macro jobs to name.
    template <typename Preset> static bool readMatrix(const Json& root, Preset& preset, std::string* error) {
        if (root.contains("modMatrix")) {
            if (!readRoutes(root["modMatrix"], preset.routes, error))
                return false;
            preset.macroNames = {};
        }
        return !root.contains("macroNames") || readNames(root["macroNames"], preset.macroNames, error);
    }

    // Which modulator's drawn curve `key` is, or -1.
    static int curveOf(const std::string& key, std::size_t count) {
        for (std::size_t m = 0; m < count; ++m)
            if (key == Traits::curveKey(static_cast<int>(m)))
                return static_cast<int>(m);
        return -1;
    }

    static Json writeCurve(const hba::dsp::Curve& curve) {
        if constexpr (Traits::kFloats == Floats::shortest)
            return cleanPoints(writeCurveJson(curve));
        else
            return writeCurveJson(curve);
    }

    // Every drawn curve among `object`'s keys.
    template <typename Curves> static bool readCurves(const Json& object, Curves& curves, std::string* error) {
        for (const auto& [key, value] : object.items()) {
            const int m = curveOf(key, curves.size());
            if (m < 0)
                continue;
            const auto curve = readCurveJson(value);
            if (!curve) {
                setPresetError(error, "bad value for \"" + key + "\"");
                return false;
            }
            curves[static_cast<std::size_t>(m)] = *curve;
        }
        return true;
    }

    // "macroNames" and "modMatrix".
    template <typename Preset> static void writeMatrix(Json& root, const Preset& preset) {
        root["macroNames"] = writeNames(preset.macroNames);
        root["modMatrix"] = writeRoutes(preset.routes, false);
    }

    // Each drawn curve its modulator plays.
    template <typename Preset> static void writeCurves(Json& root, const Preset& preset) {
        for (std::size_t m = 0; m < preset.curves.size(); ++m)
            if (Traits::playsCurve(preset.params, static_cast<int>(m)))
                root[Traits::curveKey(static_cast<int>(m))] = writeCurve(preset.curves[m]);
    }

    // One key of a flat preset: "name", "category", a drawn curve, "macroNames", "modMatrix" or a parameter (any
    // other key refuses the preset). A product reads its own keys before these.
    template <typename Preset>
    static bool readFlat(const std::string& key, const Json& value, Preset& preset, std::string* error) {
        if (key == "name" || key == "category") {
            if (!value.is_string()) {
                setPresetError(error, "\"" + key + "\" must be a string");
                return false;
            }
            (key == "name" ? preset.name : preset.category) = value.template get<std::string>();
            return true;
        }
        if (const int m = curveOf(key, preset.curves.size()); m >= 0) {
            const auto curve = readCurveJson(value);
            if (!curve) {
                setPresetError(error, "bad value for \"" + key + "\"");
                return false;
            }
            preset.curves[static_cast<std::size_t>(m)] = *curve;
            return true;
        }
        if (key == "macroNames")
            return readNames(value, preset.macroNames, error);
        if (key == "modMatrix")
            return readRoutes(value, preset.routes, error);
        return readParam(key, value, preset.params, error, Unknown::refuse);
    }

    static std::optional<Json> parseObject(std::string_view json, std::string* error) {
        Json root = Json::parse(json, nullptr, false);
        if (!root.is_object()) {
            setPresetError(error, "preset is not a JSON object");
            return std::nullopt;
        }
        return root;
    }

    static std::string dump(const Json& root) { return root.dump(Traits::kIndent) + "\n"; }

    // The studio layout's "format", "version", "name", "category" and "params".
    template <typename Preset> static Json writeHead(const Preset& preset) {
        Json root = Json::object();
        if (!Traits::kFormat.empty())
            root["format"] = std::string(Traits::kFormat);
        root["version"] = Traits::kVersion;
        root["name"] = preset.name;
        root["category"] = preset.category;
        Json params = Json::object();
        writeParams(params, preset.params);
        root["params"] = std::move(params);
        return root;
    }

    template <typename Preset> static Json write(const Preset& preset) {
        Json root = writeHead(preset);
        writeMatrix(root, preset);
        writeCurves(root, preset);
        return root;
    }

    template <typename Preset> static std::string serialise(const Preset& preset) { return dump(write(preset)); }

    // A preset in the studio layout, from its JSON object. A parameter key this build does not know is skipped:
    // another version wrote it.
    template <typename Preset> static std::optional<Preset> read(const Json& root, std::string* error) {
        if (!root.contains("version") || !root["version"].is_number_integer() ||
            root["version"].template get<int>() < Traits::kVersion) {
            setPresetError(error, std::string(Traits::kOlder));
            return std::nullopt;
        }
        Preset preset;
        preset.name = jsonStringOr(root, "name", {});
        preset.category = jsonStringOr(root, "category", std::string(Traits::kCategory));
        if (!root.contains("params") || !root["params"].is_object()) {
            setPresetError(error, "\"params\" must be an object");
            return std::nullopt;
        }
        if (!readParams(root["params"], preset.params, error, Unknown::skip) || !readMatrix(root, preset, error) ||
            !readCurves(root, preset.curves, error))
            return std::nullopt;
        return preset;
    }

    template <typename Preset> static std::optional<Preset> parse(std::string_view json, std::string* error) {
        const auto root = parseObject(json, error);
        return root ? read<Preset>(*root, error) : std::nullopt;
    }

    // Session state: the routes in every slot (an unreadable route is an empty slot; an unreadable list is
    // `unreadable`), the macros' names, and the curves as a list.
    template <typename Routes> static Routes parseRoutes(std::string_view json, const Routes& unreadable) {
        const Json list = Json::parse(json, nullptr, false);
        if (!list.is_array())
            return unreadable;
        Routes routes{};
        for (std::size_t slot = 0; slot < std::min(list.size(), routes.size()); ++slot)
            routes[slot] =
                readRoute<typename Routes::value_type>(list[slot], false).value_or(typename Routes::value_type{});
        return routes;
    }

    template <typename Routes> static std::string serialiseRoutes(const Routes& routes) {
        return writeRoutes(routes, true).dump();
    }

    template <typename Names> static std::optional<Names> parseNames(std::string_view json) {
        const Json value = Json::parse(json, nullptr, false);
        return value.is_discarded() ? std::nullopt : readNames<Names>(value);
    }

    template <typename Names> static std::string serialiseNames(const Names& names) { return writeNames(names).dump(); }

    // A list of curves over `curves` (an unreadable one keeps its own); nullopt if the text is not a list.
    template <typename Curves> static std::optional<Curves> parseCurves(std::string_view json, Curves curves) {
        const Json list = Json::parse(json, nullptr, false);
        if (!list.is_array())
            return std::nullopt;
        for (std::size_t i = 0; i < std::min(list.size(), curves.size()); ++i)
            if (const auto curve = readCurveJson(list[i]))
                curves[i] = *curve;
        return curves;
    }

    template <typename Curves> static std::string serialiseCurves(const Curves& curves) {
        Json list = Json::array();
        for (const auto& curve : curves)
            list.push_back(writeCurve(curve));
        return list.dump();
    }
};

} // namespace hba::core
