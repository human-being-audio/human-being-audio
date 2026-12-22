// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ss/preset.h"

#include <hba/core/preset_codec.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <string>

namespace ss {

namespace {

inline constexpr std::array<std::string_view, kGrooveLanes> kLaneKeys{"hat", "shk", "cym", "met"};

GrooveStep clampGrooveStep(GrooveStep s) noexcept {
    s.vel = static_cast<std::uint8_t>(std::clamp<int>(s.vel, 1, 127));
    s.open = static_cast<std::uint8_t>(std::clamp<int>(s.open, 0, 100));
    s.timing = static_cast<std::int8_t>(std::clamp<int>(s.timing, -35, 35));
    s.ratchet = static_cast<std::uint8_t>(std::clamp<int>(s.ratchet, 1, 4));
    s.prob = static_cast<std::uint8_t>(std::clamp<int>(s.prob, 0, 100));
    return s;
}

hba::core::Json writeGrooveJson(const GroovePattern& g) {
    using hba::core::Json;
    Json obj = Json::object();
    for (int lane = 0; lane < kGrooveLanes; ++lane) {
        Json arr = Json::array();
        for (int i = 0; i < kGrooveSteps; ++i) {
            const auto s = clampGrooveStep(g.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(i)]);
            Json item = Json::object();
            item["on"] = s.active;
            if (s.active || s.vel != 100)
                item["v"] = static_cast<int>(s.vel);
            if (s.open != 15)
                item["o"] = static_cast<int>(s.open);
            if (s.timing != 0)
                item["t"] = static_cast<int>(s.timing);
            if (s.ratchet > 1)
                item["r"] = static_cast<int>(s.ratchet);
            if (s.prob < 100)
                item["p"] = static_cast<int>(s.prob);
            arr.push_back(std::move(item));
        }
        obj[std::string(kLaneKeys[static_cast<std::size_t>(lane)])] = std::move(arr);
    }
    return obj;
}

void readGrooveJson(const hba::core::Json& obj, GroovePattern& out) {
    if (!obj.is_object())
        return;
    out = GroovePattern{};
    for (int lane = 0; lane < kGrooveLanes; ++lane) {
        const auto it = obj.find(std::string(kLaneKeys[static_cast<std::size_t>(lane)]));
        if (it == obj.end() || !it->is_array())
            continue;
        const auto& arr = *it;
        for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kGrooveSteps); ++i) {
            const auto& item = arr[i];
            if (!item.is_object())
                continue;
            GrooveStep s{};
            if (const auto f = item.find("on"); f != item.end() && f->is_boolean())
                s.active = f->get<bool>();
            if (const auto f = item.find("v"); f != item.end() && f->is_number())
                s.vel =
                    static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(f->get<double>())), 1, 127));
            if (const auto f = item.find("o"); f != item.end() && f->is_number())
                s.open =
                    static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(f->get<double>())), 0, 100));
            if (const auto f = item.find("t"); f != item.end() && f->is_number())
                s.timing =
                    static_cast<std::int8_t>(std::clamp<int>(static_cast<int>(std::lround(f->get<double>())), -35, 35));
            if (const auto f = item.find("r"); f != item.end() && f->is_number())
                s.ratchet =
                    static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(f->get<double>())), 1, 4));
            if (const auto f = item.find("p"); f != item.end() && f->is_number())
                s.prob =
                    static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(f->get<double>())), 0, 100));
            out.lanes[static_cast<std::size_t>(lane)][i] = clampGrooveStep(s);
        }
    }
}

