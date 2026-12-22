// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>

namespace dt {

namespace {
using hba::core::cleanFloat;
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = kParamSpecs;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::refused;

    static std::optional<ParamId> findParam(std::string_view key) { return dt::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = dt::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return std::string(modCurveKey(mod)); }
    static bool playsCurve(const Params&, int) { return true; }
};
using Codec = hba::core::PresetCodec<Format>;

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

// Kick Stencil 1.x: Beater Hz and Noise Hz were scaled by velocity in the engine, and the decays were time
// constants. Each value is read in its 1.x range, then rescaled.
void convertLegacy(Preset& out, const Json& root) {
    const auto readOld = [&root](std::string_view key, float lo, float hi, float def) {
        const auto it = root.find(std::string(key));
        if (it == root.end() || !it->is_number())
            return def;
        const float v = it->get<float>();
        return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
    };
    const auto set = [&out](ParamId id, float value) { out.params[id] = clampValue(spec(id), value); };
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
    Codec::writeParams(j, preset.params);
    Codec::writeMatrix(j, preset);
    Codec::writeCurves(j, preset);
    writeEnvelopesAndPattern(j, preset.pitchCurve, preset.ampCurve, preset.pattern);
    return Codec::dump(j);
}

std::optional<Preset> parsePreset(std::string_view jsonText, std::string* errorOut) {
    try {
        const Json j = Json::parse(jsonText);
        if (!j.is_object()) {
            hba::core::setPresetError(errorOut, "preset root must be a JSON object");
            return std::nullopt;
        }
        Preset out;
        out.name = hba::core::jsonStringOr(j, "name", out.name);
        out.category = hba::core::jsonStringOr(j, "category", out.category);
        if (!Codec::readParams(j, out.params, errorOut, hba::core::Unknown::skip))
            return std::nullopt;
        if (!j.contains("modMatrix"))
            convertLegacy(out, j);
        else if (!Codec::readRoutes(j["modMatrix"], out.routes, errorOut))
            return std::nullopt;
        if ((j.contains("macroNames") && !Codec::readNames(j["macroNames"], out.macroNames, errorOut)) ||
            !Codec::readCurves(j, out.curves, errorOut))
            return std::nullopt;
        readEnvelopesAndPattern(j, out.pitchCurve, out.ampCurve, out.pattern);
        return out;
    } catch (const std::exception& e) {
        hba::core::setPresetError(errorOut, e.what());
        return std::nullopt;
    }
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serializeRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serializeMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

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
