// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kindred's parameters: one table the engine, the editor, the host, the kits and the matrix all read.
//
// Conventions (the studio kit's): a "%" value is stored 0..1 (or -1..1) and shown x100; `skew` maps the normalised
// position as real = min + span * norm^skew, 0 meaning logarithmic; times that span decades are logarithmic where
// they start above zero and power-tapered where zero is a setting. Every continuous parameter is a modulation
// destination unless its `mod` says none (the macros, which are sources, and the tempo).
//
// The eight macro IDs come first. Featured rows guide controller layouts. hostTable decides automation.
#pragma once

#include <hba/core/automation.h>

#include <hba/core/lane_params.h>
#include <hba/core/modulation.h>
#include <hba/core/param_math.h>
#include <hba/core/sample_engine_params.h>
#include <hba/core/value_text.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace kd {

inline constexpr int kMacroCount = 8;
inline constexpr int kModCount = 4;
inline constexpr int kPadCount = 9;
inline constexpr int kOutputCount = 1 + kPadCount;

using hba::core::ModScale;
using hba::core::ModTiming;
using hba::core::Unit;

// The pads in order: six drum roles, then three for any other sound.
inline constexpr std::array<std::string_view, kPadCount> kPadNames{"Kick", "Snare",  "Clap",   "Closed hat", "Open hat",
                                                                   "Tom",  "Flex 1", "Flex 2", "Flex 3"};
// The MIDI note each pad answers and sends (General MIDI drums for the six roles).
inline constexpr std::array<int, kPadCount> kPadNotes{36, 38, 39, 42, 46, 43, 37, 40, 41};

enum class ParamKind : std::uint8_t { continuous, toggle, choice };

// Where the editor shows a parameter: a pad's Sample, Envelope or Engine tab, its choices, the kit, the pattern,
// Motion.
enum class Section : std::uint8_t { macro, sample, envelope, playback, kit, pattern, output, motion, engine };

// A pad's values. The first kPadLiveFieldCount are featured and sit in the first banks; the rest follow the 64.
// After Kindred's own come the sample engines' rows (hba/core/sample_engine_params.h), in SampleField's order.
enum class PadField : std::uint8_t {
    level,
    tune,
    speed,
    start,
    end,
    loop,
    pan,
    fade,
    attack,
    hold,
    decay,
    sustain,
    release,
    mode,
    engine,
    reverse,
    mute,
    solo,
    choke,
    bus,
    output,
    // Granular
    size,
    density,
    jitter,
    spread,
    smooth,
    spacing,
    taps,
    taper,
    // Spectral
    fill,
    blur,
    sift,
    low,
    high,
    comb,
    // Additive
    partials,
    wobble,
    oddEven,
    inharmonic,
    shift,
    noise,
    // Spectral and Additive
    formant,
};
inline constexpr int kPadLiveFieldCount = 6;
inline constexpr int kPadOwnFieldCount = 21; // Kindred's own, before the engines' rows
inline constexpr int kPadFieldCount = kPadOwnFieldCount + static_cast<int>(hba::core::kSampleFieldCount);
inline constexpr int kPadSetupFieldCount = kPadFieldCount - kPadLiveFieldCount;

// A sample engine's row as a pad's field, and back.
constexpr PadField padField(hba::core::SampleField field) noexcept {
    return static_cast<PadField>(kPadOwnFieldCount + static_cast<int>(field));
}
constexpr bool isSampleField(PadField field) noexcept { return static_cast<int>(field) >= kPadOwnFieldCount; }
constexpr hba::core::SampleField sampleField(PadField field) noexcept {
    return static_cast<hba::core::SampleField>(static_cast<int>(field) - kPadOwnFieldCount);
}
static_assert(padField(hba::core::SampleField::size) == PadField::size &&
                  padField(hba::core::SampleField::taper) == PadField::taper &&
                  padField(hba::core::SampleField::fill) == PadField::fill &&
                  padField(hba::core::SampleField::partials) == PadField::partials &&
                  padField(hba::core::SampleField::formant) == PadField::formant &&
                  static_cast<int>(PadField::formant) == kPadFieldCount - 1,
              "PadField lists the sample engines' rows after Kindred's own, in hba::core::SampleField's order");

// A Motion modulator's settings, numbered as hba::core::LaneField numbers them (Speed with the rest: no Motion row is
// featured).
enum class ModField : std::uint8_t {
    on,
    rate, // the length (a note value)
    phase,
    depth,
    shape,
    follow,
    ratio,
    mode,
    hz, // the rate in the free modes
    sustain,
    loop,
    feel,
    speed,
    swing,
};
inline constexpr int kModFieldCount = 14;

#define KD_PAD_LIVE_IDS(n) pad##n##Level, pad##n##Tune, pad##n##Speed, pad##n##Start, pad##n##End, pad##n##Loop
#define KD_PAD_SETUP_IDS(n)                                                                                            \
    pad##n##Pan, pad##n##Fade, pad##n##Attack, pad##n##Hold, pad##n##Decay, pad##n##Sustain, pad##n##Release,          \
        pad##n##Mode, pad##n##Engine, pad##n##Reverse, pad##n##Mute, pad##n##Solo, pad##n##Choke, pad##n##Bus,         \
        pad##n##Output, pad##n##Size, pad##n##Density, pad##n##Jitter, pad##n##Spread, pad##n##Smooth,                 \
        pad##n##Spacing, pad##n##Taps, pad##n##Taper, pad##n##Fill, pad##n##Blur, pad##n##Sift, pad##n##Low,           \
        pad##n##High, pad##n##Comb, pad##n##Partials, pad##n##Wobble, pad##n##OddEven, pad##n##Inharmonic,             \
        pad##n##Shift, pad##n##Noise, pad##n##Formant
