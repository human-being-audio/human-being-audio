// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dp/preset.h"

#include "dp/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace dp {

namespace {
struct Format {
    static constexpr const auto& kParams = dp::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat = "diptych-preset";
    static constexpr int kVersion = kPresetVersion;
    static constexpr std::string_view kOlder = "not a Diptych preset this version reads";
    static constexpr std::string_view kCategory = "General";
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return dp::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = dp::findParam(key);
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

bool presetCarries(ParamId id) noexcept { return id != ParamId::quality; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    return Codec::parse<Preset>(json, error);
}
std::string serialisePreset(const Preset& preset) {
    auto root = Codec::write(preset);
    // Studio is implicit so an existing preset saves byte for byte, including after a change back to Studio.
    for (int f = 0; f < kFilterCount; ++f) {
        const auto id = instrumentParam(f);
        if (preset.params.choice(id) == 0)
            root["params"].erase(std::string(spec(id).key));
    }
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace dp
