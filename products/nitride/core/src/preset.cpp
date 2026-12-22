// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hl/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <string>

namespace hl {

namespace {

struct Format {
    static constexpr const auto& kParams = hl::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::fixed4;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kProduct = "nitride";
    static constexpr int kSchemaVersion = kPresetSchemaVersion;
    static constexpr std::string_view kDisplayName = "Nitride";

    static bool checkSchema(int, const hba::core::Json& root, std::string* error) {
        const auto params = root.find("params");
        const auto bank = params == root.end() ? std::string{} : hba::core::jsonStringOr(*params, "oscABank");
        if (std::ranges::find(choices::wavetableBank, bank) != choices::wavetableBank.end())
            return true;
        hba::core::setPresetError(error, "preset requires a known Osc A bank");
        return false;
    }
    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return hl::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<float> parseText(const ParamSpec& s, std::string_view text) { return parseValue(s, text); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource source) { return modSourceInfo(source).name; }
    static std::optional<ModDest> findDest(std::string_view key) { return findModDest(key); }
    static std::string_view destKey(ModDest dest) { return spec(Matrix::destInfo(dest).param).key; }
    static std::string curveKey(int lane) { return hba::core::curveKey(lane); }
};

using Codec = hba::core::PresetCodec<Format>;

} // namespace

std::string serializePreset(const Preset& preset) { return Codec::serialiseSchema(preset); }

std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error) {
    const auto root = Codec::parseJson(jsonText, error);
    if (!root)
        return std::nullopt;
    const auto version = root->find("schemaVersion");
    if (version == root->end() || !version->is_number_integer() || *version < kPresetSchemaVersion) {
        hba::core::setPresetError(error, "Nitride requires a version 2 preset with an Osc A bank");
        return std::nullopt;
    }
    if (*version > kPresetSchemaVersion) {
        hba::core::setPresetError(error, "preset requires a newer version of Nitride");
        return std::nullopt;
    }
    return Codec::readSchema<Preset>(*root, error);
}

std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseSchemaRoutes(routes); }

ModRoutes parseRoutes(std::string_view jsonText) { return Codec::parseSchemaRoutes<ModRoutes>(jsonText); }

std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

std::optional<MacroNames> parseMacroNames(std::string_view jsonText) {
    return Codec::parseNonEmptyNames(jsonText, defaultMacroNames());
}

} // namespace hl
