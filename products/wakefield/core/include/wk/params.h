// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Wakefield's parameter table. Single source of truth for Engine, host APVTS, presets, UI labels and modulation matrix.
#pragma once

#include "wk/wavefield_math.h"

#include <hba/core/automation.h>
#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wk {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Section : std::uint8_t { macro, surface, kinetic, clamp, pickups, output, motion, setup };

enum class ParamId : std::uint8_t {
    // 0..7: Macros (always first eight automatable parameters for Push / Live)
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // 8..17: Surface & Nonlinear Physics (10)
    surfaceMode,
    tension,
    stiffness,
    crash,
    buckle,
    decay,
    damping,
    inputWarp,
    keyTrack,
    edgeAbsorb,

    // 18..26: Kinetic & Supersonic Automation (9)
    excX,
    excY,
    bow,
    machWake,
    grain,
    excWidth,
    strikeGain,
    stereoInject,
    freeze,

    // 27..35: Geometry, Moving Clamp & 2D Floquet Vortex (9)
    clampShape,
    clampPos,
    clampStiff,
    clampDamp,
    floquetDepth,
    floquetRate,
    floquetOrder,
    orbitMode,
    orbitRate,

    // 36..44: Stereo Pickups, Sub Pivot & Tone (9)
    pickLX,
    pickLY,
    pickRX,
    pickRY,
    pickupBlend,
    subPivot,
    subMono,
    tilt,
    mix,

    // 45..56: Output, Follower & Motion Speeds (12) -> 57 featured controls (<= 64)
    inputGain,
    outputGain,
    limit,
    ceiling,
    motion,
    envSens,
    envAttack,
    envRelease,
    mod1Speed,
    mod2Speed,
    mod3Speed,
    mod4Speed,

    // 57..60: Setup (non-automatable)
    quality,
    glide,
    envSource,
    computeMode,

    // 61..112: 4 Motion lanes x 13 non-speed fields
    mod1On,
    mod1Rate,
    mod1Phase,
    mod1Depth,
    mod1Shape,
    mod1Follow,
    mod1Ratio,
    mod1Mode,
    mod1Hz,
    mod1Sustain,
    mod1Loop,
    mod1Feel,
    mod1Swing,

    mod2On,
    mod2Rate,
    mod2Phase,
    mod2Depth,
    mod2Shape,
    mod2Follow,
    mod2Ratio,
    mod2Mode,
    mod2Hz,
    mod2Sustain,
    mod2Loop,
    mod2Feel,
    mod2Swing,

    mod3On,
    mod3Rate,
    mod3Phase,
    mod3Depth,
    mod3Shape,
    mod3Follow,
    mod3Ratio,
    mod3Mode,
    mod3Hz,
    mod3Sustain,
    mod3Loop,
    mod3Feel,
    mod3Swing,

    mod4On,
    mod4Rate,
    mod4Phase,
    mod4Depth,
    mod4Shape,
    mod4Follow,
    mod4Ratio,
    mod4Mode,
    mod4Hz,
    mod4Sustain,
    mod4Loop,
    mod4Feel,
    mod4Swing,

    count
};

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kFeaturedCount = 57;

enum class ModField : std::uint8_t {
    on,
    rate,
    phase,
    depth,
    shape,
    follow,
    ratio,
    mode,
    hz,
    sustain,
    loop,
    feel,
    speed,
    swing,
    count
};
inline constexpr int kModFieldCount = static_cast<int>(ModField::count);
static_assert(hba::core::numbersLaneFields<ModField>(), "ModField follows LaneField numbering");

constexpr ParamId macroParam(int k) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(k, 0, kMacroCount - 1));
}

constexpr ParamId modParam(int mod, ModField field) noexcept {
    const int m = std::clamp(mod, 0, kModCount - 1);
    if (field == ModField::speed)
        return static_cast<ParamId>(static_cast<int>(ParamId::mod1Speed) + m);
    const int base = static_cast<int>(ParamId::mod1On) + m * 13;
    const int idx = static_cast<int>(field);
    return static_cast<ParamId>(base + (idx > static_cast<int>(ModField::speed) ? idx - 1 : idx));
}

