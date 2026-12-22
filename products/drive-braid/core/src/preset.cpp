// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "xd/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace xd {

namespace {
struct Format {
    static constexpr const auto& kParams = xd::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat = "drive-braid-preset";
    static constexpr int kVersion = kPresetVersion;
    static constexpr std::string_view kOlder = "not a Drive Braid preset this version reads";
    static constexpr std::string_view kCategory = "General";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) {
        const auto id = xd::findParam(key);
        return id == ParamId::monitor ? std::nullopt : id;
    }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = xd::findParam(key);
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

bool presetCarries(ParamId id) noexcept { return id != ParamId::quality && id != ParamId::monitor; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (hba::core::jsonStringOr(*root, "format") != Format::kFormat) {
        hba::core::setPresetError(error, "Expected a Drive Braid preset.");
        return std::nullopt;
    }
    return Codec::read<Preset>(*root, error);
}
std::string serialisePreset(const Preset& preset) {
    auto root = Codec::write(preset);
    // Keep the original factory files canonical. Once edited, save even the points of a dormant Draw curve.
    const auto extension =
        std::span{kParams}.subspan(static_cast<std::size_t>(ParamId::shape), 1 + kBandWet.size() + kPoints.size());
    if (std::all_of(extension.begin(), extension.end(), [&](const auto& s) { return preset.params[s.id] == s.def; }))
        for (const auto& s : extension)
            root["params"].erase(std::string(s.key));
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace xd
