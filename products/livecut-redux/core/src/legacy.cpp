// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/legacy.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>

namespace lc {

namespace {
using hba::core::Json;
using P = ParamId;

enum class Kind : std::uint8_t { number, whole, choice, toggle };

// One of 2.0's parameters as its layout declared it, and the parameter it is now (ParamId::count: the pad's, which
// has none; what the pad played is set from it instead).
struct Old {
    std::string_view id;
    Kind kind = Kind::number;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    std::span<const std::string_view> choices{};
    ParamId to = P::count;
    float per = 1.0f; // 2.0's units in one of this version's
};

// 2.0's choice lists where they differ from this version's (by name or length; each index means the same).
namespace was {
inline constexpr std::array<std::string_view, 4> procedure{"CutProc11", "WarpCut", "SQPusher", "Bounce"};
inline constexpr std::array<std::string_view, 3> filterType{"Low-pass", "Band-pass", "High-pass"};
inline constexpr std::array<std::string_view, 2> driveMode{"Drive", "Wavefold"};
inline constexpr std::array<std::string_view, 3> reader{"Classic", "GrainCut", "TapeCut"};
inline constexpr std::array<std::string_view, 2> shiftMode{"Ring", "Frequency Shift"};
inline constexpr std::array<std::string_view, 3> effectOrder{
    "Impact > Resonator > Frequency", "Resonator > Impact > Frequency", "Impact > Frequency > Resonator"};
inline constexpr std::array<std::string_view, 8> padProgram{"Cut",    "Bounce", "Glitch", "Suction",
                                                            "Filter", "Tape",   "Loops",  "Rush"};
inline constexpr std::array<std::string_view, 2> surface{"Pad", "Classic"};
} // namespace was

constexpr Old number(std::string_view id, float min, float max, float def, ParamId to, float per = 1.0f) {
    return {.id = id, .kind = Kind::number, .min = min, .max = max, .def = def, .to = to, .per = per};
}
constexpr Old whole(std::string_view id, float min, float max, float def, ParamId to) {
    return {.id = id, .kind = Kind::whole, .min = min, .max = max, .def = def, .to = to};
}
constexpr Old choice(std::string_view id, std::span<const std::string_view> list, int def, ParamId to) {
    return {.id = id,
            .kind = Kind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .to = to};
}
constexpr Old toggle(std::string_view id, ParamId to) { return {.id = id, .kind = Kind::toggle, .to = to}; }
constexpr Old amount(std::string_view id, float def, ParamId to) { return number(id, 0.0f, 1.0f, def, to); }

// 2.0.4's layout, in its order.
constexpr auto kOld = std::to_array<Old>({
    choice("procedure", was::procedure, 0, P::procedure),
    choice("subdivision", choices::grid, 1, P::grid),
    whole("seed", 1.0f, 16.0f, 1.0f, P::seed),
    whole("minPhraseBars", 1.0f, 8.0f, 1.0f, P::phraseMin),
    whole("maxPhraseBars", 1.0f, 8.0f, 4.0f, P::phraseMax),
    number("fade", 0.0f, 100.0f, 0.0f, P::count),
    amount("minAmp", 1.0f, P::ampMin),
    amount("maxAmp", 1.0f, P::ampMax),
    number("minPan", -1.0f, 1.0f, -0.2f, P::panMin),
    number("maxPan", -1.0f, 1.0f, 0.2f, P::panMax),
    number("minPitch", -2400.0f, 2400.0f, 0.0f, P::pitchMin),
    number("maxPitch", -2400.0f, 2400.0f, 0.0f, P::pitchMax),
    amount("duty", 1.0f, P::gate),
    amount("fillDuty", 1.0f, P::fillGate),
    whole("minRepeats", 0.0f, 4.0f, 0.0f, P::repeatsMin),
    whole("maxRepeats", 0.0f, 4.0f, 1.0f, P::repeatsMax),
    amount("stutterChance", 0.8f, P::stutter),
    amount("stutterArea", 0.5f, P::stutterArea),
    amount("straightChance", 0.3f, P::warpSlices),
    amount("regularChance", 0.5f, P::warpEven),
    amount("ritardChance", 0.5f, P::warpRitard),
    number("accel", 0.5f, 0.999f, 0.9f, P::warpAccel),
    amount("activity", 0.5f, P::activity),
    toggle("crusher", P::crusher),
    number("minBits", 1.0f, 32.0f, 32.0f, P::bitsMin),
    number("maxBits", 1.0f, 32.0f, 32.0f, P::bitsMax),
    number("minRate", 100.0f, 192000.0f, 192000.0f, P::rateMin),
    number("maxRate", 100.0f, 192000.0f, 192000.0f, P::rateMax),
    toggle("comb", P::comb),
    choice("combType", choices::combType, 0, P::combType),
    number("combFeedback", 0.0f, 0.9f, 0.5f, P::combFeedback),
    number("minDelay", 1.0f, 50.0f, 10.0f, P::delayMin),
    number("maxDelay", 1.0f, 50.0f, 10.0f, P::delayMax),
    amount("bounceChance", 0.4f, P::bounce),
    amount("ratchetChance", 0.7f, P::ratchet),
    whole("climb", 0.0f, 12.0f, 7.0f, P::climb),
    amount("halftimeChance", 0.15f, P::halftime),
    amount("wet", 1.0f, P::mix),
    number("outputTrim", -24.0f, 24.0f, 0.0f, P::output),
    number("swing", 50.0f, 75.0f, 50.0f, P::swing, 100.0f),
    amount("accent", 0.0f, P::accent),
    toggle("hold", P::hold),
    choice("mode", choices::mode, 0, P::mode),
    toggle("attackAlign", P::attackAlign),
    number("attackThreshold", 3.0f, 24.0f, 6.0f, P::attackThreshold),
    amount("reverseChance", 0.0f, P::reverse),

    toggle("impactFilterEnabled", P::filterOn),
    choice("impactFilterType", was::filterType, 0, P::filterType),
    amount("impactFilterChance", 1.0f, P::filterChance),
    number("impactFilterCutoff", 30.0f, 18000.0f, 12000.0f, P::filterCutoff),
    number("impactFilterQ", 0.5f, 8.0f, 0.707f, P::filterQ),
    number("impactFilterEnvOctaves", -6.0f, 6.0f, 0.0f, P::filterEnv),
    number("impactFilterRepeatOctaves", -4.0f, 4.0f, 0.0f, P::filterRepeat),
    amount("impactFilterMix", 1.0f, P::filterMix),
    toggle("impactDriveEnabled", P::driveOn),
    choice("impactDriveMode", was::driveMode, 0, P::driveMode),
    amount("impactDriveChance", 1.0f, P::driveChance),
    number("impactDriveDb", 0.0f, 30.0f, 6.0f, P::driveDb),
    number("impactDriveEnvDb", -24.0f, 24.0f, 0.0f, P::driveEnv),
    number("impactDriveRepeatDb", -24.0f, 24.0f, 0.0f, P::driveRepeat),
    amount("impactDriveMix", 1.0f, P::driveMix),
    toggle("impactTransientEnabled", P::transientOn),
    amount("impactTransientChance", 1.0f, P::transientChance),
    number("impactTransientAttackDb", -18.0f, 18.0f, 0.0f, P::transientAttack),
    number("impactTransientSustainDb", -18.0f, 18.0f, 0.0f, P::transientSustain),
    number("impactTransientTimeMs", 10.0f, 200.0f, 40.0f, P::transientTime),
    amount("impactTransientMix", 1.0f, P::transientMix),
    number("impactAttackMs", 0.0f, 25.0f, 1.0f, P::impactAttack),
    number("impactDecayMs", 5.0f, 1000.0f, 80.0f, P::impactDecay),

    choice("fractureProcedure", was::reader, 0, P::count),
    amount("fractureActivity", 0.5f, P::grainActivity),
    number("fractureGrainSizeMs", 10.0f, 160.0f, 40.0f, P::grainSize),
    number("fractureGrainDensity", 0.5f, 4.0f, 2.0f, P::grainDensity),
    number("fractureGrainPositionSpreadMs", 0.0f, 250.0f, 40.0f, P::grainSpread),
    number("fractureGrainPitchSpreadCents", 0.0f, 1200.0f, 300.0f, P::grainPitch),
    amount("fractureGrainPanSpread", 0.3f, P::grainPan),
    number("fractureTapeStartSpeed", 0.0f, 1.0f, 1.0f, P::tapeStart),
    number("fractureTapeEndSpeed", 0.0f, 1.0f, 0.0f, P::tapeEnd),
    choice("fractureTapeCurve", choices::tapeCurve, 1, P::tapeCurve),
    choice("fractureTapeCycle", choices::beats, 1, P::tapeCycle),
    toggle("fractureTapeAlternate", P::tapeAlternate),
    toggle("fractureFrequencyEnabled", P::shiftOn),
    choice("fractureFrequencyMode", was::shiftMode, 0, P::shiftMode),
    amount("fractureFrequencyChance", 1.0f, P::shiftChance),
    number("fractureFrequencyHz", -2000.0f, 2000.0f, 100.0f, P::shiftHz),
    number("fractureFrequencyEnvHz", -2000.0f, 2000.0f, 0.0f, P::shiftEnv),
    number("fractureFrequencyRepeatHz", -2000.0f, 2000.0f, 0.0f, P::shiftRepeat),
    amount("fractureFrequencyMix", 1.0f, P::shiftMix),

    toggle("resonanceEnabled", P::resonatorOn),
    number("resonanceRootHz", 40.0f, 800.0f, 110.0f, P::resonatorRoot),
    number("resonanceDecayMs", 40.0f, 5000.0f, 500.0f, P::resonatorDecay),
    number("resonanceExcitationDb", -12.0f, 12.0f, 0.0f, P::resonatorExcite),
    whole("resonanceInterval1", -12.0f, 24.0f, 0.0f, P::interval1),
    whole("resonanceInterval2", -12.0f, 24.0f, 7.0f, P::interval2),
    whole("resonanceInterval3", -12.0f, 24.0f, 12.0f, P::interval3),
    whole("resonanceInterval4", -12.0f, 24.0f, 19.0f, P::interval4),
    amount("resonanceWeight1", 1.0f, P::weight1),
    amount("resonanceWeight2", 1.0f, P::weight2),
    amount("resonanceWeight3", 1.0f, P::weight3),
    amount("resonanceWeight4", 1.0f, P::weight4),
    amount("resonanceMix", 1.0f, P::resonatorMix),
    choice("resonanceOrder", was::effectOrder, 0, P::effectOrder),
    toggle("resonanceSpectralEnabled", P::spectral),
    toggle("resonanceFreeze", P::freeze),
    number("resonanceSmearMs", 0.0f, 2000.0f, 0.0f, P::smear),
    amount("resonanceSpectralMix", 1.0f, P::spectralMix),

    choice("padProgram", was::padProgram, 0, P::count),
    amount("padX", 0.5f, P::count),
    amount("padY", 0.5f, P::count),
    toggle("padTouch", P::count),
    toggle("padHold", P::count),
    choice("padQuantize", choices::quantize, 0, P::count),
    choice("surface", was::surface, 0, P::count),
    toggle("padStraight", P::count),
    // Whole hertz: 2.0's range stepped by one.
    whole("subAnchor", 0.0f, 200.0f, 0.0f, P::subAnchor),
    toggle("limiter", P::limiter),
});

constexpr bool mapsInto() {
    for (const auto& o : kOld) {
        if (o.to == P::count)
            continue;
        const auto& now = spec(o.to);
        if (o.min / o.per < now.min || o.max / o.per > now.max)
            return false;
        if (o.kind == Kind::choice && (now.kind != ParamKind::choice || o.choices.size() > now.choices.size()))
            return false;
        if (o.kind == Kind::toggle && now.kind != ParamKind::toggle)
            return false;
    }
    return true;
}
static_assert(kOld.size() == 116, "2.0.4 had 116 parameters");
static_assert(mapsInto(), "every 2.0 parameter lands inside the range (or choice list) of the parameter it became");

const Old& old(std::string_view id) {
    const auto it = std::find_if(kOld.begin(), kOld.end(), [id](const Old& o) { return o.id == id; });
    return it == kOld.end() ? kOld.front() : *it;
}

// A value as 2.0's own reader took it: in range, a whole number or index rounded, a toggle on above 0.5, and the
// default for one the session doesn't hold or can't be a number.
float read(const LegacyValues& values, const Old& o) {
    const auto it = values.find(o.id);
    if (it == values.end() || !std::isfinite(it->second))
        return o.def;
    const float v = std::clamp(it->second, o.min, o.max);
    switch (o.kind) {
    case Kind::toggle:
        return v > 0.5f ? 1.0f : 0.0f;
    case Kind::whole:
    case Kind::choice:
        return std::round(v);
    case Kind::number:
        break;
    }
    return v;
}
float read(const LegacyValues& values, std::string_view id) { return read(values, old(id)); }

Params classic(const LegacyValues& values) {
    auto p = Params::defaults();
    for (const auto& o : kOld)
        if (o.to != P::count)
            p.set(o.to, read(values, o) / o.per);
    if (values.contains("fade"))
        p.set(P::declick, read(values, "fade"));
    const int legacyReader = static_cast<int>(read(values, "fractureProcedure"));
    if (legacyReader == 1)
        p.set(P::procedure, static_cast<float>(Procedure::flip));
    else if (legacyReader == 2) {
        p.set(P::procedure, static_cast<float>(Procedure::tape));
        p.set(P::tapeLayout, static_cast<float>(TapeLayout::cycle));
    }
    return p;
}

double lerp(double a, double b, double t) { return a + (b - a) * t; }
// The zone of the pad's width or height a value falls in, from rest (2.0's padZone with no previous zone).
int zone(float value, int zones) {
    return std::min(static_cast<int>(std::clamp(static_cast<double>(value), 0.0, 1.0) * zones), zones - 1);
}
float gridOf(int unitsPerBar) {
    const auto it = std::find(kGridUnits.begin(), kGridUnits.end(), unitsPerBar);
    return static_cast<float>(it - kGridUnits.begin());
}
template <typename T> float f(T v) {
    if constexpr (std::is_enum_v<T>)
        return static_cast<float>(static_cast<int>(v));
    else
        return static_cast<float>(v);
}

// 2.0's engine::mapPad, each program's settings at the pad's X and Y, as this version's parameters.
void mapPad(Params& p, int program, float x, float y) {
    const double dx = x, dy = y;
    p.set(P::phraseMin, 1.0f);
    p.set(P::phraseMax, 2.0f);
    p.set(P::grid, gridOf(16));
    switch (program) {
    case 0: { // Cut
        constexpr std::array units{8, 16, 32};
        p.set(P::procedure, f(Procedure::cutProc11));
        p.set(P::seed, 101.0f);
        p.set(P::grid, gridOf(units[static_cast<std::size_t>(zone(x, 3))]));
        p.set(P::stutter, f(lerp(0.05, 0.9, dy)));
        p.set(P::stutterArea, f(lerp(0.2, 0.8, dy)));
        p.set(P::repeatsMax, f(std::lround(lerp(0.0, 3.0, dy))));
        p.set(P::repeatsMin, 0.0f);
        break;
    }
    case 1: // Bounce
        p.set(P::procedure, f(Procedure::bounce));
        p.set(P::seed, 202.0f);
        p.set(P::bounce, f(std::min(dx / 0.85, 1.0)));
        p.set(P::halftime, dx >= 0.85 ? 0.5f : 0.0f);
        p.set(P::ratchet, y);
        p.set(P::climb, f(std::lround(lerp(0.0, 12.0, dy))));
        break;
    case 2: { // Glitch
        constexpr std::array units{16, 32};
        const float bits = f(lerp(24.0, 6.0, dx));
        p.set(P::procedure, f(Procedure::sqPusher));
        p.set(P::seed, 303.0f);
        p.set(P::grid, gridOf(units[static_cast<std::size_t>(zone(x, 2))]));
        p.set(P::activity, f(lerp(0.3, 0.95, dx)));
        p.set(P::crusher, 1.0f);
        p.set(P::bitsMin, bits);
        p.set(P::bitsMax, bits);
        p.set(P::pitchMin, y < 0.5f ? -2400.0f * (0.5f - y) : 0.0f);
        p.set(P::pitchMax, y >= 0.5f ? 2400.0f * (y - 0.5f) : 0.0f);
        break;
    }
    case 3: // Suction: both band edges close in on a centre X picks (the Suction filter's own squeeze now).
        p.set(P::procedure, f(Procedure::cutProc11));
        p.set(P::seed, 404.0f);
        p.set(P::stutter, 0.25f);
        p.set(P::stutterArea, 0.5f);
        p.set(P::repeatsMax, 1.0f);
        p.set(P::repeatsMin, 0.0f);
        p.set(P::filterOn, 1.0f);
        p.set(P::filterType, f(FilterType::suction));
        p.set(P::filterChance, 1.0f);
        p.set(P::filterMix, 1.0f);
        p.set(P::filterCutoff, f(120.0 * std::pow(5000.0 / 120.0, dx)));
        p.set(P::squeeze, f(0.85 * dy));
        p.set(P::filterQ, f(0.707 + 1.8 * dy));
        p.set(P::filterEnv, 1.5f);
        p.set(P::impactAttack, 1.0f);
        p.set(P::impactDecay, 180.0f);
        break;
    case 4: { // Filter
        const double bass = std::min(1.0, 0.15 + 0.85 * dx / 0.4);
        p.set(P::procedure, f(Procedure::cutProc11));
        p.set(P::seed, 505.0f);
        p.set(P::stutter, 0.5f);
        p.set(P::stutterArea, 0.5f);
        p.set(P::repeatsMax, 0.0f);
        p.set(P::repeatsMin, 0.0f);
        p.set(P::filterOn, 1.0f);
        p.set(P::filterType, f(FilterType::sweep));
        p.set(P::filterChance, 1.0f);
        p.set(P::filterMix, 1.0f);
        p.set(P::filterCutoff, f(200.0 * std::pow(90.0, dx)));
        p.set(P::filterQ, f(0.707 + 2.3 * dy * (1.0 - 0.5 * dx) * bass));
        p.set(P::tailLevel, y);
        p.set(P::tailDecay, f(200.0 + 1000.0 * dy));
        break;
    }
    case 5: // Tape
        p.set(P::procedure, f(Procedure::tape));
        p.set(P::seed, 606.0f);
        p.set(P::tapeLayout, f(TapeLayout::stops));
        p.set(P::tapeStop, f(std::min(static_cast<int>(4.0f * x), 3)));
        p.set(P::tapeDensity, 4.0f * y);
        break;
    case 6: // Loops
        p.set(P::procedure, f(Procedure::loops));
        p.set(P::seed, 707.0f);
        p.set(P::loopLength, f(zone(x, 3)));
        p.set(P::loopDepth, f(std::min(static_cast<int>(4.0f * y), 3)));
        break;
    default: { // Rush
        const double curve = 2.0 * dx - 1.0;
        p.set(P::procedure, f(Procedure::rush));
        p.set(P::seed, 808.0f);
        p.set(P::rollBeats, f(std::min(static_cast<int>(4.0f * y), 3) + 1));
        p.set(P::rollCurve, f(curve));
        p.set(P::rollPitch, f(500.0 * curve));
        break;
    }
    }
}

// What the Pad surface played: its program at its X and Y, over the session's output, Sub Anchor, Limiter and
// processing configuration (2.0's padSettings).
Params pad(const LegacyValues& values) {
    auto p = Params::defaults();
    for (const auto id : {"wet", "outputTrim", "subAnchor", "limiter", "mode", "resonanceSpectralEnabled"}) {
        const auto& o = old(id);
        p.set(o.to, read(values, o));
    }
    if (p.flag(P::spectral))
        p.set(P::spectralMix, 0.0f); // the pad kept the stream's Spectral but played none of its wet
    p.set(P::quantize, read(values, "padQuantize"));
    p.set(P::straight, read(values, "padStraight"));
    mapPad(p, static_cast<int>(read(values, "padProgram")), read(values, "padX"), read(values, "padY"));
    // Seed rolled each program's own seed on from 1.
    p.set(P::seed, p[P::seed] + read(values, "seed") - 1.0f);
    return p;
}

bool onPad(const LegacyValues& values) { return read(values, "surface") < 0.5f; }

void fail(std::string* error, std::string message) {
    if (error != nullptr)
        *error = std::move(message);
}
} // namespace

Params convertLegacySession(const LegacyValues& values) {
    // A session from before the Pad surface has none, and 2.0 opened it on Classic.
    if (!values.contains("surface") || !onPad(values))
        return classic(values);
    auto p = pad(values);
    p.set(P::play, f(Play::held));
    p.set(P::held, read(values, "padTouch"));
    p.set(P::latch, read(values, "padHold"));
    return p;
}

std::optional<PresetData> parseLegacyPreset(std::string_view json, std::string* error) {
    const auto root = Json::parse(json, nullptr, false);
    if (root.is_discarded() || !root.is_object() || root.contains("format") || root.contains("version")) {
        fail(error, "not a preset Livecut Redux 2.0 wrote");
        return std::nullopt;
    }
    const auto name = hba::core::jsonStringOr(root, "name", {});
    if (name.empty()) {
        fail(error, "a Livecut Redux 2.0 preset without a name");
        return std::nullopt;
    }
    // As 2.0 read the file: a choice by its name or index, a toggle as true or false (or a number), a number as a
    // number; it passed over anything else, so this does too, and what the file leaves out is 2.0's default.
    LegacyValues values;
    for (const auto& o : kOld) {
        const auto it = root.find(std::string(o.id));
        if (it == root.end())
            continue;
        if (o.kind == Kind::choice && it->is_string()) {
            const auto at = std::find(o.choices.begin(), o.choices.end(), it->get<std::string>());
            if (at != o.choices.end())
                values[std::string(o.id)] = static_cast<float>(at - o.choices.begin());
        } else if (o.kind == Kind::toggle && it->is_boolean()) {
            values[std::string(o.id)] = it->get<bool>() ? 1.0f : 0.0f;
        } else if (it->is_number()) {
            values[std::string(o.id)] = it->get<float>();
        }
    }
    PresetData data;
    data.name = name;
    if (onPad(values)) {
        data.category = "Perform";
        data.params = pad(values);
    } else {
        data.category = hba::core::jsonStringOr(root, "category", "General");
        data.params = classic(values);
    }
    return data;
}

} // namespace lc
