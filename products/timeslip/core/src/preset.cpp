// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>

namespace tl {

namespace {
struct Format {
    static constexpr const auto& kParams = tl::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kFormat = "timeslip-preset";
    static constexpr int kVersion = kPresetVersion;
    static constexpr std::string_view kOlder = "not a Timeslip preset this version reads";
    static constexpr std::string_view kCategory = "Signature";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return tl::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = tl::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

hba::core::Json writeSlotBankJson(const SlotBank& slots) {
    hba::core::Json arr = hba::core::Json::array();
    for (int i = 0; i < kSlotCount; ++i) {
        const auto& s = slots[static_cast<std::size_t>(i)];
        hba::core::Json item = hba::core::Json::object();
        item["name"] = std::string(s.name.view());
        item["time"] = hba::core::cleanPoints(hba::core::writeCurveJson(s.timeCurve));
        item["gate"] = hba::core::cleanPoints(hba::core::writeCurveJson(s.gateCurve));
        if (std::abs(s.pitchOffsetSt) > 1.0e-4f)
            item["pitch"] = hba::core::cleanFloat(s.pitchOffsetSt);
        if (s.cycleOverride >= 0 && s.cycleOverride < static_cast<int>(kCycleLenQuarters.size()))
            item["cycle"] = s.cycleOverride;
        arr.push_back(std::move(item));
    }
    return arr;
}

SlotBank readSlotBankJson(const hba::core::Json& arr) {
    SlotBank slots = defaultSlotBank();
    if (!arr.is_array())
        return slots;
    const int n = std::min(kSlotCount, static_cast<int>(arr.size()));
    for (int i = 0; i < n; ++i) {
        const auto& item = arr[static_cast<std::size_t>(i)];
        if (!item.is_object())
            continue;
        auto& dst = slots[static_cast<std::size_t>(i)];
        if (const auto it = item.find("name"); it != item.end() && it->is_string())
            dst.name.assign(it->get<std::string>());
        if (const auto it = item.find("time"); it != item.end())
            if (const auto parsed = hba::core::readCurveJson(*it))
                dst.timeCurve = *parsed;
        if (const auto it = item.find("gate"); it != item.end())
            if (const auto parsed = hba::core::readCurveJson(*it))
                dst.gateCurve = *parsed;
        if (const auto it = item.find("pitch"); it != item.end() && it->is_number())
            dst.pitchOffsetSt = std::clamp(it->get<float>(), -24.0f, 24.0f);
        else
            dst.pitchOffsetSt = 0.0f;
        if (const auto it = item.find("cycle"); it != item.end() && it->is_number_integer()) {
            const int c = it->get<int>();
            dst.cycleOverride = (c >= 0 && c < static_cast<int>(kCycleLenQuarters.size())) ? c : -1;
        } else {
            dst.cycleOverride = -1;
        }
    }
    return slots;
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept { return id != ParamId::quality; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    if (hba::core::jsonStringOr(*root, "format") != Format::kFormat) {
        hba::core::setPresetError(error, "Expected a Timeslip preset.");
        return std::nullopt;
    }
    auto parsed = Codec::read<Preset>(*root, error);
    if (!parsed)
        return std::nullopt;
    if (const auto it = root->find("slots"); it != root->end())
        parsed->slots = readSlotBankJson(*it);
    else
        parsed->slots = defaultSlotBank();
    return parsed;
}

std::string serialisePreset(const Preset& preset) {
    auto root = Codec::write(preset);
    root["slots"] = writeSlotBankJson(preset.slots);
    return Codec::dump(root);
}

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

SlotBank parseSlotBank(std::string_view json) {
    const auto parsed = hba::core::Json::parse(json.begin(), json.end(), nullptr, false);
    if (parsed.is_discarded())
        return defaultSlotBank();
    return readSlotBankJson(parsed);
}

std::string serialiseSlotBank(const SlotBank& slots) { return writeSlotBankJson(slots).dump(); }

} // namespace tl