#define KD_LANE_IDS(n)                                                                                                 \
    mod##n##On, mod##n##Rate, mod##n##Phase, mod##n##Depth, mod##n##Shape, mod##n##Follow, mod##n##Ratio,              \
        mod##n##Mode, mod##n##Hz, mod##n##Sustain, mod##n##Loop, mod##n##Feel, mod##n##Speed, mod##n##Swing

enum class ParamId : std::uint16_t {
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,

    KD_PAD_LIVE_IDS(1),
    KD_PAD_LIVE_IDS(2),
    KD_PAD_LIVE_IDS(3),
    KD_PAD_LIVE_IDS(4),
    KD_PAD_LIVE_IDS(5),
    KD_PAD_LIVE_IDS(6),
    KD_PAD_LIVE_IDS(7),
    KD_PAD_LIVE_IDS(8),
    KD_PAD_LIVE_IDS(9),

    level,
    swing,

    KD_PAD_SETUP_IDS(1),
    KD_PAD_SETUP_IDS(2),
    KD_PAD_SETUP_IDS(3),
    KD_PAD_SETUP_IDS(4),
    KD_PAD_SETUP_IDS(5),
    KD_PAD_SETUP_IDS(6),
    KD_PAD_SETUP_IDS(7),
    KD_PAD_SETUP_IDS(8),
    KD_PAD_SETUP_IDS(9),

    tune,
    speed,
    bodyLevel,
    airLevel,
    tempo,
    followHost,
    matchHits,

    KD_LANE_IDS(1),
    KD_LANE_IDS(2),
    KD_LANE_IDS(3),
    KD_LANE_IDS(4),

    count
};

#undef KD_PAD_LIVE_IDS
#undef KD_PAD_SETUP_IDS
#undef KD_LANE_IDS

inline constexpr int kParamCount = static_cast<int>(ParamId::count);
inline constexpr int kFeaturedCount = 64;

constexpr ParamId macroParam(int macro) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

constexpr ParamId padParam(int pad, PadField field) noexcept {
    const int p = std::clamp(pad, 0, kPadCount - 1);
    const int f = static_cast<int>(field);
    if (f < kPadLiveFieldCount)
        return static_cast<ParamId>(static_cast<int>(ParamId::pad1Level) + p * kPadLiveFieldCount + f);
    return static_cast<ParamId>(static_cast<int>(ParamId::pad1Pan) + p * kPadSetupFieldCount + f - kPadLiveFieldCount);
}

// The pad a parameter belongs to, or -1 for the kit's own, the macros and Motion.
constexpr int padOf(ParamId id) noexcept {
    const int i = static_cast<int>(id);
    const int live = static_cast<int>(ParamId::pad1Level), setup = static_cast<int>(ParamId::pad1Pan);
    if (i >= live && i < live + kPadCount * kPadLiveFieldCount)
        return (i - live) / kPadLiveFieldCount;
    if (i >= setup && i < setup + kPadCount * kPadSetupFieldCount)
        return (i - setup) / kPadSetupFieldCount;
    return -1;
}

// Which of its pad's values a parameter is; only meaningful where padOf(id) >= 0.
constexpr PadField padFieldOf(ParamId id) noexcept {
    const int i = static_cast<int>(id);
    const int live = static_cast<int>(ParamId::pad1Level), setup = static_cast<int>(ParamId::pad1Pan);
    if (i >= live && i < live + kPadCount * kPadLiveFieldCount)
        return static_cast<PadField>((i - live) % kPadLiveFieldCount);
    return static_cast<PadField>(kPadLiveFieldCount + (i - setup) % kPadSetupFieldCount);
}

// What a kit saves and loads. Each pad's output bus stays the session's: a kit that moved a pad to another bus would
// undo the mixer set up in the host.
constexpr bool presetCarries(ParamId id) noexcept { return padOf(id) < 0 || padFieldOf(id) != PadField::output; }

constexpr ParamId modParam(int mod, ModField field) noexcept {
    return static_cast<ParamId>(static_cast<int>(ParamId::mod1On) + std::clamp(mod, 0, kModCount - 1) * kModFieldCount +
                                static_cast<int>(field));
}

// How a pad plays its region: once through, while its note is held, or looping [Loop, End) while held.
enum class PadMode : std::uint8_t { oneShot, gate, loop };
// What plays a pad's file: Classic reads it like tape; Granular, Additive and Spectral resynthesise it, so Speed and
// Tune move apart and Start scrubs while it sounds.
enum class PadEngine : std::uint8_t { classic, granular, additive, spectral };
// The pad's output bus.
enum class Bus : std::uint8_t { body, air };
using ModMode = hba::dsp::LaneMode;
using ModShape = hba::dsp::LaneWaveform;

struct ParamSpec {
    ParamId id{};
    std::string_view key;  // stable: kits, sessions and the host's parameter IDs
    std::string_view name; // "Kick tune"
    ParamKind kind = ParamKind::continuous;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    Unit unit = Unit::none;
    // real = min + (max - min) * normalised^skew. Zero means logarithmic.
    float skew = 1.0f;
    std::span<const std::string_view> choices{};
    bool featured = false;
    // How a route moves it (automatic: octaves on a log scale, wrapping in degrees, else linear; a choice or toggle is
    // never a destination), how far at full depth (0: two octaves on a log scale, else half the range), and when the
    // engine reads it: `hit` when a pad starts, `block` while it sounds.
    ModScale mod = ModScale::automatic;
    float modReach = 0.0f;
    ModTiming timing = ModTiming::block;
    Section section = Section::kit;
    // How far a Mutate may move it at full amount (hba/core/mutate.h); Kindred has none.
    float mutate = 0.0f;
    // A continuous value that plays in whole numbers (Partials): held to them and written without a fraction.
    bool whole = false;
    // A percentage placed finely (a region's points) is written to a tenth below 10%; every other is written whole.
    bool fine = false;
    bool automatable = true;
    // Which release it came with, counted from 1. An Audio Unit lists its parameters by this first, so a row added
    // after a release takes one more than any it shipped, and every older parameter keeps its place in the host's list.
    int versionHint = 1;
};

