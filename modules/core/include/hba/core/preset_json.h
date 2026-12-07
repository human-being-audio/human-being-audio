// SPDX-License-Identifier: GPL-3.0-or-later
// Shared JSON codec helpers for HBA studio presets and modulation curves.
#pragma once

#include <hba/dsp/curve.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hba::core {

using Json = nlohmann::ordered_json;

// A name a release changed (a choice's label, a factory preset's name, a favourite's key): what a preset,
// session or library saved as `was` loads as `is`. Each product lists its own; one that renamed nothing has none.
struct Renamed {
    std::string_view was;
    std::string_view is;
};

// `name` as it reads now.
constexpr std::string_view renamedTo(std::string_view name, std::span<const Renamed> renamed) noexcept {
    for (const Renamed& r : renamed)
        if (r.was == name)
            return r.is;
    return name;
}

// `json` as a release before `renamed` wrote it: each `key`, at any depth, that holds `renamed.is` holds
// `renamed.was`. The number of values changed. What a product's test of its renamed labels loads.
inline int restoreOldLabel(Json& json, std::string_view key, const Renamed& renamed) {
    int changed = 0;
    if (json.is_object()) {
        for (auto& [k, v] : json.items()) {
            if (k == key && v.is_string() && v.get_ref<const std::string&>() == renamed.is) {
                v = std::string(renamed.was);
                ++changed;
            } else {
                changed += restoreOldLabel(v, key, renamed);
            }
        }
    } else if (json.is_array()) {
        for (auto& v : json)
            changed += restoreOldLabel(v, key, renamed);
    }
    return changed;
}

inline constexpr std::array<std::string_view, 3> kSegmentNames{"line", "smooth", "hold"};

inline std::string jsonStringOr(const Json& obj, std::string_view key, std::string fallback = {}) {
    if (!obj.is_object())
        return fallback;
    const auto it = obj.find(std::string(key));
    if (it != obj.end() && it->is_string())
        return it->get<std::string>();
    return fallback;
}

inline bool jsonBoolOr(const Json& obj, std::string_view key, bool fallback = false) {
    if (!obj.is_object())
        return fallback;
    const auto it = obj.find(std::string(key));
    if (it != obj.end() && it->is_boolean())
        return it->get<bool>();
    return fallback;
}

inline std::string curveKey(int lane) { return "lane" + std::to_string(lane + 1) + "Curve"; }

inline int laneOfCurveKey(const std::string& key, int laneCount) {
    for (int lane = 0; lane < laneCount; ++lane) {
        if (key == curveKey(lane))
            return lane;
    }
    return -1;
}

inline std::optional<hba::dsp::Curve> readCurveJson(const Json& value) {
    if (!value.is_array() || value.empty() || value.size() > static_cast<std::size_t>(hba::dsp::kMaxCurvePoints))
        return std::nullopt;
    hba::dsp::Curve curve;
    for (const auto& item : value) {
        if (!item.is_array() || item.size() != 4 || !item[0].is_number() || !item[1].is_number() ||
            !item[2].is_number() || !item[3].is_string())
            return std::nullopt;
        const auto name = item[3].get<std::string>();
        const auto segment = std::find(kSegmentNames.begin(), kSegmentNames.end(), name);
        if (segment == kSegmentNames.end())
            return std::nullopt;
        hba::dsp::CurvePoint point;
        const float px = item[0].get<float>();
        const float py = item[1].get<float>();
        const float pt = item[2].get<float>();
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pt))
            return std::nullopt;
        point.x = px;
        point.y = py;
        point.tension = std::clamp(pt, -1.0f, 1.0f);
        point.segment = static_cast<hba::dsp::Segment>(segment - kSegmentNames.begin());
        hba::dsp::addPoint(curve, point);
    }
    return curve;
}

