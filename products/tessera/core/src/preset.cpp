// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ts/preset.h"

#include <hba/core/preset_codec.h>

#include <string>

namespace ts {

namespace {

struct Format {
    static constexpr const auto& kParams = ts::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::fixed4;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kProduct = "tessera";
    static constexpr int kSchemaVersion = kPresetSchemaVersion;
    static constexpr std::string_view kDisplayName = "Delaunay";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return ts::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<float> parseText(const ParamSpec& s, std::string_view text) { return parseValue(s, text); }
    static std::optional<ModSource> findSource(std::string_view name) {
        // The 1.0 bank spells these out. The editor writes Wheel and Pressure.
        if (name == "Mod Wheel")
            return ModSource::wheel;
        if (name == "Aftertouch")
            return ModSource::pressure;
        return findModSource(name);
    }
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

} // namespace ts
