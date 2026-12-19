// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/preset.h"

#include "pv/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace pv {

namespace {
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = kParamSpecs;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::refused;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;
    static constexpr std::string_view kFormat = "prism-vein-preset";
    static constexpr int kVersion = kPresetVersion;

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return pv::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = pv::findParam(key);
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

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::latencyMode && id != ParamId::demo;
}

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (!root->contains("version") || !(*root)["version"].is_number_integer() ||
        (*root)["version"].get<int>() < kPresetVersion) {
        hba::core::setPresetError(error, "made by Prism Vein 1.0: its engines and parameters are not this one's");
        return std::nullopt;
    }
    PresetData data;
    data.name = hba::core::jsonStringOr(*root, "name", {});
    data.category = hba::core::jsonStringOr(*root, "category", "Color");

    if (root->contains("params")) {
        const auto& params = (*root)["params"];
        if (!params.is_object()) {
            hba::core::setPresetError(error, "\"params\" must be an object");
            return std::nullopt;
        }
        if (!Codec::readParams(params, data.params, error, hba::core::Unknown::refuse))
            return std::nullopt;
    }
    if (root->contains("chords")) {
        const auto chords = parseChordsJson((*root)["chords"].dump());
        if (!chords) {
            hba::core::setPresetError(error, "\"chords\" must be up to four lists of note names, root first");
            return std::nullopt;
        }
        data.chords = *chords;
    }
    if (!Codec::readMatrix(*root, data, error) || !Codec::readCurves(*root, data.curves, error))
        return std::nullopt;
    return data;
}

std::string serialisePresetJson(const PresetData& preset) {
    Json root = Codec::writeHead(preset);
    root["chords"] = Json::parse(serialiseChordsJson(preset.chords));
    Codec::writeMatrix(root, preset);
    Codec::writeCurves(root, preset);
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace pv