inline Json writeCurveJson(const hba::dsp::Curve& curve) {
    Json points = Json::array();
    const int n = std::clamp(curve.count, 0, hba::dsp::kMaxCurvePoints);
    for (int i = 0; i < n; ++i) {
        const auto& point = curve.points[static_cast<std::size_t>(i)];
        const auto segIdx = std::min<std::size_t>(static_cast<std::size_t>(point.segment), kSegmentNames.size() - 1u);
        const float x = std::isfinite(point.x) ? std::clamp(point.x, 0.0f, 0.9999f) : 0.0f;
        const float y = std::isfinite(point.y) ? std::clamp(point.y, -1.0f, 1.0f) : 0.0f;
        const float t = std::isfinite(point.tension) ? std::clamp(point.tension, -1.0f, 1.0f) : 0.0f;
        points.push_back(Json::array({x, y, t, std::string(kSegmentNames[segIdx])}));
    }
    return points;
}

// A route's response map, as the same [x, y, tension, segment] points as a curve (x runs to 1: a map is
// not periodic). Empty maps are not written.
inline std::optional<hba::dsp::MapCurve> readMapJson(const Json& value) {
    if (!value.is_array() || value.empty() || value.size() > static_cast<std::size_t>(hba::dsp::kMaxMapPoints))
        return std::nullopt;
    hba::dsp::MapCurve map;
    for (const auto& item : value) {
        if (!item.is_array() || item.size() != 4 || !item[0].is_number() || !item[1].is_number() ||
            !item[2].is_number() || !item[3].is_string())
            return std::nullopt;
        const auto name = item[3].get<std::string>();
        const auto segment = std::find(kSegmentNames.begin(), kSegmentNames.end(), name);
        if (segment == kSegmentNames.end())
            return std::nullopt;
        const float px = item[0].get<float>(), py = item[1].get<float>(), pt = item[2].get<float>();
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pt))
            return std::nullopt;
        hba::dsp::addMapPoint(map, {px, py, pt, static_cast<hba::dsp::Segment>(segment - kSegmentNames.begin())});
    }
    return map;
}

inline Json writeMapJson(const hba::dsp::MapCurve& map) {
    Json points = Json::array();
    const int n = std::clamp(map.count, 0, hba::dsp::kMaxMapPoints);
    for (int i = 0; i < n; ++i) {
        const auto& point = map.points[static_cast<std::size_t>(i)];
        const auto segIdx = std::min<std::size_t>(static_cast<std::size_t>(point.segment), kSegmentNames.size() - 1u);
        const float x = std::isfinite(point.x) ? std::clamp(point.x, 0.0f, 1.0f) : 0.0f;
        const float y = std::isfinite(point.y) ? std::clamp(point.y, -1.0f, 1.0f) : 0.0f;
        const float t = std::isfinite(point.tension) ? std::clamp(point.tension, -1.0f, 1.0f) : 0.0f;
        points.push_back(Json::array({x, y, t, std::string(kSegmentNames[segIdx])}));
    }
    return points;
}

// A modulation route as presets and sessions write it: {"source": "Env 1", "dest": "bodyHz", "amount": 0.5}
// (a source's name and a parameter's key), with a "map" of [x, y, tension, segment] points when the route
// bends its source. `findSource(name)` and `findDest(key)` return optionals of the product's source and
// destination types. `strictMap`: a preset with an unreadable map is rejected; a session keeps the route,
// read straight, so a newer build's map never costs an older one the whole route.
template <typename Route, bool SupportsVia = false, typename FindSource, typename FindDest>
inline std::optional<Route> readRouteJson(const Json& entry, FindSource&& findSource, FindDest&& findDest,
                                          bool strictMap = true) {
    if (!entry.is_object() || !entry.contains("source") || !entry["source"].is_string() || !entry.contains("dest") ||
        !entry["dest"].is_string() || !entry.contains("amount") || !entry["amount"].is_number())
        return std::nullopt;
    const auto source = findSource(entry["source"].template get<std::string>());
    const auto dest = findDest(entry["dest"].template get<std::string>());
    const auto amount = entry["amount"].template get<double>();
    if (!source || !dest || !std::isfinite(amount))
        return std::nullopt;
    hba::dsp::MapCurve map{};
    if (entry.contains("map") && !(entry["map"].is_array() && entry["map"].empty())) {
        const auto read = readMapJson(entry["map"]);
        if (!read && strictMap)
            return std::nullopt;
        if (read)
            map = *read;
    }
    Route route{};
    route.source = *source;
    route.dest = *dest;
    route.amount = static_cast<float>(std::clamp(amount, -1.0, 1.0));
    route.map = map;
    // Only products that play and expose scaled routes opt in. A strict preset must be reproducible.
    if (entry.contains("via")) {
        if constexpr (SupportsVia) {
            if (entry["via"].is_string()) {
                if (const auto via = findSource(entry["via"].template get<std::string>())) {
                    route.via = *via;
                    return route;
                }
            }
        }
        if (strictMap)
            return std::nullopt;
    }
    return route;
}

