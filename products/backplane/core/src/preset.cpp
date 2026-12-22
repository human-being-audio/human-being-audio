// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "bn/preset.h"
#include "bn/renamed.h"

#include <hba/core/preset_codec.h>

namespace bn {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = bn::kParams;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::ignored;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;

    static std::optional<ParamId> findParam(std::string_view key) { return bn::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = bn::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(mod + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    Preset preset;
    for (const auto& [key, value] : root->items()) {
        if (key == "lutCurve") {
            const auto curve = hba::core::readMapJson(value);
            if (!curve) {
                hba::core::setPresetError(error, "bad value for \"lutCurve\"");
                return std::nullopt;
            }
            preset.lutCurve = *curve;
        } else if (!Codec::readFlat(key, value, preset, error)) {
            return std::nullopt;
        }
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
    root["lutCurve"] = hba::core::writeMapJson(preset.lutCurve);
    Codec::writeCurves(root, preset);
    Codec::writeMatrix(root, preset);
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

MapCurve parseLutCurve(std::string_view json) {
    const Json root = Json::parse(json, nullptr, false);
    if (const auto parsed = hba::core::readMapJson(root))
        return *parsed;
    return defaultLutCurve();
}

std::string serialiseLutCurve(const MapCurve& curve) { return hba::core::writeMapJson(curve).dump(); }

} // namespace bn