namespace choices {
inline constexpr std::array<std::string_view, 2> offOn{"Off", "On"};
inline constexpr std::array<std::string_view, 3> mode{"One shot", "Gate", "Loop"};
inline constexpr std::array<std::string_view, 4> engine{"Classic", "Granular", "Additive", "Spectral"};
inline constexpr std::array<std::string_view, 5> choke{"Off", "1", "2", "3", "4"};
inline constexpr std::array<std::string_view, 2> bus{"Body", "Air"};
inline constexpr std::array<std::string_view, kOutputCount> output{"Main",     "Kick", "Snare",  "Clap",   "Closed hat",
                                                                   "Open hat", "Tom",  "Flex 1", "Flex 2", "Flex 3"};

inline constexpr auto& modRate = hba::dsp::kLaneLengthLabels;
inline constexpr auto& modFeel = hba::dsp::kLaneFeelLabels;
inline constexpr std::array<std::string_view, 9> modShape{
    "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square", "Steps", "Custom", "Drift", "ADSR",
};
inline constexpr std::array<std::string_view, kModCount + 1> modFollow{"Own", "Mod 1", "Mod 2", "Mod 3", "Mod 4"};
inline constexpr auto& modRatio = hba::dsp::kLaneRatioLabels;
inline constexpr std::array<std::string_view, 5> modMode{"Sync", "Retrig", "Envelope", "Free", "Free R"};
} // namespace choices

// Quarter notes per Motion cycle for each length choice (32 bars .. 1/32).
inline constexpr auto& kModRateQuarters = hba::dsp::kLaneLengthQuarters;

// A pad's level, as Cutline's lanes have it, and the buses' levels.
inline constexpr float kLevelMinDb = -48.0f;
inline constexpr float kLevelMaxDb = 6.0f;
// Tune, a pad's and the kit's: two octaves either way.
inline constexpr float kTuneSemitones = 24.0f;
// Speed, a pad's and the kit's: 0 (a freeze, or a tape stopped) to four times. Skew 2 puts 100% at the middle of the
// travel, a quarter speed at a quarter, as Kymogram's Speed has it.
inline constexpr float kSpeedMax = 4.0f;
inline constexpr float kSpeedSkew = 2.0f;
// The output level: silent at its floor.
inline constexpr float kOutputMinDb = -60.0f;
// The taper that puts -18 dB at the middle of the output's travel: (42 / 60)^(1 / skew) = 1 / 2.
inline constexpr float kOutputSkew = 0.514573f;
inline constexpr float kTempoMin = 40.0f;
inline constexpr float kTempoMax = 240.0f;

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
                           std::span<const std::string_view> list, int def, Section section) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::choice,
            .max = static_cast<float>(list.size() - 1),
            .def = static_cast<float>(def),
            .choices = list,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec toggle(ParamId id, std::string_view key, std::string_view name, bool def, Section section) {
    return {.id = id,
            .key = key,
            .name = name,
            .kind = ParamKind::toggle,
            .def = def ? 1.0f : 0.0f,
            .choices = choices::offOn,
            .mod = ModScale::none,
            .section = section};
}
constexpr ParamSpec featured(ParamSpec s) {
    s.featured = true;
    return s;
}
constexpr ParamSpec fine(ParamSpec s) {
    s.fine = true;
    return s;
}
constexpr ParamSpec hinted(int versionHint, ParamSpec s) {
    s.versionHint = versionHint;
    return s;
}
constexpr ParamSpec unrouted(ParamSpec s) {
    s.mod = ModScale::none;
    return s;
}
constexpr ParamSpec macro(ParamId id, std::string_view key, std::string_view name) {
    return featured(unrouted(amount(id, key, name, 0.0f, Section::macro)));
}

using PadText = std::array<std::string_view, kPadOwnFieldCount>;

// A pad's six live rows: what the engine reads while the pad sounds (Classic takes Start
// at each hit; the other engines scrub with it).
constexpr std::array<ParamSpec, kPadLiveFieldCount> padLiveRows(int pad, const PadText& keys, const PadText& names) {
    const auto id = [pad](PadField f) { return padParam(pad, f); };
    const auto at = [](PadField f) { return static_cast<std::size_t>(f); };
    using F = PadField;
    return {{
        featured(ranged(id(F::level), keys[at(F::level)], names[at(F::level)], kLevelMinDb, kLevelMaxDb, 0.0f, Unit::dB,
                        1.0f, Section::sample, 24.0f)),
        featured(ranged(id(F::tune), keys[at(F::tune)], names[at(F::tune)], -kTuneSemitones, kTuneSemitones, 0.0f,
                        Unit::semitones, 1.0f, Section::sample, kTuneSemitones)),
        featured(ranged(id(F::speed), keys[at(F::speed)], names[at(F::speed)], 0.0f, kSpeedMax, 1.0f, Unit::percent,
                        kSpeedSkew, Section::sample, 1.0f)),
        fine(featured(amount(id(F::start), keys[at(F::start)], names[at(F::start)], 0.0f, Section::sample, 1.0f))),
        fine(featured(amount(id(F::end), keys[at(F::end)], names[at(F::end)], 1.0f, Section::sample, 1.0f))),
        fine(featured(amount(id(F::loop), keys[at(F::loop)], names[at(F::loop)], 0.0f, Section::sample, 1.0f))),
    }};
}