void parseRouteArray(const hba::core::Json& arr, ModRoutes& out) {
    out = ModRoutes{};
    if (!arr.is_array())
        return;
    int slot = 0;
    for (const auto& item : arr) {
        if (slot >= kModSlotCount)
            break;
        const auto at = static_cast<std::size_t>(slot++);
        if (!item.is_object())
            continue;
        const auto srcName = hba::core::jsonStringOr(item, "source", "");
        const auto dstName = hba::core::jsonStringOr(item, "dest", "");
        const auto src = findModSource(srcName);
        const auto dst = findModDest(dstName);
        if (!src || !dst || *src == ModSource::off)
            continue;
        float amt = 0.0f;
        if (const auto it = item.find("amount"); it != item.end() && it->is_number())
            amt = std::clamp(it->get<float>(), -1.0f, 1.0f);
        ModSource via = ModSource::off;
        if (const auto it = item.find("via"); it != item.end() && it->is_string()) {
            if (const auto v = findModSource(it->get<std::string>()))
                via = *v;
        }
        hba::dsp::MapCurve map{};
        if (const auto it = item.find("map"); it != item.end()) {
            if (const auto parsedMap = hba::core::readMapJson(*it))
                map = *parsedMap;
        }
        out[at] = ModRoute{.source = *src, .dest = *dst, .amount = amt, .map = map, .via = via};
    }
}

} // namespace

std::string serializePreset(const Preset& preset) {
    using hba::core::Json;
    Json root;
    root["schemaVersion"] = kPresetSchemaVersion;
    root["product"] = "hatflux";
    root["name"] = preset.name;
    root["category"] = preset.category;

    Json params = Json::object();
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto& s = kParams[i];
        if (!presetCarries(s.id))
            continue;
        const float v = clampValue(s, preset.params[s.id]);
        if (s.kind == ParamKind::toggle) {
            params[std::string(s.key)] = (v >= 0.5f);
        } else if (s.kind == ParamKind::choice && !s.choices.empty()) {
            const auto idx = static_cast<std::size_t>(
                std::clamp<int>(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
            params[std::string(s.key)] = std::string(s.choices[idx]);
        } else {
            params[std::string(s.key)] = std::round(static_cast<double>(v) * 10000.0) / 10000.0;
        }
    }
    root["params"] = std::move(params);

    Json macros = Json::array();
    for (int i = 0; i < kMacroCount; ++i)
        macros.push_back(preset.macroNames[static_cast<std::size_t>(i)]);
    root["macroNames"] = std::move(macros);

    Json matrix = Json::array();
    for (const auto& r : preset.routes) {
        if (r.source == ModSource::off || std::abs(r.amount) < 1.0e-5f)
            continue;
        Json slot;
        slot["source"] = std::string(modSourceInfo(r.source).name);
        slot["dest"] = std::string(specOf(Matrix::destInfo(r.dest).param).key);
        slot["amount"] = std::round(static_cast<double>(r.amount) * 10000.0) / 10000.0;
        if (r.via != ModSource::off)
            slot["via"] = std::string(modSourceInfo(r.via).name);
        if (r.map.count > 0)
            slot["map"] = hba::core::writeMapJson(r.map);
        matrix.push_back(std::move(slot));
    }
    root["modMatrix"] = std::move(matrix);

    Json curves = Json::object();
    for (int lane = 0; lane < kModCount; ++lane)
        curves[hba::core::curveKey(lane)] = hba::core::writeCurveJson(preset.curves[static_cast<std::size_t>(lane)]);
    root["curves"] = std::move(curves);

    root["groove"] = writeGrooveJson(preset.groove);

    return root.dump(4) + "\n";
}

std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error) {
    using hba::core::Json;
    Json root;
    try {
        root = Json::parse(jsonText.begin(), jsonText.end());
    } catch (const std::exception& e) {
        if (error)
            *error = e.what();
        return std::nullopt;
    }
    if (!root.is_object()) {
        if (error)
            *error = "preset JSON must be an object";
        return std::nullopt;
    }
    const auto product = hba::core::jsonStringOr(root, "product", "hatflux");
    if (!product.empty() && product != "hatflux") {
        if (error)
            *error = "preset is for product '" + product + "', expected 'hatflux'";
        return std::nullopt;
    }

    Preset out{};
    out.name = hba::core::jsonStringOr(root, "name", "Init");
    out.category = hba::core::jsonStringOr(root, "category", "Init");

    if (const auto it = root.find("params"); it != root.end() && it->is_object()) {
        for (const auto& [k, val] : it->items()) {
            const auto pid = findParam(k);
            if (!pid || !presetCarries(*pid))
                continue;
            const auto& s = spec(*pid);
            if (val.is_boolean()) {
                out.params[*pid] = clampValue(s, val.get<bool>() ? 1.0f : 0.0f);
            } else if (val.is_number()) {
                out.params[*pid] = clampValue(s, val.get<float>());
            } else if (val.is_string()) {
                if (const auto parsed = parseValue(s, val.get<std::string>()))
                    out.params[*pid] = *parsed;
            }
        }
    }

    if (const auto it = root.find("macroNames"); it != root.end() && it->is_array()) {
        for (std::size_t i = 0; i < it->size() && i < static_cast<std::size_t>(kMacroCount); ++i) {
            if ((*it)[i].is_string())
                out.macroNames[i] = (*it)[i].get<std::string>();
        }
    }

    if (const auto it = root.find("modMatrix"); it != root.end())
        parseRouteArray(*it, out.routes);

    if (const auto it = root.find("curves"); it != root.end() && it->is_object()) {
        for (int lane = 0; lane < kModCount; ++lane) {
            if (const auto cIt = it->find(hba::core::curveKey(lane)); cIt != it->end() && cIt->is_object()) {
                if (const auto parsedCurve = hba::core::readCurveJson(*cIt))
                    out.curves[static_cast<std::size_t>(lane)] = *parsedCurve;
            }
        }
    }

    if (const auto it = root.find("groove"); it != root.end())
        readGrooveJson(*it, out.groove);

    return out;
}

