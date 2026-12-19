// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rc/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace rc {

namespace {
struct Format {
    static constexpr const auto& kParams = rc::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat{};
    static constexpr int kVersion = kPresetVersion;
    static constexpr std::string_view kOlder = "not a Hitglide preset this version reads";
    static constexpr std::string_view kCategory = "General";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return rc::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = rc::findParam(key);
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
    return id != ParamId::mixLock && id != ParamId::fire && id != ParamId::touchPlay;
}

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    return Codec::parse<Preset>(json, error);
}
std::string serialisePreset(const Preset& preset) { return Codec::serialise(preset); }

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }
std::optional<ModCurves> parseModCurves(std::string_view json) { return Codec::parseCurves(json, defaultModCurves()); }
std::string serialiseModCurves(const ModCurves& curves) { return Codec::serialiseCurves(curves); }

} // namespace rc
