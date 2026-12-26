// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Skewline's parameter table. Single source of truth for Engine, host APVTS, presets, UI labels and modulation matrix.
#pragma once

#include <hba/core/automation.h>

#include "sk/giant_fft.h"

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

namespace sk {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

enum class ParamKind : std::uint8_t { continuous, toggle, choice };
enum class Section : std::uint8_t { macro, field, phase, warp, space, output, motion, setup };

enum class ParamId : std::uint8_t {
    // 0..7: Macros (always first eight automatable parameters)
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    // 8..16: Field / Capture / Reorder (9)
    captureLen,
    padMode,
    taper,
    focus,
    cohesion,
    freeze,
    reorderMode,
    reorder,
    seed,

    // 17..26: Phase / Group Delay (10)
    phaseScale,
    phaseMix,
    center,
    shear,
    unfold,
    bounce,
    bounceRate,
    bouncePhase,
    snap,
    snapDiv,

    // 27..42: 16-point Warp Curve (16)
    warp1,
    warp2,
    warp3,
    warp4,
    warp5,
    warp6,
    warp7,
    warp8,
    warp9,
    warp10,
    warp11,
    warp12,
    warp13,
    warp14,
    warp15,
    warp16,

    // 43..49: Space / Sub / Tone (7)
    stereoSpread,
    scrub,
    subPivot,
    subMono,
    tilt,
    crestSafe,
    mix,

    // 50..61: Output / Follow / Motion Speeds (12) -> 62 featured controls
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

    // 62..64: Setup (non-automatable)
    quality,
    glide,
    envSource,

    // 65..116: 4 Motion lanes x 13 non-speed fields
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
inline constexpr int kFeaturedCount = 62;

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

constexpr ParamId warpParam(int i) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::warp1) + std::clamp(i, 0, kWarpPoints - 1));
}

inline constexpr std::array<ParamId, kWarpPoints> kWarps{{
    ParamId::warp1,
    ParamId::warp2,
    ParamId::warp3,
    ParamId::warp4,
    ParamId::warp5,
    ParamId::warp6,
    ParamId::warp7,
    ParamId::warp8,
    ParamId::warp9,
    ParamId::warp10,
    ParamId::warp11,
    ParamId::warp12,
    ParamId::warp13,
    ParamId::warp14,
    ParamId::warp15,
    ParamId::warp16,
}};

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
    float skew = 1.0f; // 0 = logarithmic
    std::span<const std::string_view> choices{};
    bool featured = true;
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming modTiming = ModTiming::block;
    Section section = Section::macro;
    bool automatable = true;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 8> captureLen{"1/4 bar", "1/2 bar", "1 bar", "2 bars",
                                                            "4 bars",  "500 ms",  "1.0 s", "2.0 s"};
inline constexpr std::array<std::string_view, 2> padMode{"Linear 2×", "Circular 1×"};
inline constexpr std::array<std::string_view, 8> reorderMode{"Chrono",     "Reverse",     "Pitch Up",   "Pitch Down",
                                                             "Loud First", "Quiet First", "Interleave", "Shuffle"};
inline constexpr std::array<std::string_view, 4> snapDiv{"4 steps", "8 steps", "16 steps", "32 steps"};
inline constexpr std::array<std::string_view, 2> envSource{"Input", "Sidechain"};
inline constexpr std::array<std::string_view, 3> quality{"Compact 64k", "Standard 128k", "Full 256k"};
inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{"Sine",    "Triangle", "Saw Up", "Saw Down", "Square",
                                                          "Stepped", "Custom",   "Drift",  "Envelope"};
inline constexpr std::array<std::string_view, 5> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

