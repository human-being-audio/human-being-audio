// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vr/preset.h"

#include <hba/core/preset_codec.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>

namespace vr {

namespace {

struct RouteFormat {
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr auto findParam = vr::findParam;
    static constexpr auto findSource = findModSource;
    static constexpr auto findDest = findModDest;
};

hba::core::Json writeSeqJson(const SeqPattern& seq) {
    using hba::core::Json;
    Json arr = Json::array();
    for (int i = 0; i < kSeqMaxSteps; ++i) {
        const auto s = clampStep(seq.steps[static_cast<std::size_t>(i)]);
        Json item;
        item["on"] = s.active;
        item["semi"] = static_cast<int>(s.semi);
        if (s.accent)
            item["accent"] = true;
        if (s.slide)
            item["slide"] = true;
        if (s.ratchet > 1)
            item["ratchet"] = static_cast<int>(s.ratchet);
        if (s.prob < 100)
            item["prob"] = static_cast<int>(s.prob);
        if (std::abs(s.foldLock) > 1e-4f)
            item["fold"] = std::round(static_cast<double>(s.foldLock) * 1000.0) / 1000.0;
        if (std::abs(s.cutoffLock) > 1e-4f)
            item["cut"] = std::round(static_cast<double>(s.cutoffLock) * 1000.0) / 1000.0;
        if (s.pingLock > 1e-4f)
            item["ping"] = std::round(static_cast<double>(s.pingLock) * 1000.0) / 1000.0;
        arr.push_back(std::move(item));
    }
    return arr;
}

void readSeqJson(const hba::core::Json& arr, SeqPattern& out) {
    if (!arr.is_array())
        return;
    out = SeqPattern{};
    for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kSeqMaxSteps); ++i) {
        const auto& item = arr[i];
        if (!item.is_object())
            continue;
        SeqStep s{};
        if (const auto it = item.find("on"); it != item.end() && it->is_boolean())
            s.active = it->get<bool>();
        if (const auto it = item.find("semi"); it != item.end() && it->is_number())
            s.semi =
                static_cast<std::int8_t>(std::clamp<int>(static_cast<int>(std::lround(it->get<double>())), -24, 24));
        if (const auto it = item.find("accent"); it != item.end() && it->is_boolean())
            s.accent = it->get<bool>();
        if (const auto it = item.find("slide"); it != item.end() && it->is_boolean())
            s.slide = it->get<bool>();
        if (const auto it = item.find("ratchet"); it != item.end() && it->is_number())
            s.ratchet =
                static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(it->get<double>())), 1, 4));
        if (const auto it = item.find("prob"); it != item.end() && it->is_number())
            s.prob =
                static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(it->get<double>())), 0, 100));
        if (const auto it = item.find("fold"); it != item.end() && it->is_number())
            s.foldLock = it->get<float>();
        if (const auto it = item.find("cut"); it != item.end() && it->is_number())
            s.cutoffLock = it->get<float>();
        if (const auto it = item.find("ping"); it != item.end() && it->is_number())
            s.pingLock = it->get<float>();
        out.steps[i] = clampStep(s);
    }
}

} // namespace

std::string serializePreset(const Preset& preset) {
    using hba::core::Json;
    Json root;
    root["schemaVersion"] = kPresetSchemaVersion;
    root["product"] = "varactor";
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

    root["sequence"] = writeSeqJson(preset.sequence);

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
    const auto product = hba::core::jsonStringOr(root, "product", "varactor");
    if (!product.empty() && product != "varactor") {
        if (error)
            *error = "preset belongs to another product: " + product;
        return std::nullopt;
    }
    if (root.contains("schemaVersion") && root["schemaVersion"].is_number_integer()) {
        const int sv = root["schemaVersion"].get<int>();
        if (sv > kPresetSchemaVersion) {
            if (error)
                *error = "preset requires a newer version of Varactor";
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
            const auto& s = specOf(*id);
            if (s.kind == ParamKind::toggle && val.is_boolean()) {
                out.params[*id] = val.get<bool>() ? 1.0f : 0.0f;
            } else if (val.is_string()) {
                if (auto parsed = parseValue(s, val.get<std::string>()))
                    out.params[*id] = *parsed;
            } else if (val.is_number()) {
                out.params[*id] = clampValue(s, val.get<float>());
            }
        }
    }

    if (const auto it = root.find("macroNames"); it != root.end() && it->is_array()) {
        for (std::size_t i = 0; i < it->size() && i < static_cast<std::size_t>(kMacroCount); ++i) {
            if ((*it)[i].is_string()) {
                const auto name = (*it)[i].get<std::string>();
                if (!name.empty())
                    out.macroNames[i] = name;
            }
        }
    }

    if (const auto it = root.find("modMatrix");
        it != root.end() && !hba::core::PresetCodec<RouteFormat>::readRoutes(*it, out.routes, error))
        return std::nullopt;

    if (const auto it = root.find("curves"); it != root.end() && it->is_object()) {
        for (const auto& [k, val] : it->items()) {
            const int lane = hba::core::laneOfCurveKey(k, kModCount);
            if (lane >= 0) {
                if (auto c = hba::core::readCurveJson(val))
                    out.curves[static_cast<std::size_t>(lane)] = *c;
            }
        }
    }

    if (const auto it = root.find("sequence"); it != root.end())
        readSeqJson(*it, out.sequence);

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
                const auto name = arr[i].get<std::string>();
                if (!name.empty())
                    out[i] = name;
            }
        }
        return out;
    } catch (...) {
        return std::nullopt;
    }
}

std::string serialiseSequence(const SeqPattern& seq) { return writeSeqJson(seq).dump(); }

SeqPattern parseSequence(std::string_view jsonText) {
    using hba::core::Json;
    SeqPattern out = defaultSeqPattern();
    try {
        const auto arr = Json::parse(jsonText.begin(), jsonText.end());
        readSeqJson(arr, out);
    } catch (...) {
    }
    return out;
}

} // namespace vr