std::string serialiseRoutes(const ModRoutes& routes) {
    using hba::core::Json;
    Json arr = Json::array();
    for (const auto& r : routes) {
        if (r.source == ModSource::off || std::abs(r.amount) < 1.0e-5f) {
            arr.push_back(Json::object());
            continue;
        }
        Json slot;
        slot["source"] = std::string(modSourceInfo(r.source).name);
        slot["dest"] = std::string(specOf(Matrix::destInfo(r.dest).param).key);
        slot["amount"] = std::round(static_cast<double>(r.amount) * 10000.0) / 10000.0;
        if (r.via != ModSource::off)
            slot["via"] = std::string(modSourceInfo(r.via).name);
        if (r.map.count > 0)
            slot["map"] = hba::core::writeMapJson(r.map);
        arr.push_back(std::move(slot));
    }
    return arr.dump();
}

ModRoutes parseRoutes(std::string_view jsonText) {
    ModRoutes out{};
    if (jsonText.empty())
        return out;
    try {
        const auto arr = hba::core::Json::parse(jsonText.begin(), jsonText.end());
        parseRouteArray(arr, out);
    } catch (...) {
    }
    return out;
}

std::string serialiseMacroNames(const MacroNames& names) {
    hba::core::Json arr = hba::core::Json::array();
    for (const auto& n : names)
        arr.push_back(n);
    return arr.dump();
}

std::optional<MacroNames> parseMacroNames(std::string_view jsonText) {
    if (jsonText.empty())
        return std::nullopt;
    try {
        const auto arr = hba::core::Json::parse(jsonText.begin(), jsonText.end());
        if (!arr.is_array())
            return std::nullopt;
        MacroNames out = defaultMacroNames();
        for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kMacroCount); ++i) {
            if (arr[i].is_string())
                out[i] = arr[i].get<std::string>();
        }
        return out;
    } catch (...) {
        return std::nullopt;
    }
}

std::string serialiseGroove(const GroovePattern& groove) { return writeGrooveJson(groove).dump(); }

GroovePattern parseGroove(std::string_view jsonText) {
    GroovePattern out = defaultGroovePattern();
    if (jsonText.empty())
        return out;
    try {
        const auto obj = hba::core::Json::parse(jsonText.begin(), jsonText.end());
        readGrooveJson(obj, out);
    } catch (...) {
    }
    return out;
}

} // namespace ss
