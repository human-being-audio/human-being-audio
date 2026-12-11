// SPDX-License-Identifier: AGPL-3.0-or-later
#include "tg/preset.h"

#include "tg/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace tg {

namespace {
using hba::core::cleanFloat;
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = kParamSpecs;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::refused;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;
    static constexpr std::string_view kFormat = "torus-glide-preset";
    static constexpr int kVersion = kPresetVersion;

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return tg::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = tg::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

Json writeMatrixJsonValue(const SceneMatrix& m) {
    Json scenes = Json::array();
    for (int s = 0; s < kSceneCount; ++s) {
        Json row = Json::array();
        for (int v = 0; v < kVoiceCount; ++v)
            row.push_back(cleanFloat(m.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)]));
        scenes.push_back(std::move(row));
    }
    return Json{{"custom", m.isCustom}, {"scenes", std::move(scenes)}};
}

std::optional<SceneMatrix> readMatrixJsonValue(const Json& value) {
    if (!value.is_object() || !value.contains("scenes") || !value["scenes"].is_array())
        return std::nullopt;
    const auto& scenes = value["scenes"];
    if (scenes.size() != static_cast<std::size_t>(kSceneCount))
        return std::nullopt;
    SceneMatrix m;
    m.isCustom = hba::core::jsonBoolOr(value, "custom", true);
    for (std::size_t s = 0; s < static_cast<std::size_t>(kSceneCount); ++s) {
        if (!scenes[s].is_array() || scenes[s].size() != static_cast<std::size_t>(kVoiceCount))
            return std::nullopt;
        for (std::size_t v = 0; v < static_cast<std::size_t>(kVoiceCount); ++v) {
            if (!scenes[s][v].is_number())
                return std::nullopt;
            m.offsets[s][v] = std::clamp(scenes[s][v].get<float>(), -24.0f, 48.0f);
        }
    }
    return m;
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::bypass && id != ParamId::padTouch && id != ParamId::padHold &&
           id != ParamId::touchPlay;
}

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (root->contains("version") && (*root)["version"].is_number_integer() &&
        (*root)["version"].get<int>() < kPresetVersion) {
        hba::core::setPresetError(error, "made by Torus Glide 2.1 or earlier: its values are in other units");
        return std::nullopt;
    }
    PresetData data;
    data.name = hba::core::jsonStringOr(*root, "name", {});
    data.category = hba::core::jsonStringOr(*root, "category", "General");
    const auto& params = root->contains("params") && (*root)["params"].is_object() ? (*root)["params"] : *root;
    if (!Codec::readParams(params, data.params, error, hba::core::Unknown::skip) ||
        !Codec::readMatrix(*root, data, error) || !Codec::readCurves(*root, data.curves, error))
        return std::nullopt;

    const auto matrix = root->contains("matrix") ? readMatrixJsonValue((*root)["matrix"]) : std::nullopt;
    data.matrix = matrix ? *matrix : matrixForPack(data.params.choice(ParamId::voicingPack));
    return data;
}

std::string serialisePresetJson(const PresetData& preset) {
    Json root = Codec::write(preset);
    if (preset.matrix.isCustom)
        root["matrix"] = writeMatrixJsonValue(preset.matrix);
    return Codec::dump(root);
}

std::optional<SceneMatrix> parseMatrixJson(std::string_view json) {
    const auto root = Json::parse(json, nullptr, false);
    if (root.is_discarded())
        return std::nullopt;
    return readMatrixJsonValue(root);
}

std::string serialiseMatrixJson(const SceneMatrix& matrix) { return writeMatrixJsonValue(matrix).dump(); }

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace tg