// A pad's other rows of its own: matrix destinations the host reaches through a macro, then its choices.
constexpr std::array<ParamSpec, kPadOwnFieldCount - kPadLiveFieldCount> padOwnSetupRows(int pad, const PadText& keys,
                                                                                        const PadText& names) {
    const auto id = [pad](PadField f) { return padParam(pad, f); };
    const auto at = [](PadField f) { return static_cast<std::size_t>(f); };
    using F = PadField;
    // The two hats share a choke group, so the closed hat cuts the open one, and play on the Air bus.
    const bool hat = pad == 3 || pad == 4;
    return {{
        ParamSpec{.id = id(F::pan),
                  .key = keys[at(F::pan)],
                  .name = names[at(F::pan)],
                  .min = -1.0f,
                  .unit = Unit::percent,
                  .modReach = 1.0f,
                  .section = Section::sample},
        ranged(id(F::fade), keys[at(F::fade)], names[at(F::fade)], 0.0f, 20.0f, 1.0f, Unit::ms, 2.0f, Section::sample),
        ranged(id(F::attack), keys[at(F::attack)], names[at(F::attack)], 0.0f, 1000.0f, 0.0f, Unit::ms, 3.0f,
               Section::envelope),
        ranged(id(F::hold), keys[at(F::hold)], names[at(F::hold)], 0.0f, 2000.0f, 0.0f, Unit::ms, 3.0f,
               Section::envelope),
        ranged(id(F::decay), keys[at(F::decay)], names[at(F::decay)], 0.0f, 3000.0f, 100.0f, Unit::ms, 3.0f,
               Section::envelope),
        amount(id(F::sustain), keys[at(F::sustain)], names[at(F::sustain)], 1.0f, Section::envelope),
        ranged(id(F::release), keys[at(F::release)], names[at(F::release)], 1.0f, 3000.0f, 60.0f, Unit::ms, 0.0f,
               Section::envelope),
        choice(id(F::mode), keys[at(F::mode)], names[at(F::mode)], choices::mode, 0, Section::playback),
        choice(id(F::engine), keys[at(F::engine)], names[at(F::engine)], choices::engine, 0, Section::playback),
        toggle(id(F::reverse), keys[at(F::reverse)], names[at(F::reverse)], false, Section::playback),
        toggle(id(F::mute), keys[at(F::mute)], names[at(F::mute)], false, Section::playback),
        toggle(id(F::solo), keys[at(F::solo)], names[at(F::solo)], false, Section::playback),
        choice(id(F::choke), keys[at(F::choke)], names[at(F::choke)], choices::choke, hat ? 1 : 0, Section::playback),
        choice(id(F::bus), keys[at(F::bus)], names[at(F::bus)], choices::bus, hat ? 1 : 0, Section::playback),
        hinted(2,
               choice(id(F::output), keys[at(F::output)], names[at(F::output)], choices::output, 0, Section::playback)),
    }};
}

// The sample engines' rows of a pad, keyed "pad1Size" and named as Kindred names a pad's values ("Kick size"); the
// ranges, tapers and labels are the shared rows'. A full route moves a share ("%") across its whole travel; the others
// as Kindred's own move, half their range (Formant two octaves, as Tune) or two octaves on a logarithmic row.
inline constexpr hba::core::SampleWords kPadSampleWords{
    "size", "density", "jitter", "spread",   "smooth", "spacing",  "taps",       "taper", "fill",  "blur",   "sift",
    "low",  "high",    "comb",   "partials", "wobble", "odd/even", "inharmonic", "shift", "noise", "formant"};
inline constexpr std::array<std::string_view, kPadCount> kPadKeyStems{"pad1", "pad2", "pad3", "pad4", "pad5",
                                                                      "pad6", "pad7", "pad8", "pad9"};
inline constexpr auto kPadSampleText = [] {
    std::array<hba::core::SampleText, kPadCount> texts{};
    for (std::size_t p = 0; p < texts.size(); ++p)
        texts[p] =
            hba::core::sampleText(-1, {.keyStem = kPadKeyStems[p], .nameStem = kPadNames[p], .words = kPadSampleWords});
    return texts;
}();

constexpr ParamSpec sampleSpec(const hba::core::SampleRow& row) {
    ParamSpec s{.id = padParam(row.index, padField(row.field)),
                .key = row.key,
                .name = row.name,
                .min = row.min,
                .max = row.max,
                .def = row.def,
                .unit = row.unit,
                .skew = row.skew,
                .section = Section::engine,
                .whole = row.whole};
    if (!row.choices.empty()) {
        s.kind = ParamKind::choice;
        s.choices = row.choices;
        s.mod = ModScale::none;
    } else if (row.skew != 0.0f) {
        s.modReach = row.unit == Unit::percent ? std::max(row.max, -row.min) : (row.max - row.min) * 0.5f;
    }
    return s;
}

constexpr auto padSampleRows(int pad) {
    return hba::core::writeSampleRows<ParamSpec>(
        hba::core::sampleRows(kPadSampleText[static_cast<std::size_t>(pad)], pad), sampleSpec);
}

// A pad's rows after the 64: its own, then the sample engines'.
constexpr std::array<ParamSpec, kPadSetupFieldCount> padSetupRows(int pad, const PadText& keys, const PadText& names) {
    return hba::core::joinRows(padOwnSetupRows(pad, keys, names), padSampleRows(pad));
}

inline constexpr auto kLaneText = hba::core::laneTexts<kModCount>();
inline constexpr std::array<hba::core::LaneField, kModFieldCount> kLaneOrder{
    hba::core::LaneField::on,      hba::core::LaneField::rate,  hba::core::LaneField::phase,
    hba::core::LaneField::depth,   hba::core::LaneField::shape, hba::core::LaneField::follow,
    hba::core::LaneField::ratio,   hba::core::LaneField::mode,  hba::core::LaneField::hz,
    hba::core::LaneField::sustain, hba::core::LaneField::loop,  hba::core::LaneField::feel,
    hba::core::LaneField::speed,   hba::core::LaneField::swing};

