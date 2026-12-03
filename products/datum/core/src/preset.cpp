// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dt/preset.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <exception>

namespace dt {

namespace {
using hba::core::Json;

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}

// A float as the shortest decimal that reads back as the same float: 0.72f is written "0.72", not
// "0.7200000286102295", and reads back bit-identical.
double cleanFloat(float value) {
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

Json writeParam(const ParamSpec& s, float real) {
    Json value = hba::core::writeParamJson(s, real, clampParam);
    if (value.is_number_float())
        return cleanFloat(value.get<float>());
    return value;
}

Json encodeEnv(const hba::dsp::EnvelopeCurve& c) {
    Json arr = Json::array();
    const int n = std::clamp(c.count, 0, hba::dsp::kMaxEnvNodes);
    for (int i = 0; i < n; ++i) {
        const auto& nd = c.nodes[static_cast<std::size_t>(i)];
        arr.push_back({{"t", cleanFloat(nd.t)},
                       {"y", cleanFloat(nd.y)},
                       {"tension", cleanFloat(nd.tension)},
                       {"seg", static_cast<int>(nd.seg)}});
    }
    return arr;
}

void decodeEnv(const Json& j, const char* key, hba::dsp::EnvelopeCurve& out) {
    if (!j.contains(key) || !j[key].is_array() || j[key].size() < 2)
        return;
    hba::dsp::EnvelopeCurve c;
    c.count = 0;
    for (const auto& item : j[key]) {
        if (c.count >= hba::dsp::kMaxEnvNodes || !item.is_object())
            break;
        hba::dsp::EnvNode nd;
        nd.t = item.value("t", 0.0f);
        nd.y = item.value("y", 0.0f);
        nd.tension = item.value("tension", 0.0f);
        nd.seg = static_cast<hba::dsp::EnvSegment>(std::clamp(item.value("seg", 0), 0, 3));
        c.nodes[static_cast<std::size_t>(c.count++)] = nd;
    }
    hba::dsp::sanitizeEnvelope(c);
    out = c;
}

Json cleanCurve(Json points) {
    for (auto& point : points)
        for (std::size_t i = 0; i < 3 && i < point.size(); ++i)
            if (point[i].is_number_float())
                point[i] = cleanFloat(point[i].get<float>());
    return points;
}

std::optional<ModDest> findDest(const std::string& key) {
    const auto id = findParam(key);
    return id ? modDestFor(*id) : std::nullopt;
}

std::optional<ModRoute> readRoute(const Json& entry, bool strictMap) {
    return hba::core::readRouteJson<ModRoute>(
        entry, [](const std::string& name) { return findModSource(name); }, findDest, strictMap);
}

Json writeRoutes(const ModRoutes& routes, bool everySlot) {
    Json list = hba::core::writeRoutesJson(
        routes, everySlot, [](ModSource s) { return modSourceInfo(s).name; },
        [](ModDest d) { return spec(modDestInfo(d).param).key; });
    for (auto& entry : list) {
        entry["amount"] = cleanFloat(entry["amount"].get<float>());
        if (entry.contains("map"))
            entry["map"] = cleanCurve(entry["map"]);
    }
    return list;
}

Json writeMacroNames(const MacroNames& names) {
    Json list = Json::array();
    for (const auto& name : names)
        list.push_back(name);
    return list;
}

std::optional<MacroNames> readMacroNames(const Json& value) {
    if (!value.is_array() || value.size() > static_cast<std::size_t>(kMacroCount) ||
        !std::all_of(value.begin(), value.end(), [](const Json& n) { return n.is_string(); }))
        return std::nullopt;
    MacroNames names{};
    for (std::size_t k = 0; k < value.size(); ++k)
        names[k] = value[k].get<std::string>();
    return names;
}

int modulatorOfCurveKey(const std::string& key) {
    for (int m = 0; m < kModulatorCount; ++m)
        if (key == modCurveKey(m))
            return m;
    return -1;
}

// Datum 1.x: Beater Hz and Noise Hz were scaled by velocity in the engine, and the decays were time
// constants. Each value is read in its 1.x range, then rescaled.
void convertLegacy(Preset& out, const Json& root) {
    const auto readOld = [&root](std::string_view key, float lo, float hi, float def) {
        const auto it = root.find(std::string(key));
        if (it == root.end() || !it->is_number())
            return def;
        const float v = it->get<float>();
        return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
    };
    const auto set = [&out](ParamId id, float value) { out.params[id] = clampParam(spec(id), value); };
    set(ParamId::beaterTone, readOld("beaterTone", 250.0f, 12000.0f, 3200.0f) * legacy::kBeaterFullVelocity);
    set(ParamId::noiseHz, readOld("noiseHz", 400.0f, 14000.0f, 4400.0f) * legacy::kNoiseFullVelocity);
    set(ParamId::fmDecayMs, readOld("fmDecayMs", 2.0f, 65.0f, 11.0f) * legacy::kDecayToT60);
    set(ParamId::noiseDecayMs, readOld("noiseDecayMs", 3.0f, 120.0f, 16.0f) * legacy::kDecayToT60);
    out.routes = defaultRoutes(readOld("velToPunch", 0.0f, 1.0f, kDefaultVelToPunch));
    out.params[ParamId::force] = 1.0f;
}

// The kick's curves and the kit's pattern: a preset's, and a session's on their own.
void writeEnvelopesAndPattern(Json& j, const hba::dsp::EnvelopeCurve& pitchCurve,
                              const hba::dsp::EnvelopeCurve& ampCurve, const ComposePattern& pattern) {
    j["pitchCurve"] = encodeEnv(pitchCurve);
    j["ampCurve"] = encodeEnv(ampCurve);

    Json slots = Json::array();
    for (const auto& sl : pattern.slots) {
        slots.push_back({{"tune", cleanFloat(sl.tuneOffsetSt)},
                         {"len", cleanFloat(sl.lengthScale)},
                         {"click", cleanFloat(sl.clickScale)},
                         {"drive", cleanFloat(sl.driveScale)},
                         {"level", cleanFloat(sl.levelScale)}});
    }
    j["slots"] = std::move(slots);

    Json steps = Json::array();
    for (int i = 0; i < kMaxSeqSteps; ++i) {
        const auto& st = pattern.steps[static_cast<std::size_t>(i)];
        if (st.velocity > 0)
            steps.push_back({{"i", i}, {"v", st.velocity}, {"s", st.slot}, {"r", st.ratchet}});
    }
    j["steps"] = std::move(steps);
}

void readEnvelopesAndPattern(const Json& j, hba::dsp::EnvelopeCurve& pitchCurve, hba::dsp::EnvelopeCurve& ampCurve,
                             ComposePattern& pattern) {
    decodeEnv(j, "pitchCurve", pitchCurve);
    decodeEnv(j, "ampCurve", ampCurve);

    if (j.contains("slots") && j["slots"].is_array()) {
        for (std::size_t i = 0; i < std::min<std::size_t>(kKitSlots, j["slots"].size()); ++i) {
            const auto& item = j["slots"][i];
            if (!item.is_object())
                continue;
            auto& slot = pattern.slots[i];
            slot.tuneOffsetSt = item.value("tune", slot.tuneOffsetSt);
            slot.lengthScale = item.value("len", slot.lengthScale);
            slot.clickScale = item.value("click", slot.clickScale);
            slot.driveScale = item.value("drive", slot.driveScale);
            slot.levelScale = item.value("level", slot.levelScale);
        }
    }
    if (j.contains("steps") && j["steps"].is_array()) {
        pattern.steps.fill({});
        for (const auto& item : j["steps"]) {
            if (!item.is_object())
                continue;
            const int idx = item.value("i", -1);
            if (idx < 0 || idx >= kMaxSeqSteps)
                continue;
            auto& st = pattern.steps[static_cast<std::size_t>(idx)];
            st.velocity = static_cast<std::uint8_t>(std::clamp(item.value("v", 0), 0, 127));
            st.slot = static_cast<std::uint8_t>(std::clamp(item.value("s", 0), 0, kKitSlots - 1));
            st.ratchet = static_cast<std::uint8_t>(std::clamp(item.value("r", 1), 1, 3));
        }
    }
    sanitizePattern(pattern);
}
} // namespace

std::string_view modCurveKey(int modulator) {
    static constexpr std::array<std::string_view, kModulatorCount> kKeys{"env1Curve", "env2Curve", "lfoCurve"};
    return kKeys[static_cast<std::size_t>(std::clamp(modulator, 0, kModulatorCount - 1))];
}

std::string serializePreset(const Preset& preset) {
    Json j = Json::object();
    j["name"] = preset.name;
    j["category"] = preset.category;
    for (const auto& s : kParamSpecs)
        j[std::string(s.key)] = writeParam(s, preset.params[s.id]);
    j["macroNames"] = writeMacroNames(preset.macroNames);
    j["modMatrix"] = writeRoutes(preset.routes, false);
    for (int m = 0; m < kModulatorCount; ++m)
        j[std::string(modCurveKey(m))] =
            cleanCurve(hba::core::writeCurveJson(preset.curves[static_cast<std::size_t>(m)]));
    writeEnvelopesAndPattern(j, preset.pitchCurve, preset.ampCurve, preset.pattern);
    return j.dump(4) + "\n";
}

std::optional<Preset> parsePreset(std::string_view jsonText, std::string* errorOut) {
    try {
        const Json j = Json::parse(jsonText);
        if (!j.is_object()) {
            fail(errorOut, "preset root must be a JSON object");
            return std::nullopt;
        }
        Preset out;
        out.name = hba::core::jsonStringOr(j, "name", out.name);
        out.category = hba::core::jsonStringOr(j, "category", out.category);
        for (const auto& s : kParamSpecs) {
            const auto it = j.find(std::string(s.key));
            if (it == j.end())
                continue;
            const auto parsed = hba::core::readParamJson(s, *it, clampParam);
            if (!parsed) {
                fail(errorOut, "bad value for \"" + std::string(s.key) + "\"");
                return std::nullopt;
            }
            out.params[s.id] = *parsed;
        }

        if (!j.contains("modMatrix")) {
            convertLegacy(out, j);
        } else {
            const auto& list = j["modMatrix"];
            if (!list.is_array() || list.size() > static_cast<std::size_t>(kModSlotCount)) {
                fail(errorOut, "\"modMatrix\" must be a list of up to " + std::to_string(kModSlotCount) + " routes");
                return std::nullopt;
            }
            out.routes = {};
            for (std::size_t slot = 0; slot < list.size(); ++slot) {
                const auto route = readRoute(list[slot], true);
                if (!route) {
                    fail(errorOut, "bad route " + std::to_string(slot + 1) + " in \"modMatrix\"");
                    return std::nullopt;
                }
                out.routes[slot] = *route;
            }
        }
        if (j.contains("macroNames")) {
            const auto names = readMacroNames(j["macroNames"]);
            if (!names) {
                fail(errorOut, "\"macroNames\" must be a list of up to eight names");
                return std::nullopt;
            }
            out.macroNames = *names;
        }
        for (const auto& [key, value] : j.items()) {
            const int m = modulatorOfCurveKey(key);
            if (m < 0)
                continue;
            const auto curve = hba::core::readCurveJson(value);
            if (!curve) {
                fail(errorOut, "bad value for \"" + key + "\"");
                return std::nullopt;
            }
            out.curves[static_cast<std::size_t>(m)] = *curve;
        }

        readEnvelopesAndPattern(j, out.pitchCurve, out.ampCurve, out.pattern);
        return out;
    } catch (const std::exception& e) {
        fail(errorOut, e.what());
        return std::nullopt;
    }
}

ModRoutes parseRoutes(std::string_view json) {
    ModRoutes routes{};
    const Json list = Json::parse(json, nullptr, false);
    if (!list.is_array())
        return defaultRoutes(); // unreadable: the default routes rather than none
    for (std::size_t slot = 0; slot < std::min(list.size(), routes.size()); ++slot)
        routes[slot] = readRoute(list[slot], false).value_or(ModRoute{});
    return routes;
}

std::string serializeRoutes(const ModRoutes& routes) { return writeRoutes(routes, true).dump(); }

std::optional<MacroNames> parseMacroNames(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    return value.is_discarded() ? std::nullopt : readMacroNames(value);
}

std::string serializeMacroNames(const MacroNames& names) { return writeMacroNames(names).dump(); }

std::optional<ModCurves> parseModCurves(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    if (!value.is_object())
        return std::nullopt;
    ModCurves curves = defaultModCurves();
    for (int m = 0; m < kModulatorCount; ++m) {
        const auto it = value.find(std::string(modCurveKey(m)));
        if (it == value.end())
            continue;
        if (const auto curve = hba::core::readCurveJson(*it))
            curves[static_cast<std::size_t>(m)] = *curve;
    }
    return curves;
}

std::string serializeModCurves(const ModCurves& curves) {
    Json j = Json::object();
    for (int m = 0; m < kModulatorCount; ++m)
        j[std::string(modCurveKey(m))] = hba::core::writeCurveJson(curves[static_cast<std::size_t>(m)]);
    return j.dump();
}

std::string serializeEnvelopesAndPattern(const Patch& patch) {
    Json j = Json::object();
    writeEnvelopesAndPattern(j, patch.pitchCurve, patch.ampCurve, patch.pattern);
    return j.dump();
}

std::optional<Patch> parseEnvelopesAndPattern(std::string_view json) {
    try {
        const Json j = Json::parse(json);
        if (!j.is_object())
            return std::nullopt;
        Patch out;
        readEnvelopesAndPattern(j, out.pitchCurve, out.ampCurve, out.pattern);
        return out;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

} // namespace dt
