// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vr/preset.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace vr {

namespace {

struct Format {
    static constexpr const auto& kParams = vr::kParams;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::fixed4;
    static constexpr auto kVia = hba::core::Via::read;
    static constexpr std::string_view kProduct = "varactor";
    static constexpr int kSchemaVersion = kPresetSchemaVersion;
    static constexpr std::string_view kDisplayName = "Varactor";

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return vr::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<float> parseText(const ParamSpec& s, std::string_view text) { return parseValue(s, text); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource source) { return modSourceInfo(source).name; }
    static std::optional<ModDest> findDest(std::string_view key) { return findModDest(key); }
    static std::string_view destKey(ModDest dest) { return specOf(Matrix::destInfo(dest).param).key; }
    static std::string curveKey(int lane) { return hba::core::curveKey(lane); }
};

using Codec = hba::core::PresetCodec<Format>;

hba::core::Json writeSeqJson(const SeqPattern& seq) {
    using hba::core::Json;
    Json arr = Json::array();
    for (int i = 0; i < kSeqMaxSteps; ++i) {
        const auto s = clampStep(seq.steps[static_cast<std::size_t>(i)]);
        Json item;
        item["on"] = s.active;
        item["semi"] = static_cast<int>(s.semi);
        if (s.accent)
            item["accent"] = true;
        if (s.slide)
            item["slide"] = true;
        if (s.ratchet > 1)
            item["ratchet"] = static_cast<int>(s.ratchet);
        if (s.prob < 100)
            item["prob"] = static_cast<int>(s.prob);
        if (std::abs(s.foldLock) > 1e-4f)
            item["fold"] = std::round(static_cast<double>(s.foldLock) * 1000.0) / 1000.0;
        if (std::abs(s.cutoffLock) > 1e-4f)
            item["cut"] = std::round(static_cast<double>(s.cutoffLock) * 1000.0) / 1000.0;
        if (s.pingLock > 1e-4f)
            item["ping"] = std::round(static_cast<double>(s.pingLock) * 1000.0) / 1000.0;
        arr.push_back(std::move(item));
    }
    return arr;
}

void readSeqJson(const hba::core::Json& arr, SeqPattern& out) {
    if (!arr.is_array())
        return;
    out = SeqPattern{};
    for (std::size_t i = 0; i < arr.size() && i < static_cast<std::size_t>(kSeqMaxSteps); ++i) {
        const auto& item = arr[i];
        if (!item.is_object())
            continue;
        SeqStep s{};
        if (const auto it = item.find("on"); it != item.end() && it->is_boolean())
            s.active = it->get<bool>();
        if (const auto it = item.find("semi"); it != item.end() && it->is_number())
            s.semi =
                static_cast<std::int8_t>(std::clamp<int>(static_cast<int>(std::lround(it->get<double>())), -24, 24));
        if (const auto it = item.find("accent"); it != item.end() && it->is_boolean())
            s.accent = it->get<bool>();
        if (const auto it = item.find("slide"); it != item.end() && it->is_boolean())
            s.slide = it->get<bool>();
        if (const auto it = item.find("ratchet"); it != item.end() && it->is_number())
            s.ratchet =
                static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(it->get<double>())), 1, 4));
        if (const auto it = item.find("prob"); it != item.end() && it->is_number())
            s.prob =
                static_cast<std::uint8_t>(std::clamp<int>(static_cast<int>(std::lround(it->get<double>())), 0, 100));
        if (const auto it = item.find("fold"); it != item.end() && it->is_number())
            s.foldLock = it->get<float>();
        if (const auto it = item.find("cut"); it != item.end() && it->is_number())
            s.cutoffLock = it->get<float>();
        if (const auto it = item.find("ping"); it != item.end() && it->is_number())
            s.pingLock = it->get<float>();
        out.steps[i] = clampStep(s);
    }
}

} // namespace

std::string serializePreset(const Preset& preset) {
    hba::core::Json root = Codec::writeSchema(preset);
    root["sequence"] = writeSeqJson(preset.sequence);
    return Codec::dump(root);
}

std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error) {
    const auto root = Codec::parseJson(jsonText, error);
    if (!root)
        return std::nullopt;
    auto out = Codec::readSchema<Preset>(*root, error);
    if (!out)
        return std::nullopt;
    if (const auto it = root->find("sequence"); it != root->end())
        readSeqJson(*it, out->sequence);
    return out;
}

std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseSchemaRoutes(routes); }

ModRoutes parseRoutes(std::string_view jsonText) { return Codec::parseSchemaRoutes<ModRoutes>(jsonText); }

std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

std::optional<MacroNames> parseMacroNames(std::string_view jsonText) {
    return Codec::parseNonEmptyNames(jsonText, defaultMacroNames());
}

std::string serialiseSequence(const SeqPattern& seq) { return writeSeqJson(seq).dump(); }

SeqPattern parseSequence(std::string_view jsonText) {
    SeqPattern out = defaultSeqPattern();
    const auto arr = hba::core::Json::parse(jsonText.begin(), jsonText.end(), nullptr, false);
    readSeqJson(arr, out);
    return out;
}

} // namespace vr
