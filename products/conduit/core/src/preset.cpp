// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cd/preset.h"

#include <hba/core/preset_codec.h>

namespace cd {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = cd::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::refused;

    static std::optional<ParamId> findParam(std::string_view key) { return cd::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = cd::findParam(key);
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
    for (const auto& [key, value] : root->items())
        if (!Codec::readFlat(key, value, preset, error))
            return std::nullopt;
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

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

} // namespace cd