constexpr ParamSpec laneSpec(const hba::core::LaneRow& row) {
    using F = hba::core::LaneField;
    ParamSpec s{.id = modParam(row.lane, hba::core::laneField<ModField>(row.field)),
                .key = row.key,
                .name = row.name,
                .min = row.min,
                .max = row.max,
                .def = row.def,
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
    case F::speed:
        // Read in kLaneSpeeds' steps (hba::dsp::laneSpeedStep), so a swept speed stays on the bar.
        s.unit = Unit::ratio;
        s.skew = 0.0f;
        s.modReach = 2.0f;
        break;
    case F::swing:
        s.unit = Unit::percent;
        s.modReach = row.max - row.min;
        break;
    }
    return s;
}

constexpr auto lane(int m, const hba::core::LaneDefaults& defaults) {
    return hba::core::writeLane<ParamSpec>(
        hba::core::laneRows(kLaneText[static_cast<std::size_t>(m)], m, kLaneOrder, defaults), laneSpec);
}
} // namespace detail

#define KD_PAD_TEXT(n, Name)                                                                                           \
    detail::PadText{"pad" #n "Level",   "pad" #n "Tune",    "pad" #n "Speed",   "pad" #n "Start",  "pad" #n "End",     \
                    "pad" #n "Loop",    "pad" #n "Pan",     "pad" #n "Fade",    "pad" #n "Attack", "pad" #n "Hold",    \
                    "pad" #n "Decay",   "pad" #n "Sustain", "pad" #n "Release", "pad" #n "Mode",   "pad" #n "Engine",  \
                    "pad" #n "Reverse", "pad" #n "Mute",    "pad" #n "Solo",    "pad" #n "Choke",  "pad" #n "Bus",     \
                    "pad" #n "Output"},                                                                                \
        detail::PadText{                                                                                               \
            Name " level",   Name " tune", Name " speed",  Name " start",   Name " end",   Name " loop",               \
            Name " pan",     Name " fade", Name " attack", Name " hold",    Name " decay", Name " sustain",            \
            Name " release", Name " mode", Name " engine", Name " reverse", Name " mute",  Name " solo",               \
            Name " choke",   Name " bus",  Name " output"}

namespace detail {
inline constexpr std::array<std::pair<PadText, PadText>, kPadCount> kPadText{{
    {KD_PAD_TEXT(1, "Kick")},
    {KD_PAD_TEXT(2, "Snare")},
    {KD_PAD_TEXT(3, "Clap")},
    {KD_PAD_TEXT(4, "Closed hat")},
    {KD_PAD_TEXT(5, "Open hat")},
    {KD_PAD_TEXT(6, "Tom")},
    {KD_PAD_TEXT(7, "Flex 1")},
    {KD_PAD_TEXT(8, "Flex 2")},
    {KD_PAD_TEXT(9, "Flex 3")},
}};

template <std::size_t N, typename Rows> constexpr auto everyPad(Rows rows) {
    std::array<ParamSpec, N * kPadCount> out{};
    for (int p = 0; p < kPadCount; ++p) {
        const auto& [keys, names] = kPadText[static_cast<std::size_t>(p)];
        const auto part = rows(p, keys, names);
        for (std::size_t i = 0; i < N; ++i)
            out[static_cast<std::size_t>(p) * N + i] = part[i];
    }
    return out;
}

constexpr std::array<ParamSpec, kParamCount> makeParamTable() {
    using P = ParamId;
    constexpr std::array macros{
        macro(P::macro1, "macro1", "Macro 1"), macro(P::macro2, "macro2", "Macro 2"),
        macro(P::macro3, "macro3", "Macro 3"), macro(P::macro4, "macro4", "Macro 4"),
        macro(P::macro5, "macro5", "Macro 5"), macro(P::macro6, "macro6", "Macro 6"),
        macro(P::macro7, "macro7", "Macro 7"), macro(P::macro8, "macro8", "Macro 8"),
    };
    constexpr std::array output{
        featured(ranged(P::level, "level", "Output", kOutputMinDb, 0.0f, -9.0f, Unit::dB, kOutputSkew, Section::output,
                        24.0f)),
        featured(amount(P::swing, "swing", "Swing", 0.0f, Section::pattern, 1.0f)),
    };
    constexpr std::array kit{
        ranged(P::tune, "tune", "Kit tune", -kTuneSemitones, kTuneSemitones, 0.0f, Unit::semitones, 1.0f, Section::kit,
               kTuneSemitones),
        ranged(P::speed, "speed", "Kit speed", 0.0f, kSpeedMax, 1.0f, Unit::percent, kSpeedSkew, Section::kit, 1.0f),
        ranged(P::bodyLevel, "bodyLevel", "Body level", kLevelMinDb, kLevelMaxDb, 0.0f, Unit::dB, 1.0f, Section::kit,
               24.0f),
        ranged(P::airLevel, "airLevel", "Air level", kLevelMinDb, kLevelMaxDb, 0.0f, Unit::dB, 1.0f, Section::kit,
               24.0f),
        unrouted(ranged(P::tempo, "tempo", "Tempo", kTempoMin, kTempoMax, 96.0f, Unit::none, 1.0f, Section::pattern)),
        toggle(P::followHost, "followHost", "Follow host", true, Section::pattern),
        toggle(P::matchHits, "matchHits", "Match hits", true, Section::output),
    };
    return hba::core::joinRows(macros, everyPad<kPadLiveFieldCount>(padLiveRows), output,
                               everyPad<kPadSetupFieldCount>(padSetupRows), kit,
                               // Mod 1 starts on, a bar long; the others off, each a step shorter.
                               lane(0, {.on = 1.0f, .rate = 5}), lane(1, {.rate = 6, .phase = 90.0f}),
                               lane(2, {.rate = 7, .phase = 180.0f}), lane(3, {.rate = 8, .phase = 270.0f}));
}
} // namespace detail

#undef KD_PAD_TEXT

inline constexpr auto kParams = hba::core::hostTable(detail::makeParamTable());
inline constexpr int kAutomatableCount = hba::core::automationCount(kParams);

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
constexpr bool featuredComeFirst() {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (kParams[i].featured != (i < static_cast<std::size_t>(kFeaturedCount)))
            return false;
    return true;
}
constexpr bool rowsInIdOrder() {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (static_cast<std::size_t>(kParams[i].id) != i)
            return false;
    return true;
}
// No two rows share a text: sorted by its hash, so the check stays within the compiler's constexpr budget at 500 rows.
constexpr std::uint64_t textHash(std::string_view text) {
    std::uint64_t h = 14695981039346656037ull;
    for (const char c : text)
        h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}
template <typename Text> constexpr bool unique(Text text) {
    std::array<std::pair<std::uint64_t, std::size_t>, kParamCount> hashed{};
    for (std::size_t i = 0; i < kParams.size(); ++i)
        hashed[i] = {textHash(text(kParams[i])), i};
    std::sort(hashed.begin(), hashed.end());
    for (std::size_t i = 1; i < hashed.size(); ++i)
        if (hashed[i].first == hashed[i - 1].first &&
            text(kParams[hashed[i].second]) == text(kParams[hashed[i - 1].second]))
            return false;
    return true;
}
constexpr bool tableIsValid() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        if (s.key.empty() || s.name.empty())
            return false;
        if (!(s.min < s.max) || s.def < s.min || s.def > s.max || s.skew < 0.0f)
            return false;
        if (s.skew == 0.0f && s.min <= 0.0f)
            return false;
        if (s.kind != ParamKind::continuous && s.choices.size() != static_cast<std::size_t>(s.max) + 1)
            return false;
    }
    return unique([](const ParamSpec& p) { return p.key; }) && unique([](const ParamSpec& p) { return p.name; });
}
constexpr bool padParamsMatch() {
    for (int p = 0; p < kPadCount; ++p)
        for (int f = 0; f < kPadFieldCount; ++f) {
            const auto id = padParam(p, static_cast<PadField>(f));
            if (padOf(id) != p || padFieldOf(id) != static_cast<PadField>(f))
                return false;
            const auto field = static_cast<PadField>(f);
            const auto key = isSampleField(field)
                                 ? kPadSampleText[static_cast<std::size_t>(p)].key(sampleField(field))
                                 : kPadText[static_cast<std::size_t>(p)].first[static_cast<std::size_t>(f)];
            if (spec(id).key != key)
                return false;
        }
    return true;
}
constexpr bool modParamsMatch() {
    for (int m = 0; m < kModCount; ++m)
        for (int f = 0; f < kModFieldCount; ++f) {
            const auto key = spec(modParam(m, static_cast<ModField>(f))).key;
            const auto suffix = hba::core::kLaneKeySuffixes[static_cast<std::size_t>(f)];
            if (key.size() != 4 + suffix.size() || key.substr(0, 3) != "mod" || key[3] != static_cast<char>('1' + m) ||
                key.substr(4) != suffix)
                return false;
        }
    return true;
}
} // namespace detail

