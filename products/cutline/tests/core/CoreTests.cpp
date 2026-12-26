// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/modulation.h"
#include "cl/params.h"
#include "cl/pattern.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <set>
#include <string>
#include <string_view>

using namespace cl;
using Catch::Approx;

TEST_CASE("The parameter contract has unique keys that round-trip", "[core]") {
    REQUIRE(kParams.size() == static_cast<std::size_t>(kParamCount));

    std::set<std::string> keys;
    for (int i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        const auto& s = spec(id);
        REQUIRE(!s.key.empty());
        REQUIRE(keys.insert(std::string(s.key)).second);
        REQUIRE(findParam(s.key) == id);
        const float norm = toNormalised(s, s.def);
        CHECK(norm >= 0.0f);
        CHECK(norm <= 1.0f);
        CHECK(fromNormalised(s, norm) == Approx(s.def).margin(1e-3f));
        CHECK(!formatValue(s, s.def).empty());
    }
}

TEST_CASE("Eight macros lead the featured banks, followed by the groove", "[core]") {
    for (int k = 0; k < kMacroCount; ++k) {
        CHECK(kParams[static_cast<std::size_t>(k)].key == "macro" + std::to_string(k + 1));
        CHECK(kParams[static_cast<std::size_t>(k)].featured);
        CHECK_FALSE(isDestination(macroParam(k)));
    }
    const std::array<std::string_view, 8> bank2{"density", "swing",   "dynamics",  "velocity",
                                                "gateLen", "shiftMs", "fillEvery", "fillNow"};
    for (std::size_t i = 0; i < bank2.size(); ++i)
        CHECK(kParams[8 + i].key == bank2[i]);
    CHECK(featuredCount() <= 64);

    const Params p;
    CHECK(p[ParamId::density] == Approx(0.5f));
    CHECK(p[ParamId::swing] == Approx(0.0f));
    CHECK(p[ParamId::dynamics] == Approx(0.5f));
    CHECK(p[ParamId::velocity] == Approx(1.0f));
    CHECK(p.choice(ParamId::fillEvery) == 0);
    CHECK(formatValue(spec(ParamId::fillEvery), 2.0f) == "4 bars");
    CHECK_FALSE(p.on(ParamId::fillNow));
    CHECK(p.choice(ParamId::scene) == 0);
    CHECK(p.choice(ParamId::seqRate) == static_cast<int>(SeqRate::normal));
    CHECK(p[ParamId::padX] == Approx(0.5f));
    CHECK(p[ParamId::padY] == Approx(0.5f));
    for (int k = 0; k < kMacroCount; ++k)
        CHECK(p[macroParam(k)] == 0.0f);
}

TEST_CASE("Values read as the host and the editor show them, and back", "[core]") {
    CHECK(formatValue(ParamId::density, 0.62f) == "62%");
    CHECK(formatValue(ParamId::velocity, 1.15f) == "115%");
    CHECK(formatValue(ParamId::shiftMs, -4.0f) == "-4.00 ms");
    CHECK(formatValue(ParamId::motion1Speed, 1.5f) == "\u00d71.5");
    CHECK(formatValue(ParamId::motion1Length, 9.0f) == "1/16");
    CHECK(parseValue(ParamId::density, "40%") == Approx(0.4f));
    CHECK(parseValue(ParamId::shiftMs, "3 ms") == Approx(3.0f));
    CHECK(parseValue(ParamId::motion2Speed, "/2") == Approx(0.5f));
    CHECK(parseValue(ParamId::fillEvery, "8 bars") == Approx(3.0f));
    CHECK(parseValue(ParamId::fillNow, "on") == Approx(1.0f));
    CHECK_FALSE(parseValue(ParamId::density, "lots").has_value());
    // Every continuous value's text reads back to a value that shows the same text.
    for (int i = 0; i < kParamCount; ++i) {
        const auto& s = spec(static_cast<ParamId>(i));
        if (s.kind != ParamKind::continuous)
            continue;
        for (const float t : {0.0f, 0.13f, 0.5f, 0.87f, 1.0f}) {
            const float v = fromNormalised(s, t);
            const std::string text = formatValue(s, v);
            const auto back = parseValue(s, text);
            INFO(s.key << " " << v << " " << text);
            REQUIRE(back.has_value());
            CHECK(formatValue(s, *back) == text);
        }
    }
}