struct ParamSpec {
    ParamId id = ParamId::macro1;
    std::string_view key;
    std::string_view name;
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    float skew = 1.0f;
    std::span<const std::string_view> choices{};
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    Section section = Section::macro;
    bool automatable = true;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 2> edgeMode{"Clamped", "Absorb"};
inline constexpr std::array<std::string_view, 2> stereoInject{"Mono", "Mirror"};
inline constexpr std::array<std::string_view, 4> surfaceMode{"Bronze Plate", "Liquid Membrane", "Parabolic Chamber",
                                                             "Floquet Vortex"};
inline constexpr std::array<std::string_view, 5> clampShape{"Open", "Sliding Vice", "Iris Ring", "Parabolic Mirror",
                                                            "Double Slit"};
inline constexpr std::array<std::string_view, 4> floquetOrder{"2-Lobe", "3-Lobe", "6-Lobe", "12-Lobe"};
inline constexpr std::array<std::string_view, 4> orbitMode{"Manual", "Mach Orbit", "Figure-8 Whip", "Pickup Orbit"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr std::array<std::string_view, 5> quality{"64²", "96²", "128²", "192²", "256²"};
inline constexpr std::array<std::string_view, 2> computeMode{"Auto GPU", "CPU Ref"};
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",    "Triangle", "Saw Up", "Saw Down", "Square",
                                                          "Stepped", "Custom",   "Drift",  "Envelope"};
inline constexpr std::array<std::string_view, 5> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<float, 4> kFloquetOrders{2.0f, 3.0f, 6.0f, 12.0f};
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

enum class EnvSource : std::uint8_t { input, sidechain };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

inline constexpr double kFollowerTimeConstants = 2.302585092994046;
inline constexpr float kCutoffReachOctaves = 8.0f;

namespace detail {
constexpr ParamSpec amount(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                           float reach = 0.0f) {
    return {
        .id = id, .key = key, .name = name, .def = def, .unit = Unit::percent, .modReach = reach, .section = section};
}
constexpr ParamSpec ranged(ParamId id, std::string_view key, std::string_view name, float min, float max, float def,
                           Unit unit, float skew, Section section, float reach = 0.0f) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = min,
            .max = max,
            .def = def,
            .unit = unit,
            .skew = skew,
            .modReach = reach,
            .section = section};
}
constexpr ParamSpec choice(ParamId id, std::string_view key, std::string_view name,
                           std::span<const std::string_view> list, int def, Section section, bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .featured = featured,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec toggle(ParamId id, std::string_view key, std::string_view name, bool def, Section section,
                           std::span<const std::string_view> labels = choices::offOn, bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = labels,
            .featured = featured,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec setup(ParamSpec s) {
    s.featured = false;
    return s;
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return unrouted(amount(id, key, name, 0.0f, Section::macro));
}
constexpr ParamSpec modSpeed(ParamId id, std::string_view key, std::string_view name) {
    return ranged(id, key, name, hba::dsp::kLaneSpeedMin, hba::dsp::kLaneSpeedMax, 1.0f, Unit::ratio, 0.0f,
                  Section::motion, 2.0f);
}

inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>();

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    ParamSpec s{.id = modParam(row.lane, hba::core::laneField<ModField>(row.field)),
                .key = row.key,
                .name = row.name,
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .featured = false,
                .mod = ModScale::automatic,
                .section = Section::motion};
    const auto discrete = [&s](ParamKind kind, std::span<const std::string_view> labels) {
        s.kind = kind;
        s.max = static_cast<float>(labels.size() - 1);
        s.choices = labels;
        s.mod = ModScale::none;
    };
    switch (row.field) {
    case F::on:
    case F::loop:
        discrete(ParamKind::toggle, choices::offOn);
        break;
    case F::rate:
        discrete(ParamKind::choice, choices::modRate);
        break;
    case F::shape:
        discrete(ParamKind::choice, choices::modShape);
        break;
    case F::follow:
        discrete(ParamKind::choice, choices::modFollow);
        break;
    case F::ratio:
        discrete(ParamKind::choice, choices::modRatio);
        break;
    case F::mode:
        discrete(ParamKind::choice, choices::modMode);
        break;
    case F::feel:
        discrete(ParamKind::choice, choices::modFeel);
        break;
    case F::phase:
        s.unit = Unit::degrees;
        s.modReach = 180.0f;
        break;
    case F::depth:
        s.unit = Unit::percent;
        s.modReach = 1.0f;
        break;
    case F::hz:
        s.unit = Unit::hz;
        s.skew = 0.0f;
        s.modReach = 2.0f;
        break;
    case F::sustain:
        s.unit = Unit::percent;
        s.modReach = 0.5f;
        break;
    case F::swing:
        s.unit = Unit::percent;
        s.modReach = row.max - row.min;
        break;
    default:
        break;
    }
    return s;
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, hba::core::kLaneOrder, defaults), laneSpec);
}

constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    using S = Section;
    constexpr ParamSpec fixed[]{
        detail::macro(P::macro1, "macro1", "Macro 1"),
        detail::macro(P::macro2, "macro2", "Macro 2"),
        detail::macro(P::macro3, "macro3", "Macro 3"),
        detail::macro(P::macro4, "macro4", "Macro 4"),
        detail::macro(P::macro5, "macro5", "Macro 5"),
        detail::macro(P::macro6, "macro6", "Macro 6"),
        detail::macro(P::macro7, "macro7", "Macro 7"),
        detail::macro(P::macro8, "macro8", "Macro 8"),

        detail::choice(P::surfaceMode, "surfaceMode", "Surface", choices::surfaceMode, 0, S::surface),
        detail::amount(P::tension, "tension", "Tension", 0.48f, S::surface, 0.5f),
        detail::amount(P::stiffness, "stiffness", "Stiffness", 0.55f, S::surface, 0.5f),
        detail::amount(P::crash, "crash", "Crash", 0.62f, S::surface, 0.6f),
        detail::amount(P::buckle, "buckle", "Buckle", 0.25f, S::surface, 0.5f),
        detail::amount(P::decay, "decay", "Decay", 0.78f, S::surface, 0.5f),
        detail::amount(P::damping, "damping", "Damping", 0.28f, S::surface, 0.5f),
        detail::amount(P::inputWarp, "inputWarp", "Input Warp", 0.35f, S::surface, 0.6f),
        detail::amount(P::keyTrack, "keyTrack", "Key Track", 0.0f, S::surface, 1.0f),
        detail::toggle(P::edgeAbsorb, "edgeAbsorb", "Edge Absorb", false, S::surface, choices::edgeMode),

        detail::amount(P::excX, "excX", "Exciter X", 0.36f, S::kinetic, 0.5f),
        detail::amount(P::excY, "excY", "Exciter Y", 0.46f, S::kinetic, 0.5f),
        detail::amount(P::bow, "bow", "Bow", 0.45f, S::kinetic, 0.6f),
        detail::amount(P::machWake, "machWake", "Mach Wake", 0.60f, S::kinetic, 0.6f),
        detail::amount(P::grain, "grain", "Grain", 0.50f, S::kinetic, 0.5f),
        detail::amount(P::excWidth, "excWidth", "Footprint", 0.38f, S::kinetic, 0.5f),
        detail::amount(P::strikeGain, "strikeGain", "MIDI Strike", 0.0f, S::kinetic, 0.5f),
        detail::toggle(P::stereoInject, "stereoInject", "Inject Mode", false, S::kinetic, choices::stereoInject),
        detail::toggle(P::freeze, "freeze", "Freeze", false, S::kinetic),

        detail::choice(P::clampShape, "clampShape", "Clamp Shape", choices::clampShape, 1, S::clamp),
        detail::amount(P::clampPos, "clampPos", "Clamp Pos", 0.92f, S::clamp, 0.5f),
        detail::amount(P::clampStiff, "clampStiff", "Clamp Stiff", 0.0f, S::clamp, 0.8f),
        detail::amount(P::clampDamp, "clampDamp", "Clamp Damp", 0.05f, S::clamp, 0.6f),
        detail::amount(P::floquetDepth, "floquetDepth", "Vortex Depth", 0.0f, S::clamp, 0.8f),
        detail::ranged(P::floquetRate, "floquetRate", "Vortex Rate", -400.0f, 400.0f, 180.0f, Unit::hz, 1.0f, S::clamp,
                       240.0f),
        detail::choice(P::floquetOrder, "floquetOrder", "Vortex Order", choices::floquetOrder, 3, S::clamp),
        detail::choice(P::orbitMode, "orbitMode", "Orbit Mode", choices::orbitMode, 0, S::clamp),
        detail::ranged(P::orbitRate, "orbitRate", "Orbit Rate", 0.1f, 32.0f, 2.0f, Unit::hz, 0.0f, S::clamp, 3.0f),

        detail::amount(P::pickLX, "pickLX", "Pickup L X", 0.68f, S::pickups, 0.45f),
        detail::amount(P::pickLY, "pickLY", "Pickup L Y", 0.35f, S::pickups, 0.45f),
        detail::amount(P::pickRX, "pickRX", "Pickup R X", 0.68f, S::pickups, 0.45f),
        detail::amount(P::pickRY, "pickRY", "Pickup R Y", 0.65f, S::pickups, 0.45f),
        detail::amount(P::pickupBlend, "pickupBlend", "Velocity Mix", 0.82f, S::pickups, 0.5f),
        detail::ranged(P::subPivot, "subPivot", "Sub Pivot", 20.0f, 400.0f, 110.0f, Unit::hz, 0.0f, S::pickups,
                       kCutoffReachOctaves),
        detail::toggle(P::subMono, "subMono", "Sub Mono", true, S::pickups),
        detail::ranged(P::tilt, "tilt", "Tilt", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, S::pickups, 12.0f),
        detail::amount(P::mix, "mix", "Mix", 0.85f, S::pickups, 1.0f),

        detail::ranged(P::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::toggle(P::limit, "limit", "Limit", true, S::output),
        detail::ranged(P::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::output),
        detail::amount(P::motion, "motion", "Motion", 0.65f, S::motion),
        detail::ranged(P::envSens, "envSens", "Env Sens", -12.0f, 24.0f, 6.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::envAttack, "envAttack", "Env Attack", 1.0f, 250.0f, 12.0f, Unit::ms, 0.0f, S::output),
        detail::ranged(P::envRelease, "envRelease", "Env Release", 10.0f, 2000.0f, 220.0f, Unit::ms, 0.0f, S::output),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),

        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 2, S::setup)),
        detail::setup(detail::unrouted(
            detail::ranged(P::glide, "glide", "Glide", 0.0f, 700.0f, 35.0f, Unit::ms, 3.0f, S::setup))),
        detail::setup(detail::choice(P::envSource, "envSource", "Env Source", choices::envSource, 0, S::output)),
        detail::setup(detail::choice(P::computeMode, "computeMode", "Compute", choices::computeMode, 0, S::setup)),
    };
    return hba::core::joinRows(
        std::to_array(fixed), detail::lane(0, {.on = 1.0f, .rate = 5}), detail::lane(1, {.rate = 6, .phase = 90.0f}),
        detail::lane(2, {.rate = 7, .phase = 180.0f}), detail::lane(3, {.rate = 8, .phase = 270.0f}));
}
} // namespace detail