static_assert(detail::rowsInIdOrder(),
              "kParams has one row per ParamId, in ParamId's order: add a row where the id was added");
static_assert(detail::tableIsValid(), "parameter table is inconsistent: check ranges, defaults, logarithmic rows "
                                      "(min above 0), choice counts, and that every key and name is unique");
static_assert(detail::featuredCount() == kFeaturedCount && kFeaturedCount % 8 == 0,
              "the nine pads, macros, output and swing fill eight performance banks");
static_assert(detail::featuredComeFirst(),
              "the 64 featured parameters come first, in host order: put a new setup row after them");
static_assert(static_cast<int>(ParamId::macro1) == 0 && static_cast<int>(ParamId::macro8) == 7 &&
                  spec(macroParam(3)).key == "macro4",
              "the eight macros are host parameters 0 to 7, so a host's first bank is the macros");
static_assert(static_cast<int>(ParamId::pad1Level) == kMacroCount &&
                  static_cast<int>(ParamId::level) == kMacroCount + kPadCount * kPadLiveFieldCount &&
                  static_cast<int>(ParamId::swing) == kFeaturedCount - 1,
              "each pad's six live values follow the macros, then the output level and the swing close the 64");
static_assert(detail::padParamsMatch(), "padParam(pad, field) names the pad's field, and padOf and padFieldOf undo it");
static_assert(detail::modParamsMatch(), "modParam(mod, field) names the field's parameter");
static_assert(choices::modShape.size() == static_cast<std::size_t>(hba::dsp::LaneWaveform::adsr) + 1);

