// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hx/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace hx {

namespace {
struct Format {
    static constexpr const auto& kParams = hx::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat = "hba-3x12-preset";
    static constexpr int kVersion = kPresetSchemaVersion;
    static constexpr std::string_view kOlder = "not an HBA-3X12 preset this version reads";
    static constexpr std::string_view kCategory = "General";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return hx::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) { return findModDest(key); }
    static std::string_view destKey(ModDest d) { return spec(Matrix::destInfo(d).param).key; }
    static std::string curveKey(int mod) { return "mod" + std::to_string(mod + 1) + "Curve"; }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;
} // namespace

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (hba::core::jsonStringOr(*root, "format", {}) != Format::kFormat) {
        hba::core::setPresetError(error, "Expected an HBA-3X12 preset");
        return std::nullopt;
    }
    return Codec::read<Preset>(*root, error);
}
std::string serializePreset(const Preset& preset) {
    auto root = Codec::write(preset);
    // The old bank has a flat rhythm. Only store deviations, including steps past the loop end.
    for (const auto& row : kParams)
        if (row.id >= ParamId::arpLength && row.id <= ParamId::arpStep16 && preset.params[row.id] == row.def)
            root["params"].erase(std::string(row.key));
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace hx
