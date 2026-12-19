// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/preset.h"

#include "cl/groove_json.h"
#include "groove_json_detail.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace cl {

namespace {
using Json = hba::core::Json;

struct Format {
    static constexpr const auto& kParams = cl::kParams;
    static constexpr int kIndent = 2;
    static constexpr auto kFloats = hba::core::Floats::widened;
    static constexpr auto kVia = hba::core::Via::refused;

    static std::optional<ParamId> findParam(std::string_view key) { return cl::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return cl::sourceName(s); }
    static std::optional<ModDest> findDest(std::string_view key) { return cl::findDest(key); }
    static std::string_view destKey(ModDest d) { return cl::destKey(d); }
    static std::string curveKey(int motion) { return motionCurveKey(motion); }
};
using Codec = hba::core::PresetCodec<Format>;
} // namespace

std::string motionCurveKey(int motion) { return "motion" + std::to_string(motion + 1) + "Curve"; }

std::optional<Preset> parsePreset(std::string_view json, std::string* error) {
    const auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    const auto format = root->find("format");
    if (format == root->end() || !format->is_number_integer() || format->get<int>() < kGrooveFormat) {
        hba::core::setPresetError(error, std::string(kOldFormatError));
        return std::nullopt;
    }

    Preset preset;
    for (const auto& [key, value] : root->items()) {
        if (key == "format")
            continue;
        if (key == "bank") {
            const auto bank = detail::readGrooveBank(value, error);
            if (!bank)
                return std::nullopt;
            preset.bank = *bank;
        } else if (!Codec::readFlat(key, value, preset, error)) {
            return std::nullopt;
        }
    }
    return preset;
}

std::string serialisePreset(const Preset& preset) {
    Json root = Json::object();
    root["format"] = kGrooveFormat;
    if (!preset.name.empty())
        root["name"] = preset.name;
    if (!preset.category.empty())
        root["category"] = preset.category;
    const Params defaults;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (isPerformanceParam(static_cast<ParamId>(i)))
            continue; // the performer's hand, not the preset's
        if (preset.params.values[i] != defaults.values[i])
            root[std::string(kParams[i].key)] = Codec::writeValue(kParams[i], preset.params.values[i]);
    }
    if (std::any_of(preset.macroNames.begin(), preset.macroNames.end(), [](const auto& n) { return !n.empty(); }))
        root["macroNames"] = Codec::writeNames(preset.macroNames);
    if (std::any_of(preset.routes.begin(), preset.routes.end(), [](const ModRoute& r) { return r.active(); }))
        root["modMatrix"] = Codec::writeRoutes(preset.routes, false);
    const MotionCurves defaultCurves = defaultMotionCurves();
    for (int m = 0; m < kMotionCount; ++m) {
        const auto idx = static_cast<std::size_t>(m);
        if (!(preset.curves[idx] == defaultCurves[idx]))
            root[motionCurveKey(m)] = Codec::writeCurve(preset.curves[idx]);
    }
    root["bank"] = detail::writeGrooveBank(preset.bank);
    return Codec::dump(root);
}

std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, ModRoutes{}); }

} // namespace cl