inline float clampValue(const ParamSpec& s, float v) noexcept HBA_NONBLOCKING {
    const float c = hba::core::clampParam(v, s.min, s.max, s.def, s.kind == ParamKind::continuous);
    return s.whole ? std::round(c) : c;
}
inline float toNormalised(const ParamSpec& s, float real) noexcept HBA_NONBLOCKING {
    return hba::core::toNormalisedLogSkew(real, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}
inline float fromNormalised(const ParamSpec& s, float norm) noexcept HBA_NONBLOCKING {
    return hba::core::fromNormalisedLogSkew(norm, s.min, s.max, s.def, s.skew, s.kind == ParamKind::continuous);
}

// How a parameter's value reads as text (hba/core/value_text.h): a bipolar range carries a sign.
constexpr hba::core::ValueStyle valueStyle(const ParamSpec& s) noexcept { return {s.unit, s.min < 0.0f, false}; }

// A Motion modulator's Speed: it plays in kLaneSpeeds' steps, so its text names the step and typing reads one.
constexpr bool isModSpeed(ParamId id) noexcept {
    for (int m = 0; m < kModCount; ++m)
        if (id == modParam(m, ModField::speed))
            return true;
    return false;
}

struct Params {
    std::array<float, kParamCount> values{};

    constexpr Params() noexcept {
        for (std::size_t i = 0; i < kParams.size(); ++i)
            values[i] = kParams[i].def;
    }
    static constexpr Params defaults() noexcept { return {}; }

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

inline std::optional<ParamId> findParam(std::string_view key) {
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (kParams[i].key == key)
            return static_cast<ParamId>(i);
    return std::nullopt;
}

// Output plays silence at its floor (outputGain), so the floor reads as silence.
inline constexpr std::string_view kSilentText = "-inf dB";

// "+12.0 st", "37%", "3.4%" (a fine one), "35.0 ms", "-9.0 dB", "-inf dB", "96.0 BPM", "x1.5", a choice's name, "On".
inline std::string formatValue(const ParamSpec& s, float real) {
    const float v = clampValue(s, real);
    if (s.id == ParamId::level && v <= s.min)
        return std::string(kSilentText);
    if (s.kind != ParamKind::continuous) {
        const auto index = static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(v)), 0, static_cast<int>(s.choices.size()) - 1));
        return std::string(s.choices[index]);
    }
    if (isModSpeed(s.id))
        return std::string(hba::dsp::laneSpeedLabel(static_cast<double>(v)));
    const double shown = hba::core::withoutRoundTripNoise(v, s.min, s.max);
    if (s.whole && s.unit == Unit::none)
        return std::to_string(std::lround(shown));
    // Whole, but never zero for a value that is not: 0.4% keeps its digit.
    if (s.unit == Unit::percent && !s.fine)
        return hba::core::value_text_detail::number(shown * 100.0, 0, valueStyle(s).sign) + "%";
    if (s.id == ParamId::tempo) {
        char text[24];
        std::snprintf(text, sizeof text, "%.1f BPM", shown);
        return text;
    }
    return hba::core::formatValueText(shown, valueStyle(s));
}

