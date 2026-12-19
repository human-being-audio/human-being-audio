// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace tf {

namespace {
struct Format {
    static constexpr const auto& kParams = tf::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat = "tract-form-4-preset";
    static constexpr int kVersion = kPresetSchemaVersion;
    static constexpr std::string_view kOlder = "not a Tract Form preset this version reads";
    static constexpr std::string_view kCategory = "General";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return tf::findParam(key); }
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

std::string Preset::searchTerms() const {
    std::string terms = genre;
    if (bpm)
        terms += " " + std::to_string(bpm) + " bpm";
    if (genre == "Drum & Bass" || genre == "Liquid DnB" || genre == "Neurofunk" || genre == "Jungle" ||
        genre == "Ragga Jungle")
        terms += " dnb drum and bass d&b";
    if (genre.find("Break") != std::string::npos)
        terms += " breaks breakbeat";
    if (category == "Riffs" || category == "Melodies")
        terms += " sequence pattern";
    if (category == "Arps")
        terms += " arpeggio pattern";
    return terms;
}

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (hba::core::jsonStringOr(*root, "format", {}) != Format::kFormat) {
        hba::core::setPresetError(error, "Expected a Tract Form preset");
        return std::nullopt;
    }
    auto result = Codec::read<Preset>(*root, error);
    if (!result)
        return std::nullopt;
    result->genre = hba::core::jsonStringOr(*root, "genre");
    if (root->contains("bpm")) {
        const auto& tempo = (*root)["bpm"];
        if (!tempo.is_number_integer() || tempo < 20 || tempo > 400) {
            hba::core::setPresetError(error, "Use a whole tempo from 20 to 400 BPM");
            return std::nullopt;
        }
        result->bpm = tempo.get<int>();
    }
    if (!root->contains("fseq"))
        return result;
    const auto& lanes = (*root)["fseq"];
    if (!lanes.is_array() || lanes.size() != kLanes.size()) {
        hba::core::setPresetError(error, "Fseq needs Jaw, Tongue, Breath and Level");
        return std::nullopt;
    }
    for (std::size_t i = 0; i < kLanes.size(); ++i) {
        const auto curve = hba::core::readCurveJson(lanes[i]);
        if (!curve || !curve->count) {
            hba::core::setPresetError(error, "Invalid Fseq curve for " + std::string(kLanes[i]));
            return std::nullopt;
        }
        result->sequence[i] = *curve;
    }
    return result;
}
std::string serializePreset(const Preset& preset) {
    auto root = Codec::write(preset);
    if (!preset.genre.empty())
        root["genre"] = preset.genre;
    if (preset.bpm)
        root["bpm"] = preset.bpm;
    for (const auto& lane : preset.sequence)
        root["fseq"].push_back(Codec::writeCurve(lane));
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace tf
