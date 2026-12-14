// SPDX-License-Identifier: AGPL-3.0-or-later
#include "tg/preset.h"

#include "tg/renamed.h"

#include <hba/core/preset_codec.h>

#include <algorithm>
#include <cmath>

namespace tg {

namespace {
using hba::core::cleanFloat;
using hba::core::Json;

struct Format {
    static constexpr const auto& kParams = kParamSpecs;
    static constexpr int kIndent = 4;
    static constexpr auto kFloats = hba::core::Floats::shortest;
    static constexpr auto kVia = hba::core::Via::refused;
    static constexpr std::span<const hba::core::Renamed> kRenamed = kRenamedLabels;
    static constexpr std::string_view kFormat = "torus-glide-preset";
    static constexpr int kVersion = kPresetVersion;

    static bool carries(ParamId id) { return presetCarries(id); }
    static std::optional<ParamId> findParam(std::string_view key) { return tg::findParam(key); }
    static float clamp(const ParamSpec& s, float value) { return clampValue(s, value); }
    static std::optional<ModSource> findSource(std::string_view name) { return findModSource(name); }
    static std::string_view sourceName(ModSource s) { return modSourceInfo(s).name; }
    static std::optional<ModDest> findDest(std::string_view key) {
        const auto id = tg::findParam(key);
        return id ? modDestFor(*id) : std::nullopt;
    }
    static std::string_view destKey(ModDest d) { return spec(modDestInfo(d).param).key; }
    static std::string curveKey(int mod) { return modCurveKey(mod); }
    static bool playsCurve(const Params& params, int mod) {
        return params.choice(modParam(mod, ModField::shape)) == static_cast<int>(ModShape::custom);
    }
};
using Codec = hba::core::PresetCodec<Format>;

Json writeMatrixJsonValue(const SceneMatrix& m) {
    Json scenes = Json::array();
    for (int s = 0; s < kSceneCount; ++s) {
        Json row = Json::array();
        for (int v = 0; v < kVoiceCount; ++v)
            row.push_back(cleanFloat(m.offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)]));
        scenes.push_back(std::move(row));
    }
    return Json{{"custom", m.isCustom}, {"scenes", std::move(scenes)}};
}

std::optional<SceneMatrix> readMatrixJsonValue(const Json& value) {
    if (!value.is_object() || !value.contains("scenes") || !value["scenes"].is_array())
        return std::nullopt;
    const auto& scenes = value["scenes"];
    if (scenes.size() != static_cast<std::size_t>(kSceneCount))
        return std::nullopt;
    SceneMatrix m;
    m.isCustom = hba::core::jsonBoolOr(value, "custom", true);
    for (std::size_t s = 0; s < static_cast<std::size_t>(kSceneCount); ++s) {
        if (!scenes[s].is_array() || scenes[s].size() != static_cast<std::size_t>(kVoiceCount))
            return std::nullopt;
        for (std::size_t v = 0; v < static_cast<std::size_t>(kVoiceCount); ++v) {
            if (!scenes[s][v].is_number())
                return std::nullopt;
            m.offsets[s][v] = std::clamp(scenes[s][v].get<float>(), -24.0f, 48.0f);
        }
    }
    return m;
}

// Torus Glide 2.0 and earlier wrote version 1: percentages as 0..100, Attack, Release and Key Glide as time constants
// (today's are the times they take), and two drawn lanes, each with a rate, a depth and one target, where today has
// the Motion modulators and the matrix. Its 36 factory presets moved the same way.
constexpr std::array<std::string_view, 14> kLegacyPercent{"bellWidth", "phaseOffset", "morph",     "gravity",
                                                          "stagger",   "width",       "space",     "subAnchor",
                                                          "subWarmth", "drive",       "filterRes", "rissetGate",
                                                          "padX",      "padY"};
constexpr std::array<std::pair<std::string_view, double>, 3> kLegacyTimes{
    {{"attackMs", kAttackTimeConstants}, {"glideMs", kAttackTimeConstants}, {"releaseMs", kReleaseTimeConstants}}};
constexpr std::array<std::string_view, 3> kLegacyModes{"Spiral", "Copedent", "Mobius"};
constexpr std::array<std::string_view, 7> kLegacyTargets{"Morph",   "Bell Center", "Filter", "Drive",
                                                         "Gravity", "Risset Gate", "Space"};