namespace detail {
inline std::string lowerTrimmed(std::string_view text) {
    std::string out;
    for (const char c : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    const auto first = out.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return out.substr(first, out.find_last_not_of(" \t") - first + 1);
}
} // namespace detail

// A typed value, read the way formatValue writes it (and the shared forms: "0.5 s", "-3 dB", "150%", a choice's name,
// "on"/"off", "120 bpm"; Output's "-inf" or "off" is its floor). Clamped to the range; nothing if unreadable.
inline std::optional<float> parseValueText(const ParamSpec& s, std::string_view text) {
    if (s.kind != ParamKind::continuous) {
        const std::string t = detail::lowerTrimmed(text);
        if (t.empty())
            return std::nullopt;
        for (std::size_t i = 0; i < s.choices.size(); ++i)
            if (detail::lowerTrimmed(s.choices[i]) == t)
                return static_cast<float>(i);
        if (s.kind == ParamKind::toggle) {
            if (t == "1" || t == "true" || t == "yes")
                return 1.0f;
            if (t == "0" || t == "false" || t == "no")
                return 0.0f;
        }
        return std::nullopt;
    }
    if (isModSpeed(s.id)) {
        const auto speed = hba::dsp::parseLaneSpeed(text);
        if (!speed)
            return std::nullopt;
        return clampValue(s, static_cast<float>(*speed));
    }
    std::string_view number = text;
    std::string lowered;
    if (s.id == ParamId::level) {
        const auto t = detail::lowerTrimmed(text);
        if (t == "-inf" || t == "-inf db" || t == "-infinity" || t == "-\xe2\x88\x9e" || t == "-\xe2\x88\x9e db" ||
            t == "off")
            return s.min;
    }
    if (s.id == ParamId::tempo) {
        lowered = detail::lowerTrimmed(text);
        if (lowered.size() >= 3 && lowered.ends_with("bpm"))
            lowered.resize(lowered.size() - 3);
        number = lowered;
    }
    const auto value = hba::core::parseValueText(number, valueStyle(s));
    if (!value || !std::isfinite(*value))
        return std::nullopt;
    return clampValue(s, static_cast<float>(*value));
}

// The part of its file a pad plays, in fractions of the file. It plays from `start`; One shot and Gate stop at `end`,
// Loop repeats [loop, end) while held and through the release. Always start <= loop and loop + the shortest length
// <= end <= 1.
struct Region {
    double start = 0.0;
    double loop = 0.0;
    double end = 1.0;
    bool operator==(const Region&) const = default;
};

// The shortest region, and the shortest loop, in frames of the file.
inline constexpr double kMinRegionFrames = 64.0;
// That length as a fraction of a file `frames` long: all of a file shorter than it.
constexpr double minRegionLength(double frames) noexcept HBA_NONBLOCKING {
    return frames > kMinRegionFrames ? kMinRegionFrames / frames : 1.0;
}

// The region a pad plays from its three points as set. A point moved past another pushes nothing: what plays is the
// nearest region in order (the least sum of squared moves), so two points that cross play where they meet. Only Loop
// mode orders Loop; the others play Start to End and keep Loop the nearest place inside it. `minLength` is the
// shortest region and loop, a fraction of the file (minRegionLength).
inline Region playedRegion(double start, double loop, double end, bool looping,
                           double minLength) noexcept HBA_NONBLOCKING {
    const double m = std::clamp(std::isfinite(minLength) ? minLength : 1.0, 1.0e-9, 1.0);
    const double top = 1.0 - m; // where Start and Loop can go, and End less the shortest length
    const auto finite = [](double v, double fallback) { return std::isfinite(v) ? v : fallback; };
    // Least squares under s <= l <= e - m is isotonic regression of (s, l, e - m): pool adjacent violators, then hold
    // every value in [0, 1 - m] (with one bound for all, holding the unbounded answer is the bounded one).
    std::array<double, 3> y{finite(start, 0.0), finite(loop, 0.0), finite(end, 1.0) - m};
    if (!looping)
        y[1] = y[0]; // a free Loop takes no part
    std::array<double, 3> mean{}, weight{};
    std::array<int, 3> count{};
    int blocks = 0;
    for (int i = 0; i < 3; ++i) {
        if (!looping && i == 1)
            continue;
        mean[static_cast<std::size_t>(blocks)] = y[static_cast<std::size_t>(i)];
        weight[static_cast<std::size_t>(blocks)] = 1.0;
        count[static_cast<std::size_t>(blocks)] = 1;
        ++blocks;
        while (blocks > 1 && mean[static_cast<std::size_t>(blocks - 2)] > mean[static_cast<std::size_t>(blocks - 1)]) {
            const auto a = static_cast<std::size_t>(blocks - 2), b = static_cast<std::size_t>(blocks - 1);
            const double w = weight[a] + weight[b];
            mean[a] = (mean[a] * weight[a] + mean[b] * weight[b]) / w;
            weight[a] = w;
            count[a] += count[b];
            --blocks;
        }
    }
    std::array<double, 3> fitted{};
    int at = 0;
    for (int b = 0; b < blocks; ++b)
        for (int k = 0; k < count[static_cast<std::size_t>(b)]; ++k)
            fitted[static_cast<std::size_t>(at++)] = std::clamp(mean[static_cast<std::size_t>(b)], 0.0, top);
    Region r;
    r.start = fitted[0];
    r.end = (looping ? fitted[2] : fitted[1]) + m;
    r.loop = looping ? fitted[1] : std::clamp(finite(loop, 0.0), r.start, r.end - m);
    return r;
}

inline PadMode padMode(const Params& p, int pad) noexcept HBA_NONBLOCKING {
    return static_cast<PadMode>(p.choice(padParam(pad, PadField::mode)));
}
inline PadEngine padEngine(const Params& p, int pad) noexcept HBA_NONBLOCKING {
    return static_cast<PadEngine>(p.choice(padParam(pad, PadField::engine)));
}

// Whether `engine` reads a pad's field: Kindred's own fields every engine reads, the sample rows only the engines
// their row names (Formant both Spectral and Additive), Classic none of them.
constexpr bool engineReads(PadEngine engine, PadField field) noexcept {
    if (!isSampleField(field))
        return true;
    const auto bit = engine == PadEngine::granular   ? hba::core::kGranularBit
                     : engine == PadEngine::spectral ? hba::core::kSpectralBit
                     : engine == PadEngine::additive ? hba::core::kAdditiveBit
                                                     : 0;
    return (hba::core::sampleRange(sampleField(field)).engines & bit) != 0;
}

// A pad's region as it plays, from the played values, for a file `frames` long.
inline Region padRegion(const Params& played, int pad, double frames) noexcept HBA_NONBLOCKING {
    return playedRegion(static_cast<double>(played[padParam(pad, PadField::start)]),
                        static_cast<double>(played[padParam(pad, PadField::loop)]),
                        static_cast<double>(played[padParam(pad, PadField::end)]),
                        padMode(played, pad) == PadMode::loop, minRegionLength(frames));
}

// Start, Loop and End are measured in the order a pad plays, so a reversed pad's point p lies at 1 - p of its file:
// where a picture of the file as it lies draws it, and where a point dragged there puts it.
inline double onFile(double played, bool reverse) noexcept HBA_NONBLOCKING { return reverse ? 1.0 - played : played; }

// A pad's region on its file as it lies, whichever way it plays: its three points, what a hit plays [lo, hi] and
// what its loop repeats [loopLo, loopHi].
struct FileRegion {
    double start = 0.0, loop = 0.0, end = 1.0;
    double lo = 0.0, hi = 1.0, loopLo = 0.0, loopHi = 1.0;
    bool reverse = false;
};
inline FileRegion fileRegion(const Region& r, bool reverse) noexcept HBA_NONBLOCKING {
    FileRegion f;
    f.reverse = reverse;
    f.start = onFile(r.start, reverse);
    f.loop = onFile(r.loop, reverse);
    f.end = onFile(r.end, reverse);
    f.lo = std::min(f.start, f.end);
    f.hi = std::max(f.start, f.end);
    f.loopLo = std::min(f.loop, f.end);
    f.loopHi = std::max(f.loop, f.end);
    return f;
}

// A pad's transposition and speed as played: its own and the kit's, added and multiplied.
inline double padTune(const Params& played, int pad) noexcept HBA_NONBLOCKING {
    return static_cast<double>(played[padParam(pad, PadField::tune)]) + static_cast<double>(played[ParamId::tune]);
}
inline double padSpeed(const Params& played, int pad) noexcept HBA_NONBLOCKING {
    return static_cast<double>(played[padParam(pad, PadField::speed)]) * static_cast<double>(played[ParamId::speed]);
}

// How a pad reads its file, each a ratio to the file's own: how fast its head moves (file seconds per second played;
// 0 holds it where it is) and the pitch it sounds at.
struct Reading {
    double step = 1.0;
    double pitch = 1.0;
    bool operator==(const Reading&) const = default;
};

// Classic is tape: the head moves Speed x 2^(Tune/12) as fast and the pitch goes with it, so a Speed of 0 stops the
// tape. Granular, Additive and Spectral move the head at Speed and sound 2^(Tune/12) apart, so 0 freezes the sound.
inline Reading readSpeed(PadEngine engine, double tune, double speed) noexcept HBA_NONBLOCKING {
    const double ratio = std::exp2(tune / 12.0);
    const double s = std::isfinite(speed) ? std::max(speed, 0.0) : 1.0;
    if (engine == PadEngine::classic)
        return {s * ratio, s * ratio};
    return {s, ratio};
}

} // namespace kd