inline constexpr std::array<int, 3> kMaxFftByQuality{65536, 131072, 262144};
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
constexpr ParamSpec bipolar(ParamId id, std::string_view key, std::string_view name, float def, Section section,
                            float reach = 0.0f) {
    return {.id = id,
            .key = key,
            .name = name,
            .min = -1.0f,
            .def = def,
            .unit = Unit::percent,
            .modReach = reach,
            .section = section};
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
                           bool featured = true) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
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

        detail::choice(P::captureLen, "captureLen", "Capture", choices::captureLen, 2, S::field),
        detail::choice(P::padMode, "padMode", "Pad Mode", choices::padMode, 0, S::field),
        detail::ranged(P::taper, "taper", "Taper", 0.0f, 0.15f, 0.02f, Unit::percent, 1.0f, S::field),
        detail::amount(P::focus, "focus", "Focus", 0.35f, S::field, 1.0f),
        detail::amount(P::cohesion, "cohesion", "Cohesion", 0.55f, S::field, 1.0f),
        detail::toggle(P::freeze, "freeze", "Freeze", false, S::field),
        detail::choice(P::reorderMode, "reorderMode", "Order", choices::reorderMode, 0, S::field),
        detail::amount(P::reorder, "reorder", "Reorder", 0.0f, S::field, 1.0f),
        detail::ranged(P::seed, "seed", "Seed", 0.0f, 99.0f, 1.0f, Unit::none, 1.0f, S::field),

        detail::ranged(P::phaseScale, "phaseScale", "Phase Scale", -1.0f, 2.0f, 1.0f, Unit::percent, 1.0f, S::phase,
                       1.5f),
        detail::amount(P::phaseMix, "phaseMix", "Phase Mix", 1.0f, S::phase, 1.0f),
        detail::amount(P::center, "center", "Center", 0.5f, S::phase, 0.5f),
        detail::bipolar(P::shear, "shear", "Shear", 0.0f, S::phase, 1.0f),
        detail::bipolar(P::unfold, "unfold", "Unfold", 0.0f, S::phase, 1.0f),
        detail::amount(P::bounce, "bounce", "Bounce", 0.0f, S::phase, 1.0f),
        detail::ranged(P::bounceRate, "bounceRate", "Bounce Rate", 1.0f, 16.0f, 3.0f, Unit::none, 1.0f, S::phase, 8.0f),
        detail::ranged(P::bouncePhase, "bouncePhase", "Bounce Phase", 0.0f, 360.0f, 0.0f, Unit::degrees, 1.0f, S::phase,
                       180.0f),
        detail::amount(P::snap, "snap", "Snap", 0.0f, S::phase, 1.0f),
        detail::choice(P::snapDiv, "snapDiv", "Grid", choices::snapDiv, 2, S::phase),

        detail::bipolar(P::warp1, "warp1", "Warp 1", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp2, "warp2", "Warp 2", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp3, "warp3", "Warp 3", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp4, "warp4", "Warp 4", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp5, "warp5", "Warp 5", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp6, "warp6", "Warp 6", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp7, "warp7", "Warp 7", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp8, "warp8", "Warp 8", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp9, "warp9", "Warp 9", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp10, "warp10", "Warp 10", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp11, "warp11", "Warp 11", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp12, "warp12", "Warp 12", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp13, "warp13", "Warp 13", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp14, "warp14", "Warp 14", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp15, "warp15", "Warp 15", 0.0f, S::warp, 1.0f),
        detail::bipolar(P::warp16, "warp16", "Warp 16", 0.0f, S::warp, 1.0f),

        detail::bipolar(P::stereoSpread, "stereoSpread", "Stereo Spread", 0.0f, S::space, 1.0f),
        detail::bipolar(P::scrub, "scrub", "Scrub", 0.0f, S::space, 1.0f),
        detail::ranged(P::subPivot, "subPivot", "Sub Pivot", 20.0f, 400.0f, 120.0f, Unit::hz, 0.0f, S::space,
                       kCutoffReachOctaves),
        detail::toggle(P::subMono, "subMono", "Sub Mono", true, S::space),
        detail::ranged(P::tilt, "tilt", "Tilt", -12.0f, 12.0f, 0.0f, Unit::dB, 1.0f, S::space, 12.0f),
        detail::amount(P::crestSafe, "crestSafe", "Crest Safe", 0.75f, S::space, 1.0f),
        detail::amount(P::mix, "mix", "Mix", 1.0f, S::space, 1.0f),

        detail::ranged(P::inputGain, "inputGain", "Input", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::outputGain, "outputGain", "Output", -24.0f, 24.0f, 0.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::toggle(P::limit, "limit", "Limit", true, S::output),
        detail::ranged(P::ceiling, "ceiling", "Ceiling", -12.0f, 0.0f, -0.3f, Unit::dB, 1.0f, S::output),
        detail::amount(P::motion, "motion", "Motion", 0.55f, S::motion),
        detail::ranged(P::envSens, "envSens", "Env Sens", -12.0f, 24.0f, 6.0f, Unit::dB, 1.0f, S::output, 12.0f),
        detail::ranged(P::envAttack, "envAttack", "Env Attack", 1.0f, 250.0f, 18.0f, Unit::ms, 0.0f, S::output),
        detail::ranged(P::envRelease, "envRelease", "Env Release", 10.0f, 2000.0f, 260.0f, Unit::ms, 0.0f, S::output),
        detail::modSpeed(P::mod1Speed, "mod1Speed", "Mod 1 Speed"),
        detail::modSpeed(P::mod2Speed, "mod2Speed", "Mod 2 Speed"),
        detail::modSpeed(P::mod3Speed, "mod3Speed", "Mod 3 Speed"),
        detail::modSpeed(P::mod4Speed, "mod4Speed", "Mod 4 Speed"),

        detail::setup(detail::choice(P::quality, "quality", "Quality", choices::quality, 2, S::setup)),
        detail::setup(detail::unrouted(
            detail::ranged(P::glide, "glide", "Glide", 0.0f, 700.0f, 40.0f, Unit::ms, 3.0f, S::setup))),
        detail::setup(detail::choice(P::envSource, "envSource", "Env Source", choices::envSource, 0, S::output)),
    };
    return hba::core::joinRows(
        std::to_array(fixed), detail::lane(0, {.on = 1.0f, .rate = 5}), detail::lane(1, {.rate = 6, .phase = 90.0f}),
        detail::lane(2, {.rate = 7, .phase = 180.0f}), detail::lane(3, {.rate = 8, .phase = 270.0f}));
}
} // namespace detail

inline constexpr auto kParams = hba::core::hostTable(detail::makeParamTable(), {"quality", "glide", "envSource"});
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);
static_assert(kAutomatableCount == 114);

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
static_assert(detail::tableIsValid(), "Skewline parameter table is inconsistent");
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

} // namespace sk