constexpr std::array<ParamId, 7> kLegacyTargetParams{ParamId::morph,   ParamId::bellCenter, ParamId::filterHz,
                                                     ParamId::drive,   ParamId::gravity,    ParamId::rissetGate,
                                                     ParamId::space};

struct LegacyLane {
    std::array<std::string_view, 6> rates;
    std::array<double, 6> quarters;
    // What a preset that left the lane out played.
    int rate;
    float depth;
    int target;
};
constexpr std::array<LegacyLane, 2> kLegacyLanes{{
    {{"1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars"}, {2.0, 4.0, 8.0, 16.0, 32.0, 64.0}, 3, 100.0f, 0},
    {{"1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "8 Bars"}, {1.0, 2.0, 4.0, 8.0, 16.0, 32.0}, 3, 30.0f, 2},
}};

// A choice that a version-1 preset names by its label and a session by its index.
std::optional<int> legacyChoice(const Json& value, std::span<const std::string_view> labels) {
    if (value.is_string()) {
        const auto at = std::find(labels.begin(), labels.end(), value.get_ref<const std::string&>());
        return at == labels.end() ? std::nullopt : std::optional<int>(static_cast<int>(at - labels.begin()));
    }
    if (value.is_number() && std::isfinite(value.get<double>()))
        return std::clamp(static_cast<int>(std::lround(value.get<double>())), 0, static_cast<int>(labels.size()) - 1);
    return std::nullopt;
}

Json takeKey(Json& object, const std::string& key) {
    if (!object.contains(key))
        return {};
    Json value = std::move(object[key]);
    object.erase(key);
    return value;
}

ModRoute legacyRoute(int mod, ParamId target, float depth, bool morphAuto) {
    ModRoute route;
    route.source = static_cast<ModSource>(static_cast<int>(ModSource::mod1) + mod);
    route.dest = *modDestFor(target);
    route.amount = depth;
    // The lane moved the Risset gate, and Morph under Auto-Morph, from zero by the lane's upper half; a Morph lane
    // without Auto-Morph swung half its depth either side.
    if (target == ParamId::rissetGate || (target == ParamId::morph && morphAuto))
        route.map = unipolarMap();
    else if (target == ParamId::morph)
        route.amount *= 0.5f;
    return route;
}

// Rewrites a version-1 preset as version 2 holds it and answers its lanes' routes.
std::array<ModRoute, 2> upgradeVersion1(Json& root) {
    Json& params = root.contains("params") && root["params"].is_object() ? root["params"] : root;
    for (const auto key : kLegacyPercent)
        if (const auto at = params.find(key); at != params.end() && at->is_number())
            *at = at->get<double>() / 100.0;
    for (const auto& [key, constants] : kLegacyTimes)
        if (const auto at = params.find(key); at != params.end() && at->is_number())
            *at = at->get<double>() * constants;
    // 2.0 chose the pad's program from the mode when a preset named none.
    if (!params.contains("padProgram")) {
        const int mode = params.contains("mode") ? legacyChoice(params["mode"], kLegacyModes).value_or(0) : 0;
        params["padProgram"] = std::string(choices::padProgram[mode == 1 ? 2 : mode == 2 ? 1 : 0]);
    }
    const Json morphAuto = params.contains("morphAuto") ? params["morphAuto"] : Json(true);
    const bool morphAutoOn = morphAuto.is_boolean() ? morphAuto.get<bool>()
                                                    : !morphAuto.is_number() || morphAuto.get<double>() >= 0.5;
    std::array<ModRoute, 2> routes{};
    for (int mod = 0; mod < 2; ++mod) {
        const auto& lane = kLegacyLanes[static_cast<std::size_t>(mod)];
        const std::string name = "lane" + std::to_string(mod + 1);
        const int rate = legacyChoice(takeKey(params, name + "Rate"), lane.rates).value_or(lane.rate);
        const Json depthValue = takeKey(params, name + "Depth");
        const float depth =
            depthValue.is_number() && std::isfinite(depthValue.get<double>())
                ? std::clamp(depthValue.get<float>(), -100.0f, 100.0f)
                : lane.depth;
        const int target = legacyChoice(takeKey(params, name + "Target"), kLegacyTargets).value_or(lane.target);

        const auto quarters = std::find(kModRateQuarters.begin(), kModRateQuarters.end(),
                                        lane.quarters[static_cast<std::size_t>(rate)]);
        params[std::string(spec(modParam(mod, ModField::on)).key)] = depth != 0.0f;
        params[std::string(spec(modParam(mod, ModField::rate)).key)] =
            std::string(choices::modRate[static_cast<std::size_t>(quarters - kModRateQuarters.begin())]);
        params[std::string(spec(modParam(mod, ModField::shape)).key)] =
            std::string(choices::modShape[static_cast<std::size_t>(ModShape::custom)]);
        for (Json* holder : {&root, &params}) {
            if (auto curve = takeKey(*holder, name + "Curve"); !curve.is_null()) {
                root[modCurveKey(mod)] = std::move(curve);
                break;
            }
        }
        if (depth != 0.0f)
            routes[static_cast<std::size_t>(mod)] =
                legacyRoute(mod, kLegacyTargetParams[static_cast<std::size_t>(target)], depth / 100.0f, morphAutoOn);
    }
    return routes;
}

// Today's default routes from Mod 1 and Mod 2 stand for 2.0's default lanes: a version-1 preset's own lanes take
// their slots.
void placeLegacyRoutes(ModRoutes& routes, const std::array<ModRoute, 2>& lanes) {
    for (auto& route : routes)
        if (route.source == ModSource::mod1 || route.source == ModSource::mod2)
            route = {};
    for (const auto& lane : lanes) {
        if (!lane.active())
            continue;
        const auto free =
            std::find_if(routes.begin(), routes.end(), [](const ModRoute& r) { return r.source == ModSource::off; });
        if (free != routes.end())
            *free = lane;
    }
}
} // namespace

std::string modCurveKey(int mod) { return "mod" + std::to_string(std::clamp(mod, 0, kModCount - 1) + 1) + "Curve"; }

bool presetCarries(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::bypass && id != ParamId::padTouch && id != ParamId::padHold &&
           id != ParamId::touchPlay;
}

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error) {
    auto root = Codec::parseObject(json, error);
    if (!root)
        return std::nullopt;
    const bool version1 = root->contains("version") && (*root)["version"].is_number_integer() &&
                          (*root)["version"].get<int>() < kPresetVersion;
    const auto lanes = version1 ? upgradeVersion1(*root) : std::array<ModRoute, 2>{};
    PresetData data;
    data.name = hba::core::jsonStringOr(*root, "name", {});
    data.category = hba::core::jsonStringOr(*root, "category", "General");
    const auto& params = root->contains("params") && (*root)["params"].is_object() ? (*root)["params"] : *root;
    if (!Codec::readParams(params, data.params, error, hba::core::Unknown::skip) ||
        !Codec::readMatrix(*root, data, error) || !Codec::readCurves(*root, data.curves, error))
        return std::nullopt;

    if (version1)
        placeLegacyRoutes(data.routes, lanes);

    const auto matrix = root->contains("matrix") ? readMatrixJsonValue((*root)["matrix"]) : std::nullopt;
    data.matrix = matrix ? *matrix : matrixForPack(data.params.choice(ParamId::voicingPack));
    return data;
}

std::string serialisePresetJson(const PresetData& preset) {
    Json root = Codec::write(preset);
    if (preset.matrix.isCustom)
        root["matrix"] = writeMatrixJsonValue(preset.matrix);
    return Codec::dump(root);
}

std::optional<SceneMatrix> parseMatrixJson(std::string_view json) {
    const auto root = Json::parse(json, nullptr, false);
    if (root.is_discarded())
        return std::nullopt;
    return readMatrixJsonValue(root);
}

std::string serialiseMatrixJson(const SceneMatrix& matrix) { return writeMatrixJsonValue(matrix).dump(); }

ModRoutes parseRoutes(std::string_view json) { return Codec::parseRoutes(json, defaultRoutes()); }
std::string serialiseRoutes(const ModRoutes& routes) { return Codec::serialiseRoutes(routes); }
std::optional<MacroNames> parseMacroNames(std::string_view json) { return Codec::parseNames<MacroNames>(json); }
std::string serialiseMacroNames(const MacroNames& names) { return Codec::serialiseNames(names); }

} // namespace tg
