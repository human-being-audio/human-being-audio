// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/preset.h"

#include "lc/legacy.h"
#include "lc/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <cmath>

namespace lc {

namespace {
struct Format {
    static constexpr const auto& kParams = kParamSpecs;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::refused;
    static constexpr std::string_view kFormat = "livecut-redux-preset";
    static constexpr int kVersion = kPresetVersion;

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return lc::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    // 2.0's Fade is 2.1's Declick.
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = lc::findParam(key == "fade" ? std::string_view("declick") : key);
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

bool presetCarries(ParamId id) noexcept { return !isPerformanceParameter(id) && id != ParamId::syncSamples; }

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    // Livecut Redux 2.0 wrote neither: its own keys, in its own units, so its file is converted, not read as this one.
    if (!root->contains("format") && !root->contains("version"))
        return parseLegacyPreset(json, error);
    if (hba::core::jsonStringOr(*root, "format", {}) != Format::kFormat || !root->contains("version") ||
        !(*root)["version"].is_number_integer() || (*root)["version"].get<int>() < kPresetVersion) {
        hba::core::setPresetError(error, "not a Livecut Redux preset (2.0's has no \"format\"; 2.1's is "
                                         "\"livecut-redux-preset\", version 3)");
        return std::nullopt;
    }
    PresetData data;
    data.name = hba::core::jsonStringOr(*root, "name", {});
    data.category = hba::core::jsonStringOr(*root, "category", "General");

    const auto& paramsObj = root->contains("params") && (*root)["params"].is_object() ? (*root)["params"] : *root;
    const bool hasDeclick = paramsObj.contains("declick");
    std::optional<Procedure> readerOverride;
    for (const auto& [key, val] : paramsObj.items()) {
        if (key == "fade" && !hasDeclick) {
            const auto parsed = Codec::readValue(spec(ParamId::declick), val);
            if (!parsed) {
                hba::core::setPresetError(error, "bad value for \"fade\"");
                return std::nullopt;
            }
            data.params[ParamId::declick] = *parsed;
            continue;
        }
        if (key == "reader") {
            if (val.is_string()) {
                const auto s = val.get<std::string>();
                if (s == "Grain")
                    readerOverride = Procedure::flip;
                else if (s == "Tape")
                    readerOverride = Procedure::tape;
            } else if (val.is_number()) {
                const int idx = static_cast<int>(std::lround(val.get<double>()));
                if (idx == 1)
                    readerOverride = Procedure::flip;
                else if (idx == 2)
                    readerOverride = Procedure::tape;
            }
            continue;
        }
        const auto id = findParam(key);
        if (!id || !presetCarries(*id))
            continue; // a key another version wrote, or the performer's hand
        const auto parsed = Codec::readValue(spec(*id), val);
        if (!parsed) {
            hba::core::setPresetError(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        data.params[*id] = *parsed;
    }
    if (readerOverride)
        data.params.set(ParamId::procedure, static_cast<float>(*readerOverride));

    if (data.params.choice(ParamId::procedure) == static_cast<int>(Procedure::tape) &&
        !paramsObj.contains("tapeLayout"))
        data.params.set(ParamId::tapeLayout, static_cast<float>(TapeLayout::cycle));

    if (!Codec::readMatrix(*root, data, error) || !Codec::readCurves(*root, data.curves, error))
        return std::nullopt;
    return data;
}

std::string serialisePresetJson(const PresetData& preset) { return Codec::serialise(preset); }

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace lc
