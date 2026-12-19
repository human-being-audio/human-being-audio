// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/preset.h"

#include "ln/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace ln {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = ln::kParams;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::ignored;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;

    static std::optional<ParamId> findParam(std::string_view key) { return ln::findParam(key); }
    // Touch Play is the player's, and a preset that named it would not open in Lineage before it.
    static bool carries(ParamId id) { return id != ParamId::touchPlay; }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = ln::findParam(key);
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
        if (key == "autoPrint") {
            if (!value.is_boolean()) {
                hba::core::setPresetError(error, "\"autoPrint\" must be a boolean");
                return std::nullopt;
            }
            preset.autoPrint = value.get<bool>();
        } else if (key == "printRoot") {
            if (!value.is_number_integer()) {
                hba::core::setPresetError(error, "\"printRoot\" must be an integer MIDI note");
                return std::nullopt;
            }
            preset.printRoot = std::clamp(value.get<int>(), 12, 84);
        } else if (key == "printStacks") {
            if (!value.is_number_integer()) {
                hba::core::setPresetError(error, "\"printStacks\" must be an integer");
                return std::nullopt;
            }
            preset.printStacks = std::clamp(value.get<int>(), 0, 2);
        } else if (!Codec::readFlat(key, value, preset, error)) {
            return std::nullopt;
        }
    }
    if (root->contains("modMatrix") && !root->contains("macroNames"))
        preset.macroNames = {};
    if (preset.params[ParamId::genMix] > 0.01f)
        preset.autoPrint = true;
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["name"] = preset.name;
    root["category"] = preset.category;
    if (preset.autoPrint || preset.params[ParamId::genMix] > 0.01f)
        root["autoPrint"] = true;
    if (preset.printRoot != kDefaultPrintRoot)
        root["printRoot"] = preset.printRoot;
    if (preset.printStacks > 0)
        root["printStacks"] = std::clamp(preset.printStacks, 0, 2);
    Codec::writeParams(root, preset.params);
    Codec::writeCurves(root, preset);
    Codec::writeMatrix(root, preset);
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }

} // namespace ln
