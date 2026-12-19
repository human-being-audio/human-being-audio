// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vt/preset.h"

#include <hba/core/preset_codec.h>

#include <string>

namespace vt {

namespace {

struct Format {
    static constexpr const auto& kParams = vt::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::fixed4;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kProduct = "vitrelith";
    static constexpr int kSchemaVersion = kPresetSchemaVersion;
    static constexpr std::string_view kDisplayName = "Vitrelith";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return vt::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<float> parseText(const ParamSpec& s, std::string_view text) { return parseValue(s, text); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource source) { return modSourceInfo(source).name; }
    static std::optional<ModDest> findDest(std::string_view key) { return findModDest(key); }
    static std::string_view destKey(ModDest dest) { return specOf(Matrix::destInfo(dest).param).key; }
    static std::string curveKey(int lane) { return hba::core::curveKey(lane); }
};

using Codec = hba::core::PresetCodec<Format>;

hba::core::Json writeFreeCurvesJson(const FreeCurves& curves) {
    hba::core::Json obj = hba::core::Json::object();
    for (int lane = 0; lane < kFreeEgCount; ++lane)
        obj["free" + std::to_string(lane + 1)] = hba::core::writeCurveJson(curves[static_cast<std::size_t>(lane)]);
    return obj;
}

void readFreeCurvesJson(const hba::core::Json& obj, FreeCurves& out) {
    if (!obj.is_object())
        return;
    for (int lane = 0; lane < kFreeEgCount; ++lane) {
        const std::string key = "free" + std::to_string(lane + 1);
        if (const auto f = obj.find(key); f != obj.end())
            if (const auto c = hba::core::readCurveJson(*f))
                out[static_cast<std::size_t>(lane)] = *c;
    }
}

} // namespace

std::string serializePreset(const Preset& preset) {
    hba::core::Json root = Codec::writeSchema(preset);
    root["freeCurves"] = writeFreeCurvesJson(preset.freeCurves);
    return Codec::dump(root);
}

std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error) {
    const auto root = Codec::parseJson(jsonText, error);
    if (!root)
        return std::nullopt;
    auto out = Codec::readSchema<Preset>(*root, error);
    if (!out)
        return std::nullopt;
    if (const auto it = root->find("freeCurves"); it != root->end())
        readFreeCurvesJson(*it, out->freeCurves);
    return out;
}

std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseSchemaRoutes(routes); }

ModRoutes parseRoutes(std::string_view jsonText) { return Codec::parseSchemaRoutes<ModRoutes>(jsonText); }

std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

std::optional<MacroNames> parseMacroNames(std::string_view jsonText) {
    return Codec::parseNonEmptyNames(jsonText, defaultMacroNames());
}

std::string serialiseFreeCurves(const FreeCurves& curves) { return writeFreeCurvesJson(curves).dump(); }

FreeCurves parseFreeCurves(std::string_view jsonText) {
    FreeCurves out = defaultFreeCurves();
    const auto obj = hba::core::Json::parse(jsonText.begin(), jsonText.end(), nullptr, false);
    readFreeCurvesJson(obj, out);
    return out;
}

} // namespace vt
