// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pf/legacy.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

namespace pf {

namespace {
using hba::core::Json;
using P = ParamId;

enum class Kind { number, choice, toggle };

struct Old {
    std::string_view id;
    Kind kind = Kind::number;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    std::span<const std::string_view> choices{};
};

// 1.1's lists where this version's differ. The rest (cube, topology, stages, routing, the FM and follower sources,
// quality, ratio) are this version's, unchanged.
namespace was {
inline constexpr std::array<std::string_view, 5> foldType{"Tube", "Clip", "Fold", "Buchla", "Sine"};
inline constexpr std::array<std::string_view, 3> drivePos{"Pre", "Inter", "Post"};
inline constexpr std::array<std::string_view, 12> laneRate{"8 bars", "4 bars", "2 bars", "1 bar", "1/2",   "1/4",
                                                           "1/4T",   "1/8",    "1/8T",   "1/16",  "1/16T", "1/32"};
inline constexpr std::array<std::string_view, 8> laneShape{"Sine",   "Triangle", "Ramp up", "Ramp down",
                                                           "Square", "Steps",    "Custom",  "Env"};
inline constexpr std::array<std::string_view, 11> laneTarget{
    "Morph X", "Morph Y", "Morph Z", "Freq", "Res", "Transform", "Drive", "Spread", "Mix", "Fit", "FM"};
inline constexpr std::array<std::string_view, 5> laneFollow{"Own", "Lane 1", "Lane 2", "Lane 3", "Lane 4"};
inline constexpr std::array<std::string_view, 5> laneMode{"Sync", "Retrig", "1-Shot", "Free", "Free R"};
} // namespace was

constexpr Old number(std::string_view id, float min, float max, float def) { return {id, Kind::number, min, max, def}; }
constexpr Old amount(std::string_view id, float def) { return number(id, 0.0f, 1.0f, def); }
template <std::size_t N>
constexpr Old choice(std::string_view id, const std::array<std::string_view, N>& list, int def) {
    return {id, Kind::choice, 0.0f, static_cast<float>(N - 1), static_cast<float>(def), list};
}
constexpr Old toggle(std::string_view id, bool def) { return {id, Kind::toggle, 0.0f, 1.0f, def ? 1.0f : 0.0f}; }

enum class Lane { on, rate, phase, depth, shape, target, follow, ratio, mode, hz };
constexpr int kLaneFields = 10;

#define PF_OLD_LANE(n, on, target, rate, phase, depth)                                                                 \
    toggle("lane" #n "On", on), choice("lane" #n "Rate", was::laneRate, rate),                                         \
        number("lane" #n "Phase", 0.0f, 360.0f, phase), number("lane" #n "Depth", -1.0f, 1.0f, depth),                 \
        choice("lane" #n "Shape", was::laneShape, 0), choice("lane" #n "Target", was::laneTarget, target),             \
        choice("lane" #n "Follow", was::laneFollow, 0), choice("lane" #n "Ratio", choices::modRatio, 3),               \
        choice("lane" #n "Mode", was::laneMode, 0), number("lane" #n "Hz", 0.05f, 20.0f, 0.5f)

// 1.1.3's parameters, in its order: those this version keeps (by the same id), then the four lanes.
constexpr int kSharedCount = 33;
constexpr auto kOld = std::to_array<Old>({
    amount("morphX", 0.36f),
    amount("morphY", 0.28f),
    amount("morphZ", 0.18f),
    number("freq", -36.0f, 36.0f, 0.0f),
    amount("res", 0.62f),
    amount("drive", 0.34f),
    amount("motion", 0.55f),
    amount("mix", 1.0f),
    choice("cube", choices::cube, 0),
    number("transform", -1.0f, 1.0f, 0.0f),
    choice("topology", choices::topology, 0),
    choice("stages", choices::stages, 3),
    amount("spread", 0.22f),
    choice("stereoMode", choices::stereoMode, 0),
    toggle("pitchTrack", false),
    number("glide", 0.0f, 300.0f, 18.0f),
    amount("fmAmount", 0.0f),
    choice("fmSource", choices::fmSource, 0),
    choice("foldType", was::foldType, 0),
    amount("asym", 0.14f),
    choice("drivePos", was::drivePos, 1),
    toggle("subLock", true),
    number("subSplit", 40.0f, 250.0f, 110.0f),
    number("fit", 0.0f, 360.0f, 0.0f),
    number("inputGain", -24.0f, 24.0f, 0.0f),
    number("outputGain", -24.0f, 24.0f, 0.0f),
    toggle("limit", true),
    number("ceiling", -12.0f, 0.0f, -0.3f),
    choice("quality", choices::quality, 1),
    choice("envSource", choices::envSource, 0),
    number("envAttack", 1.0f, 100.0f, 8.0f),
    number("envRelease", 10.0f, 800.0f, 140.0f),
    number("envSens", -12.0f, 24.0f, 6.0f),
    PF_OLD_LANE(1, true, 0, 4, 0.0f, 0.42f),
    PF_OLD_LANE(2, true, 1, 3, 90.0f, 0.34f),
    PF_OLD_LANE(3, false, 3, 5, 180.0f, 0.22f),
    PF_OLD_LANE(4, false, 5, 7, 270.0f, 0.30f),
});
#undef PF_OLD_LANE

constexpr const Old& lane(int n, Lane field) {
    return kOld[static_cast<std::size_t>(kSharedCount + n * kLaneFields + static_cast<int>(field))];
}
static_assert(kOld.size() == 73, "1.1.3 had 73 parameters");
static_assert(kOld[kSharedCount - 1].id == "envSens" && lane(0, Lane::on).id == "lane1On" &&
                  lane(3, Lane::hz).id == "lane4Hz",
              "the lanes follow the 33 parameters this version keeps, ten to a lane");

// The targets a lane could move, in 1.1's order, and how far a full-depth lane moved each (1.1's kLaneSpans).
constexpr std::array<ParamId, 11> kTargets{P::morphX, P::morphY, P::morphZ, P::freq, P::res,     P::transform,
                                           P::drive,  P::spread, P::mix,    P::fit,  P::fmAmount};
constexpr std::array<float, 11> kSpans{0.5f, 0.5f, 0.5f, 24.0f, 0.5f, 1.0f, 0.5f, 0.5f, 0.5f, 180.0f, 0.65f};
static_assert(kTargets.size() == was::laneTarget.size() && kSpans.size() == was::laneTarget.size());

constexpr double perDepth(std::size_t target) {
    return static_cast<double>(kSpans[target]) / hba::core::modReachOf(spec(kTargets[target]));
}
constexpr bool everyLaneFitsARoute() {
    for (std::size_t t = 0; t < kTargets.size(); ++t)
        if (perDepth(t) > 1.0)
            return false;
    return true;
}
static_assert(everyLaneFitsARoute(), "a full-depth lane must be a route within +-100%");

// 1.1's lengths as this version's: a triplet is the straight length played with the Triplet feel.
constexpr std::array<std::pair<int, int>, 12> kRates{
    {{2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {7, 2}, {8, 0}, {8, 2}, {9, 0}, {9, 2}, {10, 0}}};
constexpr bool ratesMatch() {
    for (std::size_t i = 0; i < kRates.size(); ++i) {
        const auto old = was::laneRate[i];
        const auto now = choices::modRate[static_cast<std::size_t>(kRates[i].first)];
        const bool triplet = choices::modFeel[static_cast<std::size_t>(kRates[i].second)] == "Triplet";
        if (triplet ? (old.back() != 'T' || old.substr(0, old.size() - 1) != now)
                    : (kRates[i].second != 0 || old != now))
            return false;
    }
    return true;
}
static_assert(ratesMatch(), "each 1.1 length is this version's length, a triplet with the Triplet feel");
static_assert(choices::modMode[2] == "Envelope" && was::laneMode[2] == "1-Shot" && choices::modMode[0] == "Sync" &&
                  choices::modMode[4] == "Free R",
              "1.1's modes keep their places, 1-Shot as Envelope");
static_assert(choices::modShape[6] == "Custom" && was::laneShape[6] == "Custom" && was::laneShape[7] == "Env",
              "1.1's shapes up to Custom keep their places; Env is a route now");

float read(const LegacyValues& values, const Old& o) {
    const auto found = values.find(o.id);
    if (found == values.end() || !std::isfinite(found->second))
        return o.def;
    const float v = std::clamp(found->second, o.min, o.max);
    switch (o.kind) {
    case Kind::toggle:
        return v >= 0.5f ? 1.0f : 0.0f;
    case Kind::choice:
        return std::round(v);
    case Kind::number:
        break;
    }
    return v;
}

int whole(const LegacyValues& values, const Old& o) { return static_cast<int>(read(values, o)); }

const Old* findOld(std::string_view id) {
    const auto found = std::find_if(kOld.begin(), kOld.end(), [&](const Old& o) { return o.id == id; });
    return found == kOld.end() ? nullptr : &*found;
}

// 1.1's resolveLaneSource: the lane a follower takes its shape from (itself where the chain loops).
int leaderOf(const std::array<int, kModCount>& follow, int n) {
    int source = n;
    for (int hop = 0; hop < kModCount; ++hop) {
        const int next = follow[static_cast<std::size_t>(source)] - 1;
        if (next < 0 || next >= kModCount || next == source)
            return source;
        source = next;
    }
    return n;
}

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}
} // namespace

Preset convertLegacySession(const LegacyValues& values, const ModCurves& laneCurves) {
    Preset preset;
    preset.params = Params::defaults();
    for (int i = 0; i < kSharedCount; ++i) {
        const auto& o = kOld[static_cast<std::size_t>(i)];
        const auto id = findParam(o.id);
        if (!id)
            continue; // pitchTrack: a Key route below
        const float v = read(values, o);
        const bool timeConstant = *id == P::glide || *id == P::envAttack || *id == P::envRelease;
        preset.params.set(*id, timeConstant ? v * static_cast<float>(kFollowerTimeConstants) : v);
    }

    std::array<int, kModCount> follow{};
    for (int n = 0; n < kModCount; ++n)
        follow[static_cast<std::size_t>(n)] = whole(values, lane(n, Lane::follow));

    preset.routes = {};
    std::size_t slot = 0;
    const auto add = [&](const ModRoute& route) {
        if (slot < preset.routes.size() && route.active())
            preset.routes[slot++] = route;
    };
    const float motion = read(values, *findOld("motion"));
    for (int n = 0; n < kModCount; ++n) {
        const bool on = read(values, lane(n, Lane::on)) >= 0.5f;
        const int shape = whole(values, lane(n, Lane::shape));
        const bool env = whole(values, lane(leaderOf(follow, n), Lane::shape)) == 7;
        const auto [length, feel] = kRates[static_cast<std::size_t>(whole(values, lane(n, Lane::rate)))];
        auto& p = preset.params;
        p.set(modParam(n, ModField::on), on && !env ? 1.0f : 0.0f);
        p.set(modParam(n, ModField::rate), static_cast<float>(length));
        p.set(modParam(n, ModField::feel), static_cast<float>(feel));
        p.set(modParam(n, ModField::phase), read(values, lane(n, Lane::phase)));
        p.set(modParam(n, ModField::shape), static_cast<float>(shape == 7 ? 0 : shape));
        p.set(modParam(n, ModField::follow), static_cast<float>(follow[static_cast<std::size_t>(n)]));
        p.set(modParam(n, ModField::ratio), read(values, lane(n, Lane::ratio)));
        p.set(modParam(n, ModField::mode), read(values, lane(n, Lane::mode)));
        p.set(modParam(n, ModField::hz), read(values, lane(n, Lane::hz)));
        if (!on)
            continue;
        const auto target = static_cast<std::size_t>(whole(values, lane(n, Lane::target)));
        const float send = read(values, lane(n, Lane::depth)) * static_cast<float>(perDepth(target));
        add(env ? makeRoute(ModSource::env, kTargets[target], send * motion)
                : makeRoute(modulatorSource(n), kTargets[target], send));
    }
    if (read(values, *findOld("pitchTrack")) >= 0.5f)
        add(makeRoute(ModSource::key, P::freq, kKeyFreqAmount));
    // The expression routes and the macros, as a new Pole Field has them; its Mod 1 and Mod 2 routes are the lanes'.
    for (const auto& route : defaultRoutes())
        if (route.source != ModSource::mod1 && route.source != ModSource::mod2)
            add(route);

    preset.curves = laneCurves;
    preset.macroNames = defaultMacroNames();
    return preset;
}

std::optional<Preset> parseLegacyPreset(std::string_view json, std::string* error) {
    const Json root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object() || root.contains("version") || root.contains("params")) {
        fail(error, "not a preset Pole Field 1.1 wrote");
        return std::nullopt;
    }
    // As 1.1 read its own file: a toggle as true or false, a choice by its name, a number as it is.
    LegacyValues values;
    for (const auto& o : kOld) {
        const std::string key(o.id);
        if (!root.contains(key))
            continue;
        const auto& v = root[key];
        if (v.is_boolean()) {
            values[key] = v.get<bool>() ? 1.0f : 0.0f;
        } else if (v.is_number()) {
            values[key] = v.get<float>();
        } else if (v.is_string()) {
            const auto list = o.kind == Kind::toggle ? std::span<const std::string_view>(choices::offOn) : o.choices;
            const auto label = v.get<std::string>();
            const auto found = std::find(list.begin(), list.end(), label);
            if (found != list.end())
                values[key] = static_cast<float>(found - list.begin());
        }
    }
    auto curves = defaultModCurves();
    for (int n = 0; n < kModCount; ++n) {
        const auto key = hba::core::curveKey(n);
        if (!root.contains(key))
            continue;
        const auto curve = hba::core::readCurveJson(root[key]);
        if (!curve) {
            fail(error, "bad value for \"" + key + "\"");
            return std::nullopt;
        }
        curves[static_cast<std::size_t>(n)] = *curve;
    }

    auto preset = convertLegacySession(values, curves);
    for (const auto& s : kParams)
        if (!presetCarries(s.id))
            preset.params[s.id] = s.def;
    preset.name = hba::core::jsonStringOr(root, "name", {});
    preset.category = hba::core::jsonStringOr(root, "category", "General");
    if (root.contains("imprint")) {
        const auto imprint = parseImprint(root["imprint"].dump());
        if (!imprint) {
            fail(error, "bad imprint object");
            return std::nullopt;
        }
        preset.imprint = *imprint;
    }
    return preset;
}

} // namespace pf