TEST_CASE("Every continuous parameter but the pad and the audition level is a destination", "[core][mod]") {
    for (int i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        const auto& s = spec(id);
        const bool expected = s.kind == ParamKind::continuous && s.group != ParamGroup::macros && id != ParamId::padX &&
                              id != ParamId::padY && id != ParamId::auditionGain;
        INFO(s.key);
        CHECK(isDestination(id) == expected);
    }
    // A full-depth route reaches across the whole Density, Swing and Dynamics range.
    CHECK(modDestInfo(destOf(ParamId::density)).reach == 1.0);
    CHECK(modDestInfo(destOf(ParamId::swing)).reach == 1.0);
}

TEST_CASE("Routes move what they reach and leave everything else exactly as set", "[core][mod]") {
    Params base;
    base[ParamId::density] = 0.3f;
    ModRoutes routes{};
    routes[0] = {macroSource(0), destOf(ParamId::density), 0.5f, {}};
    routes[1] = {macroSource(1), destOf(ParamId::swing), -1.0f, {}};
    ModSourceValues sources{};
    sources[static_cast<std::size_t>(macroSource(0))] = 1.0;
    sources[static_cast<std::size_t>(macroSource(1))] = 0.25;
    Params out;
    RouteSends sends{};
    applyRoutes(base, routes, sources, out, &sends);
    CHECK(out[ParamId::density] == Approx(0.8f));
    CHECK(out[ParamId::swing] == 0.0f); // clamped at its floor
    CHECK(sends[0] == Approx(0.5f));
    CHECK(sends[1] == Approx(-0.25f));
    for (int i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id != ParamId::density && id != ParamId::swing)
            CHECK(out[id] == base[id]);
    }
    // No route, no move, bit for bit.
    applyRoutes(base, ModRoutes{}, sources, out);
    CHECK(out.values == base.values);
}

TEST_CASE("A Motion modulator plays the shared lane timing and sends its shape times its depth", "[core][mod]") {
    Params p;
    p[motionParam(0, MotionField::length)] = 5.0f; // 1 bar
    p[motionParam(0, MotionField::shape)] = 2.0f;  // Ramp up
    p[motionParam(0, MotionField::depth)] = 0.5f;
    const MotionCurves curves = defaultMotionCurves();
    const auto time = motionTime(p, 0);
    CHECK(time.quarters == Approx(4.0));
    CHECK(motionPhase(time, 1.0) == Approx(0.25));
    CHECK(motionPhase(time, 5.0) == Approx(0.25)); // the host's bars
    const double atQuarter = motionShapeValue(p, curves, 0, 0.25);
    CHECK(motionSend(p, curves, 0, 1.0) == Approx(atQuarter * 0.5));
    p[motionParam(0, MotionField::speed)] = 2.0f;
    CHECK(motionTime(p, 0).quarters == Approx(2.0));
    p[motionParam(0, MotionField::feel)] = 2.0f; // triplet
    CHECK(motionTime(p, 0).quarters == Approx(4.0 / 3.0));
}

TEST_CASE("Nothing sends MIDI the user did not ask for by default", "[core]") {
    const Params p;
    CHECK_FALSE(p.on(ParamId::padMidi));
    CHECK(p.choice(ParamId::padCcMode) == static_cast<int>(PadCcMode::off));
    CHECK(motionSendOf(p, 0) == MotionSend::off);
    CHECK(motionSendOf(p, 1) == MotionSend::off);
    CHECK(p.choice(ParamId::sceneQuantize) == static_cast<int>(Quantize::oneBar));
    CHECK(p.choice(ParamId::padProgram) == static_cast<int>(PadProgram::repeat));
}

