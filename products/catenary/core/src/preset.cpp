// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ct/preset.h"

#include <hba/core/preset_json.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>

namespace ct {

std::string serializePreset(const Preset& preset) {
    using hba::core::Json;
    Json root;
    root["schemaVersion"] = kPresetSchemaVersion;
    root["product"] = "catenary";
    root["name"] = preset.name;
    root["category"] = preset.category;

    Json params = Json::object();
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto& spec = kParams[i];
        if (!presetCarries(spec.id))
            continue;
        const float v = clampValue(spec, preset.params[spec.id]);
        if (spec.kind == ParamKind::toggle) {
            params[std::string(spec.key)] = (v >= 0.5f);
        } else if (spec.kind == ParamKind::choice && !spec.choices.empty()) {
            const auto idx = static_cast<std::size_t>(
                std::clamp<int>(static_cast<int>(std::lround(v)), 0, static_cast<int>(spec.choices.size()) - 1));
            params[std::string(spec.key)] = std::string(spec.choices[idx]);
        } else {
            params[std::string(spec.key)] = std::round(static_cast<double>(v) * 10000.0) / 10000.0;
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

    Json freeJson = Json::object();
    for (int lane = 0; lane < kFreeEgCount; ++lane)
        freeJson["free" + std::to_string(lane + 1)] =
            hba::core::writeCurveJson(preset.freeCurves[static_cast<std::size_t>(lane)]);
    root["freeCurves"] = std::move(freeJson);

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
    const auto product = hba::core::jsonStringOr(root, "product", "catenary");
    if (!product.empty() && product != "catenary") {
        if (error)
            *error = "preset belongs to another product: " + product;
        return std::nullopt;
    }
    if (root.contains("schemaVersion") && root["schemaVersion"].is_number_integer()) {
        const int sv = root["schemaVersion"].get<int>();
        if (sv > kPresetSchemaVersion) {
            if (error)
                *error = "preset requires a newer version of Catenary";
            return std::nullopt;
        }
    }

    Preset out;
    out.name = hba::core::jsonStringOr(root, "name", "Init");
    out.category = hba::core::jsonStringOr(root, "category", "User");

    if (const auto it = root.find("params"); it != root.end() && it->is_object()) {
        for (const auto& [k, val] : it->items()) {
            const auto id = findParam(k);
            if (!id || !presetCarries(*id))
                continue;
            const auto& spec = specOf(*id);
            if (spec.kind == ParamKind::toggle && val.is_boolean()) {
                out.params[*id] = val.get<bool>() ? 1.0f : 0.0f;
            } else if (val.is_string()) {
                if (auto parsed = parseValue(spec, val.get<std::string>()))
                    out.params[*id] = *parsed;
            } else if (val.is_number()) {
                out.params[*id] = clampValue(spec, val.get<float>());
            }
        }
    }

    if (const auto it = root.find("macroNames"); it != root.end() && it->is_array()) {
        for (std::size_t i = 0; i < it->size() && i < static_cast<std::size_t>(kMacroCount); ++i) {
            if ((*it)[i].is_string()) {
                const auto s = (*it)[i].get<std::string>();
                if (!s.empty())
                    out.macroNames[i] = s;
            }
        }
    }

    if (const auto it = root.find("modMatrix"); it != root.end() && it->is_array()) {
        std::size_t slotIdx = 0;
        for (const auto& item : *it) {
            if (slotIdx >= static_cast<std::size_t>(kModSlotCount))
                break;
            if (!item.is_object())
                continue;
            const auto src = findModSource(hba::core::jsonStringOr(item, "source"));
            const auto dst = findModDest(hba::core::jsonStringOr(item, "dest"));
            if (!src || !dst || *src == ModSource::off)
                continue;
            float amt = 0.0f;
            if (const auto a = item.find("amount"); a != item.end() && a->is_number())
                amt = std::clamp(a->get<float>(), -1.0f, 1.0f);
            ModRoute r{*src, *dst, amt, {}};
            if (const auto viaStr = hba::core::jsonStringOr(item, "via"); !viaStr.empty()) {
                if (auto v = findModSource(viaStr))
                    r.via = *v;
            }
            if (const auto m = item.find("map"); m != item.end()) {
                if (auto mc = hba::core::readMapJson(*m))
                    r.map = *mc;
            }
            out.routes[slotIdx++] = r;
        }
    }

    if (const auto it = root.find("curves"); it != root.end() && it->is_object()) {
        for (const auto& [k, val] : it->items()) {
            const int lane = hba::core::laneOfCurveKey(k, kModCount);
            if (lane >= 0) {
                if (auto c = hba::core::readCurveJson(val))
                    out.curves[static_cast<std::size_t>(lane)] = *c;
            }
        }
    }

    if (const auto it = root.find("freeCurves"); it != root.end() && it->is_object()) {
        for (int lane = 0; lane < kFreeEgCount; ++lane) {
            const std::string key = "free" + std::to_string(lane + 1);
            if (const auto f = it->find(key); f != it->end()) {
                if (auto c = hba::core::readCurveJson(*f))
                    out.freeCurves[static_cast<std::size_t>(lane)] = *c;
            }
        }
    }

    return out;
}

std::string serialiseRoutes(const ModRoutes& routes) {
    using hba::core::Json;
    Json arr = Json::array();
    for (const auto& r : routes) {
        if (r.source == ModSource::off) {
            arr.push_back(nullptr);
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
    using hba::core::Json;
    ModRoutes out{};
    try {
        const auto arr = Json::parse(jsonText.begin(), jsonText.end());
        if (!arr.is_array())
            return out;
        for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kModSlotCount); ++i) {
            const auto& item = arr[i];
            if (!item.is_object())
                continue;
            const auto src = findModSource(hba::core::jsonStringOr(item, "source"));
            const auto dst = findModDest(hba::core::jsonStringOr(item, "dest"));
            if (!src || !dst || *src == ModSource::off)
                continue;
            float amt = 0.0f;
            if (const auto a = item.find("amount"); a != item.end() && a->is_number())
                amt = std::clamp(a->get<float>(), -1.0f, 1.0f);
            ModRoute r{*src, *dst, amt, {}};
            if (const auto viaStr = hba::core::jsonStringOr(item, "via"); !viaStr.empty()) {
                if (auto v = findModSource(viaStr))
                    r.via = *v;
            }
            if (const auto m = item.find("map"); m != item.end()) {
                if (auto mc = hba::core::readMapJson(*m))
                    r.map = *mc;
            }
            out[i] = r;
        }
    } catch (...) {
    }
    return out;
}

std::string serialiseMacroNames(const MacroNames& names) {
    using hba::core::Json;
    Json arr = Json::array();
    for (const auto& n : names)
        arr.push_back(n);
    return arr.dump();
}

std::optional<MacroNames> parseMacroNames(std::string_view jsonText) {
    using hba::core::Json;
    try {
        const auto arr = Json::parse(jsonText.begin(), jsonText.end());
        if (!arr.is_array())
            return std::nullopt;
        MacroNames out = defaultMacroNames();
        for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kMacroCount); ++i) {
            if (arr[i].is_string()) {
                const auto s = arr[i].get<std::string>();
                if (!s.empty())
                    out[i] = s;
            }
        }
        return out;
    } catch (...) {
        return std::nullopt;
    }
}

std::string serialiseFreeCurves(const FreeCurves& curves) {
    using hba::core::Json;
    Json obj = Json::object();
    for (int lane = 0; lane < kFreeEgCount; ++lane)
        obj["free" + std::to_string(lane + 1)] = hba::core::writeCurveJson(curves[static_cast<std::size_t>(lane)]);
    return obj.dump();
}

FreeCurves parseFreeCurves(std::string_view jsonText) {
    using hba::core::Json;
    FreeCurves out = defaultFreeCurves();
    try {
        const auto obj = Json::parse(jsonText.begin(), jsonText.end());
        if (!obj.is_object())
            return out;
        for (int lane = 0; lane < kFreeEgCount; ++lane) {
            const std::string key = "free" + std::to_string(lane + 1);
            if (const auto f = obj.find(key); f != obj.end()) {
                if (auto c = hba::core::readCurveJson(*f))
                    out[static_cast<std::size_t>(lane)] = *c;
            }
        }
    } catch (...) {
    }
    return out;
}

} // namespace ct
