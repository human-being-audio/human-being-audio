// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/preset.h"

#include <hba/core/preset_codec.h>

namespace cn {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = cn::kParams;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::ignored;

    static std::optional<ParamId> findParam(std::string_view key) { return cn::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = cn::findParam(key);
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
        if (key == "autoCapture") {
            if (!value.is_boolean()) {
                hba::core::setPresetError(error, "\"autoCapture\" must be a boolean");
                return std::nullopt;
            }
            preset.autoCapture = value.get<bool>();
        } else if (!Codec::readFlat(key, value, preset, error)) {
            return std::nullopt;
        }
    }
    if (root->contains("modMatrix") && !root->contains("macroNames"))
        preset.macroNames = {};
    if (preset.params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::sculpt) ||
        preset.params.choice(ParamId::targetSource) == static_cast<int>(TargetSource::sculpt))
        preset.autoCapture = true;
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["name"] = preset.name;
    root["category"] = preset.category;
    if (preset.autoCapture)
        root["autoCapture"] = true;
    Codec::writeParams(root, preset.params);
    Codec::writeCurves(root, preset);
    Codec::writeMatrix(root, preset);
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

} // namespace cn
