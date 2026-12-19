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
    static constexpr std::string_view kProduct = "halide";
    static constexpr int kSchemaVersion = kPresetSchemaVersion;
    static constexpr std::string_view kDisplayName = "Nitride";

    static int schemaVersion(const Preset& preset) {
        return preset.params.choice(ParamId::oscABank) == 0 ? 1 : kPresetSchemaVersion;
    }
    static bool checkSchema(int version, const hba::core::Json& root, std::string* error) {
        if (version != 2)
            return true;
        const auto params = root.find("params");
        const auto bank = params == root.end() ? std::string{} : hba::core::jsonStringOr(*params, "oscABank");
        if (std::ranges::find(choices::wavetableBank, bank) != choices::wavetableBank.end())
            return true;
        hba::core::setPresetError(error, "preset requires a known Osc A bank");
        return false;
    }
    static bool carries(ParamId id) { return presetCarries(id); }
    static bool carries(const Params& params, ParamId id) {
        return presetCarries(id) && !(id == ParamId::oscABank && params.choice(ParamId::oscABank) == 0);
    }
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
    return Codec::parseSchema<Preset>(jsonText, error);
}

std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseSchemaRoutes(routes); }

ModRoutes parseRoutes(std::string_view jsonText) { return Codec::parseSchemaRoutes<ModRoutes>(jsonText); }

std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

std::optional<MacroNames> parseMacroNames(std::string_view jsonText) {
    return Codec::parseNonEmptyNames(jsonText, defaultMacroNames());
}

} // namespace hl