TEST_CASE("The Cutline 2 generator parameters are gone", "[core]") {
    for (const char* key : {"style", "gravity", "ghosts", "chop", "ratchet", "complexity", "fills", "phraseBars",
                            "attractor", "fillType", "variation"})
        CHECK_FALSE(findParam(key).has_value());
    CHECK(kPerfPadCount == 6);
    CHECK(spec(ParamId::padProgram).choices.size() == 6);
    CHECK(spec(ParamId::padProgram).choices[0] == "Repeat");
    CHECK(spec(ParamId::padProgram).choices[5] == "Fill");
    CHECK(kPerfPadHints[5] == "F4");
    // The key hints name Pad MIDI's notes 60..65 the way every other note label does (C4 = 60).
    for (int i = 0; i < kPerfPadCount; ++i)
        CHECK(kPerfPadHints[static_cast<std::size_t>(i)] == midiNoteLabel(60 + i));
}

TEST_CASE("Kit note maps resolve built-in notes and per-lane overrides", "[core]") {
    CHECK(effectiveLaneMidiNote(NoteMap::liveRack, 0, 0) == 36);
    CHECK(effectiveLaneMidiNote(NoteMap::liveRack, 1, 0) == 38);
    CHECK(effectiveLaneMidiNote(NoteMap::liveRack, 4, 0) == 42);
    CHECK(effectiveLaneMidiNote(NoteMap::strikeBody, 1, 0) == 36);
    CHECK(effectiveLaneMidiNote(NoteMap::strikeBody, 6, 0) == 39);
    CHECK(effectiveLaneMidiNote(NoteMap::chromatic, 7, 0) == 43);
    CHECK(effectiveLaneMidiNote(NoteMap::addictiveDrums, 5, 0) == 55);
    CHECK(effectiveLaneMidiNote(NoteMap::bfd3, 0, 0) == 24);
    CHECK(effectiveLaneMidiNote(NoteMap::xlnXo, 7, 0) == 43);
    CHECK(effectiveLaneMidiNote(NoteMap::addictiveDrums, 0, 51) == 51);
    CHECK(effectiveLaneMidiNote(NoteMap::liveRack, 0, 200) == 36); // out of range: fall back to the map

    for (int m = 0; m < kNoteMapCount; ++m) {
        for (int l = 0; l < kDrumLaneCount; ++l) {
            const int note = effectiveLaneMidiNote(static_cast<NoteMap>(m), l, 0);
            CHECK(note >= 12);
            CHECK(note <= 120);
            CHECK(!kitLaneName(static_cast<NoteMap>(m), l).empty());
        }
    }
    CHECK(midiNoteLabel(60) == "C4");
}

TEST_CASE("Each lane has a stereo output routing parameter defaulting to Main", "[core][multiout]") {
    REQUIRE(kit::kOutputCount == 1 + kit::kVoiceCount);
    CHECK(kit::kOutputNames[0] == "Main");
    const Params defaults;
    for (int lane = 0; lane < kit::kVoiceCount; ++lane) {
        const ParamId id = voiceOutputParam(lane);
        const auto& s = spec(id);
        const std::string expectedKey = "voice" + std::to_string(lane + 1) + "Output";
        INFO(expectedKey);
        CHECK(s.key == expectedKey);
        CHECK(findParam(expectedKey) == id);
        CHECK(s.kind == ParamKind::choice);
        CHECK(s.choices.size() == static_cast<std::size_t>(kit::kOutputCount));
        CHECK(s.choices[0] == "Main");
        CHECK(s.choices[static_cast<std::size_t>(lane + 1)] == choices::keysLane[static_cast<std::size_t>(lane)]);
        CHECK(s.def == 0.0f);
        CHECK(defaults.choice(id) == 0);
        CHECK_FALSE(s.featured);
        CHECK(s.automatable);
        CHECK_FALSE(isDestination(id));
        CHECK(s.group == voiceGroup(lane));
        CHECK(formatValue(s, static_cast<float>(lane + 1)) == choices::keysLane[static_cast<std::size_t>(lane)]);
        CHECK(parseValue(s, choices::keysLane[static_cast<std::size_t>(lane)]) == Approx(static_cast<float>(lane + 1)));
    }
    CHECK(featuredCount() <= 64);
}