// Routes in slot order: every slot (a session keeps each route where the player put it; an empty slot is
// {"source": "Off", ...} as `sourceName` names it), or only the active ones (a preset). A route's map and its
// via source are written only when it has one. `sourceName(source)` and `destKey(dest)` give the names readRouteJson
// reads.
template <typename Route, std::size_t N, typename SourceName, typename DestKey>
inline Json writeRoutesJson(const std::array<Route, N>& routes, bool everySlot, SourceName&& sourceName,
                            DestKey&& destKey) {
    Json list = Json::array();
    for (const auto& route : routes) {
        if (!everySlot && !route.active())
            continue;
        Json entry{{"source", std::string(sourceName(route.source))},
                   {"dest", std::string(destKey(route.dest))},
                   {"amount", route.amount}};
        if (!route.map.empty())
            entry["map"] = writeMapJson(route.map);
        if constexpr (requires { route.scaled(); }) {
            if (route.scaled())
                entry["via"] = std::string(sourceName(route.via));
        }
        list.push_back(std::move(entry));
    }
    return list;
}

inline std::optional<hba::dsp::Curve> parseCurveJson(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    return value.is_discarded() ? std::nullopt : readCurveJson(value);
}

inline std::string serialiseCurveJson(const hba::dsp::Curve& curve) { return writeCurveJson(curve).dump(); }

// A choice by its label, a label in `renamed` by the one it became.
template <typename ParamSpecT, typename ClampFn>
inline std::optional<float> readParamJson(const ParamSpecT& spec, const Json& value, ClampFn&& clampFn,
                                          std::span<const Renamed> renamed = {}) {
    using Kind = decltype(spec.kind);
    if (value.is_boolean() && spec.kind == Kind::toggle)
        return value.get<bool>() ? 1.0f : 0.0f;
    if (value.is_string() && spec.kind != Kind::continuous) {
        const std::string_view label = renamedTo(value.get_ref<const std::string&>(), renamed);
        const auto found = std::find(spec.choices.begin(), spec.choices.end(), label);
        if (found == spec.choices.end())
            return std::nullopt;
        return static_cast<float>(found - spec.choices.begin());
    }
    if (value.is_number()) {
        const float num = value.get<float>();
        if (!std::isfinite(num))
            return std::nullopt;
        return clampFn(spec, num);
    }
    return std::nullopt;
}

template <typename ParamSpecT, typename ClampFn>
inline Json writeParamJson(const ParamSpecT& spec, float real, ClampFn&& clampFn) {
    using Kind = decltype(spec.kind);
    const float safe = std::isfinite(real) ? clampFn(spec, real) : spec.def;
    switch (spec.kind) {
    case Kind::toggle:
        return safe >= 0.5f;
    case Kind::choice: {
        if (spec.choices.empty())
            return std::string{};
        const int idx = std::clamp(static_cast<int>(std::lround(safe)), 0, static_cast<int>(spec.choices.size()) - 1);
        return std::string(spec.choices[static_cast<std::size_t>(idx)]);
    }
    case Kind::continuous:
        break;
    }
    return safe;
}

} // namespace hba::core
