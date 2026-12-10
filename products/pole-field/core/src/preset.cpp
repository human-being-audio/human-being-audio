// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pf/preset.h"

#include "pf/legacy.h"
#include "pf/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace pf {

namespace {
using Json = hba::core::Json;

struct Format {
    static constexpr const auto& kParams = pf::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::refused;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;
    static constexpr std::string_view kFormat = "pole-field-preset";
    static constexpr int kVersion = kPresetVersion;
    static constexpr std::string_view kOlder =
        "not a Pole Field preset (1.1's has no \"version\"; 1.2's has \"version\": 2 and \"params\")";
    static constexpr std::string_view kCategory = "General";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return pf::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = pf::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

std::optional<CornerSpec> readCorner(const Json& value) {
    if (!value.is_object()) return std::nullopt;
    CornerSpec out;
    if (value.contains("makeupDb") && value["makeupDb"].is_number())
        out.makeupDb = std::clamp(value["makeupDb"].get<float>(), -24.0f, 12.0f);
    if (!value.contains("stages") || !value["stages"].is_array() || value["stages"].size() != kNumStages)
        return std::nullopt;
    for (std::size_t i = 0; i < kNumStages; ++i) {
        const auto& s = value["stages"][i];
        if (!s.is_array() || s.size() != 4) return std::nullopt;
        for (std::size_t k = 0; k < 4; ++k)
            if (!s[k].is_number())
                return std::nullopt;
        out.stages[i] = {
            std::clamp(s[0].get<float>(), 30.0f, 18500.0f),
            std::clamp(s[1].get<float>(), 0.55f, 45.0f),
            std::clamp(s[2].get<float>(), 30.0f, 19500.0f),
            std::clamp(s[3].get<float>(), 0.55f, 24.0f),
        };
    }
    return out;
}

Json writeCorner(const CornerSpec& corner) {
    Json obj = Json::object();
    obj["makeupDb"] = corner.makeupDb;
    Json stages = Json::array();
    for (const auto& s : corner.stages)
        stages.push_back(Json::array({ s.poleHz, s.poleQ, s.zeroHz, s.zeroQ }));
    obj["stages"] = std::move(stages);
    return obj;
}

std::optional<ImprintData> readImprint(const Json& value) {
    if (!value.is_object())
        return std::nullopt;
    ImprintData out;
    // Multi-corner layout: { "slots": [ null | { makeupDb, stages }, ... ] }
    if (value.contains("slots") && value["slots"].is_array()) {
        const auto& arr = value["slots"];
        for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kNumImprintSlots); ++i) {
            if (arr[i].is_null())
                continue;
            const auto corner = readCorner(arr[i]);
            if (!corner)
                return std::nullopt;
            out.setSlot(static_cast<int>(i), *corner);
        }
        return out;
    }
    // Single-corner layout (written when only slot 0 is set): { "active": bool, "makeupDb": ..., "stages": [...] }
    const bool active = value.contains("active") && value["active"].is_boolean() && value["active"].get<bool>();
    if (!active)
        return out;
    const auto corner = readCorner(value);
    if (!corner)
        return std::nullopt;
    out.setSlot(0, *corner);
    return out;
}

Json writeImprint(const ImprintData& imprint) {
    Json obj = Json::object();
    const bool anyExtra = imprint.slotEnabled(1) || imprint.slotEnabled(2) || imprint.slotEnabled(3);
    if (!anyExtra) {
        // Single-corner layout: the corner's own fields sit beside "active".
        obj["active"] = imprint.slotEnabled(0);
        if (imprint.slotEnabled(0))
            obj.update(writeCorner(imprint.slotCorner(0)));
        return obj;
    }
    Json slots = Json::array();
    for (int i = 0; i < kNumImprintSlots; ++i) {
        if (imprint.slotEnabled(i))
            slots.push_back(writeCorner(imprint.slotCorner(i)));
        else
            slots.push_back(nullptr);
    }
    obj["slots"] = std::move(slots);
    return obj;
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept { return id != ParamId::quality; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    // Pole Field 1.1 wrote neither: its own keys at the top, in its own units, so its file is converted.
    if (!root->contains("version") && !root->contains("params"))
        return parseLegacyPreset(json, error);
    auto preset = Codec::read<Preset>(*root, error);
    if (preset && root->contains("imprint")) {
        const auto imprint = readImprint((*root)["imprint"]);
        if (!imprint) {
            hba::core::setPresetError(error, "bad imprint object");
            return std::nullopt;
        }
        preset->imprint = *imprint;
    }
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Codec::write(preset);
    if (preset.imprint.hasAny())
        root["imprint"] = writeImprint(preset.imprint);
    return Codec::dump(root);
}

std::optional<ImprintData> parseImprint(std::string_view json) {
    const Json value = Json::parse(json, nullptr, false);
    return value.is_discarded() ? std::nullopt : readImprint(value);
}

std::string serialiseImprint(const ImprintData& imprint) { return writeImprint(imprint).dump(); }

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace pf