inline constexpr auto kParams =
    hba::core::hostTable(detail::makeParamTable(), {"quality", "glide", "envSource", "computeMode"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);
static_assert(kAutomatableCount == 109);

constexpr const ParamSpec& spec(ParamId id) noexcept {
    return kParams[std::min(static_cast<std::size_t>(id), static_cast<std::size_t>(kParamCount) - 1)];
}

namespace detail {
constexpr int featuredCount() {
    int n = 0;
    for (const auto& s : kParams)
        n += s.featured ? 1 : 0;
    return n;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        if (s.featured != (i < kFeaturedCount) || static_cast<std::size_t>(s.id) != i || s.key.empty() ||
            s.name.empty())
            return false;
        if (!(s.min < s.max) || s.def < s.min || s.def > s.max || s.skew < 0.0f)
            return false;
        if (s.skew == 0.0f && s.min <= 0.0f)
            return false;
        if (s.kind != ParamKind::continuous && s.choices.size() != static_cast<std::size_t>(s.max) + 1)
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (kParams[j].key == s.key || kParams[j].name == s.name)
                return false;
    }
    return true;
}
} // namespace detail
static_assert(detail::tableIsValid(), "Wakefield parameter table is inconsistent");
static_assert(detail::featuredCount() == kFeaturedCount && kFeaturedCount <= 64,
              "at most 64 featured parameters for Live");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7);

inline float clampValue(const ParamSpec& s, float v) noexcept HBA_NONBLOCKING {
    return hba::core::clampParam(v, s.min, s.max, s.def, s.kind == ParamKind::continuous);
}
inline float toNormalised(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept {
    return {s.unit, s.min < 0.0f, s.id == ParamId::subPivot};
}

constexpr bool isModSpeed(ParamId id) noexcept { return id >= ParamId::mod1Speed && id <= ParamId::mod4Speed; }

struct Params {
    std::array<float, kParamCount> values{};

    static constexpr Params defaults() noexcept {
        Params p;
        for (std::size_t i = 0; i < kParams.size(); ++i)
            p.values[i] = kParams[i].def;
        return p;
    }

    constexpr float& operator[](ParamId id) noexcept { return values[static_cast<std::size_t>(id)]; }
    constexpr float operator[](ParamId id) const noexcept { return values[static_cast<std::size_t>(id)]; }

    int choice(ParamId id) const noexcept HBA_NONBLOCKING {
        const auto& s = spec(id);
        return std::clamp(static_cast<int>(std::lround((*this)[id])), static_cast<int>(s.min), static_cast<int>(s.max));
    }
    bool on(ParamId id) const noexcept HBA_NONBLOCKING { return (*this)[id] >= 0.5f; }
    void set(ParamId id, float v) noexcept HBA_NONBLOCKING { (*this)[id] = clampValue(spec(id), v); }

    bool operator==(const Params&) const = default;
};

std::optional<ParamId> findParam(std::string_view key);
std::string formatValue(const ParamSpec& s, float real);
std::optional<float> parseValueText(const ParamSpec& s, std::string_view text);

} // namespace wk
