// SPDX-License-Identifier: AGPL-3.0-or-later
// The parameter table as compile-time data, private to lg_core: params.cpp serves it (adding each part's style names,
// which live in song.cpp) and perform.cpp reads its ranges on the audio thread, where nothing may wait for a static
// to be initialised.
#pragma once

#include "lg/params.h"

#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>

namespace lg::detail {

constexpr int index(ParamId id) noexcept HBA_NONBLOCKING { return static_cast<int>(id); }

// The four per-part runs (velocity, length, octave; then style, density, register, rate) each hold the parts in
// lg::Role order, and the Motion runs hold each modulator's four values in a row.
constexpr ParamId partParamOf(int part, PartField field) noexcept HBA_NONBLOCKING {
    constexpr std::array<ParamId, 7> kFirst{ParamId::chordsVelocity, ParamId::chordsLength,  ParamId::chordsOctave,
                                            ParamId::chordsStyle,    ParamId::chordsDensity, ParamId::chordsRegister,
                                            ParamId::chordsRate};
    const int p = part < 0 ? 0 : (part >= kPartCount ? kPartCount - 1 : part);
    return static_cast<ParamId>(index(kFirst[static_cast<std::size_t>(field)]) + p);
}

constexpr ParamId motionParamOf(int motion, MotionField field) noexcept HBA_NONBLOCKING {
    const int m = motion < 0 ? 0 : (motion >= kMotionCount ? kMotionCount - 1 : motion);
    const int f = static_cast<int>(field);
    if (f < 4)
        return static_cast<ParamId>(index(ParamId::motion1Speed) + m * 4 + f);
    return static_cast<ParamId>(index(ParamId::motion1Shape) + m * 4 + (f - 4));
}

constexpr int partOfParam(ParamId id) noexcept HBA_NONBLOCKING {
    const int i = index(id);
    if (i >= index(ParamId::chordsVelocity) && i <= index(ParamId::arpOctave))
        return (i - index(ParamId::chordsVelocity)) % kPartCount;
    if (i >= index(ParamId::chordsStyle) && i <= index(ParamId::arpRate))
        return (i - index(ParamId::chordsStyle)) % kPartCount;
    return -1;
}

constexpr int motionOfParam(ParamId id) noexcept HBA_NONBLOCKING {
    const int i = index(id);
    if (i >= index(ParamId::motion1Speed) && i <= index(ParamId::motion2Depth))
        return (i - index(ParamId::motion1Speed)) / 4;
    if (i >= index(ParamId::motion1Shape) && i <= index(ParamId::motion2Feel))
        return (i - index(ParamId::motion1Shape)) / 4;
    return -1;
}

// Play holds everything from the parts' velocities to the second modulator's feel.
constexpr bool isPlayIndex(int i) noexcept HBA_NONBLOCKING {
    return i >= index(ParamId::chordsVelocity) && i <= index(ParamId::motion2Feel);
}

namespace table {

using hba::core::Unit;

constexpr ParamSpec real(std::string_view key, std::string_view name, float min, float max, float def, Unit unit,
                         std::string_view group, ModScale mod = ModScale::none, float reach = 0.0f,
                         float skew = 1.0f) noexcept {
    ParamSpec s;
    s.key = key;
    s.name = name;
    s.kind = ParamKind::real;
    s.min = min;
    s.max = max;
    s.def = def;
    s.skew = skew;
    s.unit = unit;
    s.mod = mod;
    s.reach = reach;
    s.group = group;
    return s;
}

constexpr ParamSpec choice(std::string_view key, std::string_view name, std::span<const std::string_view> choices,
                           float def, std::string_view group, bool automatable = true) noexcept {
    ParamSpec s;
    s.key = key;
    s.name = name;
    s.kind = ParamKind::choice;
    s.min = 0.0f;
    s.max = choices.empty() ? 0.0f : static_cast<float>(choices.size() - 1);
    s.def = def;
    s.choices = choices;
    s.automatable = automatable;
    s.group = group;
    return s;
}

constexpr ParamSpec toggle(std::string_view key, std::string_view name, float def, std::string_view group) noexcept {
    ParamSpec s;
    s.key = key;
    s.name = name;
    s.kind = ParamKind::toggle;
    s.min = 0.0f;
    s.max = 1.0f;
    s.def = def;
    s.group = group;
    return s;
}

} // namespace table

// Every spec but the parts' styles, whose names params.cpp adds.
inline constexpr std::array<ParamSpec, kParamCount> kParamSpecs = [] {
    using namespace table;
    using P = ParamId;
    std::array<ParamSpec, kParamCount> t{};
    const auto at = [&t](P id) -> ParamSpec& { return t[static_cast<std::size_t>(id)]; };

    at(P::macro1) = real("macro1", "Macro 1", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro2) = real("macro2", "Macro 2", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro3) = real("macro3", "Macro 3", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro4) = real("macro4", "Macro 4", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro5) = real("macro5", "Macro 5", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro6) = real("macro6", "Macro 6", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro7) = real("macro7", "Macro 7", 0, 1, 0, Unit::percent, "Macros");
    at(P::macro8) = real("macro8", "Macro 8", 0, 1, 0, Unit::percent, "Macros");
    at(P::land) = choice("land", "Land", kLandChoices, 2, "Performance");
    at(P::scene) = choice("scene", "Scene", kSceneChoices, 0, "Performance");
    at(P::audition) = toggle("audition", "Sound", 1, "Performance");
    at(P::level) = real("level", "Sound level", 0, 1, 0.8f, Unit::percent, "Performance");
    at(P::beat) = toggle("beat", "Click", 0, "Performance");
    at(P::keyChords) = toggle("keyChords", "One-key chords", 1, "Performance");
    at(P::voices) = choice("voices", "Sound source", kVoiceChoices, 1, "Performance");
    at(P::role) = choice("role", "Instance", kRoleChoices, 0, "Performance", false);
    at(P::linkGroup) = choice("linkGroup", "Link Group", kLinkGroupChoices, 0, "Performance", false);

    // What each part plays live.
    at(P::chordsVelocity) =
        real("chordsVelocity", "Chords velocity", 0, 2, 1, Unit::percent, "Chords", ModScale::linear, 1.0f);
    at(P::bassVelocity) = real("bassVelocity", "Bass velocity", 0, 2, 1, Unit::percent, "Bass", ModScale::linear, 1.0f);
    at(P::melodyVelocity) =
        real("melodyVelocity", "Melody velocity", 0, 2, 1, Unit::percent, "Melody", ModScale::linear, 1.0f);
    at(P::arpVelocity) = real("arpVelocity", "Arp velocity", 0, 2, 1, Unit::percent, "Arp", ModScale::linear, 1.0f);
    at(P::chordsLength) =
        real("chordsLength", "Chords length", 0.05f, 3, 1, Unit::percent, "Chords", ModScale::linear, 1.0f);
    at(P::bassLength) = real("bassLength", "Bass length", 0.05f, 3, 1, Unit::percent, "Bass", ModScale::linear, 1.0f);
    at(P::melodyLength) =
        real("melodyLength", "Melody length", 0.05f, 3, 1, Unit::percent, "Melody", ModScale::linear, 1.0f);
    at(P::arpLength) = real("arpLength", "Arp length", 0.05f, 3, 1, Unit::percent, "Arp", ModScale::linear, 1.0f);
    at(P::chordsOctave) = real("chordsOctave", "Chords octave", -2, 2, 0, Unit::none, "Chords", ModScale::linear, 2.0f);
    at(P::bassOctave) = real("bassOctave", "Bass octave", -2, 2, 0, Unit::none, "Bass", ModScale::linear, 2.0f);
    at(P::melodyOctave) = real("melodyOctave", "Melody octave", -2, 2, 0, Unit::none, "Melody", ModScale::linear, 2.0f);
    at(P::arpOctave) = real("arpOctave", "Arp octave", -2, 2, 0, Unit::none, "Arp", ModScale::linear, 2.0f);
    at(P::strum) = real("strum", "Strum", 0, 150, 0, Unit::ms, "Feel", ModScale::linear, 150.0f);
    at(P::swing) = real("swing", "Swing", 0.5f, 0.75f, 0.5f, Unit::percent, "Feel", ModScale::linear, 0.25f);

    // The modulators: what routes can move, then their settings.
    for (int m = 0; m < kMotionCount; ++m) {
        constexpr std::array<std::string_view, 2> kGroup{"Motion 1", "Motion 2"};
        constexpr std::array<std::array<std::string_view, 8>, 2> kKeys{{
            {"motion1Speed", "motion1Phase", "motion1Swing", "motion1Depth", "motion1Shape", "motion1Mode",
             "motion1Length", "motion1Feel"},
            {"motion2Speed", "motion2Phase", "motion2Swing", "motion2Depth", "motion2Shape", "motion2Mode",
             "motion2Length", "motion2Feel"},
        }};
        constexpr std::array<std::array<std::string_view, 8>, 2> kNames{{
            {"Motion 1 speed", "Motion 1 phase", "Motion 1 swing", "Motion 1 depth", "Motion 1 shape", "Motion 1 mode",
             "Motion 1 length", "Motion 1 feel"},
            {"Motion 2 speed", "Motion 2 phase", "Motion 2 swing", "Motion 2 depth", "Motion 2 shape", "Motion 2 mode",
             "Motion 2 length", "Motion 2 feel"},
        }};
        const auto& key = kKeys[static_cast<std::size_t>(m)];
        const auto& name = kNames[static_cast<std::size_t>(m)];
        const auto group = kGroup[static_cast<std::size_t>(m)];
        at(motionParamOf(m, MotionField::speed)) =
            real(key[0], name[0], hba::dsp::kLaneSpeedMin, hba::dsp::kLaneSpeedMax, 1, Unit::ratio, group,
                 ModScale::octaves, 2.0f, 0.0f);
        at(motionParamOf(m, MotionField::phase)) =
            real(key[1], name[1], 0, 360, 0, Unit::degrees, group, ModScale::wrap, 360.0f);
        at(motionParamOf(m, MotionField::swing)) =
            real(key[2], name[2], hba::dsp::kLaneSwingMin, hba::dsp::kLaneSwingMax, 0.5f, Unit::percent, group,
                 ModScale::linear, 0.25f);
        at(motionParamOf(m, MotionField::depth)) =
            real(key[3], name[3], 0, 1, 1, Unit::percent, group, ModScale::linear, 1.0f);
        at(motionParamOf(m, MotionField::shape)) = choice(key[4], name[4], kMotionShapeChoices, 0, group);
        at(motionParamOf(m, MotionField::mode)) = choice(key[5], name[5], kMotionModeChoices, 0, group);
        at(motionParamOf(m, MotionField::length)) = choice(key[6], name[6], hba::dsp::kLaneLengthLabels, 3, group);
        at(motionParamOf(m, MotionField::feel)) = choice(key[7], name[7], hba::dsp::kLaneFeelLabels, 0, group);
    }

    // What the notes are written from.
    at(P::chordsStyle) = choice("chordsStyle", "Chords style", {}, 0, "Chords");
    at(P::bassStyle) = choice("bassStyle", "Bass style", {}, 0, "Bass");
    at(P::melodyStyle) = choice("melodyStyle", "Melody style", {}, 0, "Melody");
    at(P::arpStyle) = choice("arpStyle", "Arp style", {}, 0, "Arp");
    at(P::chordsDensity) = real("chordsDensity", "Chords density", 0, 1, 0.6f, Unit::percent, "Chords");
    at(P::bassDensity) = real("bassDensity", "Bass density", 0, 1, 0.6f, Unit::percent, "Bass");
    at(P::melodyDensity) = real("melodyDensity", "Melody density", 0, 1, 0.6f, Unit::percent, "Melody");
    at(P::arpDensity) = real("arpDensity", "Arp density", 0, 1, 0.6f, Unit::percent, "Arp");
    at(P::chordsRegister) = choice("chordsRegister", "Chords register", kRegisterChoices, 1, "Chords");
    at(P::bassRegister) = choice("bassRegister", "Bass register", kRegisterChoices, 1, "Bass");
    at(P::melodyRegister) = choice("melodyRegister", "Melody register", kRegisterChoices, 1, "Melody");
    at(P::arpRegister) = choice("arpRegister", "Arp register", kRegisterChoices, 1, "Arp");
    at(P::chordsRate) = choice("chordsRate", "Chords rate", kRateChoices, 1, "Chords");
    at(P::bassRate) = choice("bassRate", "Bass rate", kRateChoices, 1, "Bass");
    at(P::melodyRate) = choice("melodyRate", "Melody rate", kRateChoices, 1, "Melody");
    at(P::arpRate) = choice("arpRate", "Arp rate", kRateChoices, 1, "Arp");
    at(P::humanize) = real("humanize", "Humanize", 0, 1, 0, Unit::percent, "Feel");
    at(P::energy) = real("energy", "Energy", 0, 1, 0.55f, Unit::percent, "Song");
    at(P::mood) = real("mood", "Mood", 0, 1, 0.5f, Unit::percent, "Song");
    at(P::tempo) = real("tempo", "Tempo", 60, 200, 122, Unit::none, "Song");
    at(P::voiceLead) = toggle("voiceLead", "Voice leading", 1, "Song");
    return t;
}();

constexpr const ParamSpec& specOf(ParamId id) noexcept HBA_NONBLOCKING {
    const int i = index(id);
    return kParamSpecs[static_cast<std::size_t>(i < 0 ? 0 : (i >= kParamCount ? kParamCount - 1 : i))];
}

static_assert(specOf(ParamId::chordsVelocity).mod == ModScale::linear);
static_assert(specOf(ParamId::motion2Feel).key == "motion2Feel");
static_assert(specOf(ParamId::voiceLead).key == "voiceLead");
static_assert(partParamOf(3, PartField::rate) == ParamId::arpRate);
static_assert(motionParamOf(1, MotionField::depth) == ParamId::motion2Depth);
static_assert(motionParamOf(1, MotionField::feel) == ParamId::motion2Feel);

} // namespace lg::detail
