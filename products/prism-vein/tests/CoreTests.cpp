// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/chords.h"
#include "pv/modulation.h"
#include "pv/modulators.h"
#include "pv/params.h"
#include "pv/preset.h"
#include "pv/renamed.h"
#include "pv/resonator.h"

#include <hba/core/test/renamed.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <numbers>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using Catch::Approx;
using namespace pv;

namespace {
std::string readFile(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
} // namespace

TEST_CASE("The parameter table puts the macros first and at most 64 featured, in whole banks", "[core]") {
    int featured = 0;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto& s = kParamSpecs[i];
        CHECK(static_cast<std::size_t>(s.id) == i);
        if (s.featured) {
            CHECK(i < static_cast<std::size_t>(kFeaturedCount));
            ++featured;
        }
    }
    CHECK(featured == kFeaturedCount);
    CHECK(featured > 0);
    CHECK(pv::kAutomatableCount == 109);
    CHECK(featured % 8 == 0);
    for (int k = 0; k < kMacroCount; ++k) {
        CHECK(static_cast<int>(macroParam(k)) == k);
        CHECK(spec(macroParam(k)).featured);
        CHECK_FALSE(modDestFor(macroParam(k)).has_value());
    }
}

TEST_CASE("Every value reads back from the text it shows, through every unit and special form", "[core]") {
    for (const auto& s : kParamSpecs) {
        const std::array<float, 5> shares{0.0f, 0.13f, 0.5f, 0.77f, 1.0f};
        for (float share : shares) {
            float v = fromNormalised(s, share);
            if (s.kind != ParamKind::continuous)
                v = std::round(v);
            const std::string text = formatValue(s, v);
            const auto back = parseValueText(s, text);
            INFO(s.key << " " << v << " \"" << text << "\"");
            REQUIRE(back.has_value());
            // What is read back shows the same text again.
            CHECK(formatValue(s, *back) == text);
        }
    }
    CHECK(*parseValueText(spec(ParamId::vowel), "I") == Approx(2.0f));
    CHECK(*parseValueText(spec(ParamId::vowel), "e-i 25%") == Approx(1.25f));
    CHECK(formatValue(spec(ParamId::vowel), 1.25f) == "E-I 25%");
    CHECK(formatValue(spec(ParamId::tilt), -3.0f) == "-3.0 dB/oct");
    CHECK(*parseValueText(spec(ParamId::tilt), "-4.5 dB/oct") == Approx(-4.5f));
    CHECK(*parseValueText(spec(ParamId::tilt), "2") == Approx(2.0f));
    CHECK(*parseValueText(spec(ParamId::decay), "2.4 s") == Approx(2400.0f));
    CHECK(*parseValueText(spec(ParamId::subLockHz), "120") == Approx(120.0f));
    CHECK(*parseValueText(spec(ParamId::color), "85") == Approx(0.85f));
    CHECK(formatValue(spec(ParamId::mod1Speed), 2.0f) == std::string(hba::dsp::laneSpeedLabel(2.0)));
}

TEST_CASE("Chords are named, voiced from the root and stepped through by the progression", "[core]") {
    const Chords chords = defaultChords();
    CHECK(chordName(chords[0]) == "F m9");
    CHECK(chordName(chords[1]) == "Db maj7");
    CHECK(chordName(chords[2]) == "Ab");
    CHECK(chordName(chords[3]) == "Eb sus2");
    CHECK(chordName(makeChord(5, {1, 3, 7})) == "F m b9");
    CHECK(chordName(makeChord(0, {1, 6})) == "C (Db F#)");

    std::array<int, kMaxVoices> notes{};
    REQUIRE(chordNotes(chords[0], 0, notes) == 5);
    // F m9: F3 G3 Ab3 C4 Eb4, the root between A2 and G#3.
    CHECK(notes[0] == 53);
    CHECK(notes[1] == 55);
    CHECK(notes[4] == 63);
    REQUIRE(chordNotes(chords[0], -1, notes) == 5);
    CHECK(notes[0] == 41);

    // Hold plays the chord parameter's slot; a progression steps a chord per length, from it, skipping empties.
    CHECK(progressionAt(chords, 0, 2, 37.0).slot == 2);
    const auto bar = static_cast<int>(Progression::oneBar);
    CHECK(progressionAt(chords, bar, 0, 0.0).slot == 0);
    CHECK(progressionAt(chords, bar, 0, 3.99).slot == 0);
    CHECK(progressionAt(chords, bar, 0, 4.0).slot == 1);
    CHECK(progressionAt(chords, bar, 0, 4.0).next == 2);
    CHECK(progressionAt(chords, bar, 0, 15.9).slot == 3);
    CHECK(progressionAt(chords, bar, 0, 16.0).slot == 0);
    CHECK(progressionAt(chords, bar, 0, 6.0).phase == Approx(0.5));
    Chords three = chords;
    three[1] = Chord{0, 0};
    CHECK(progressionAt(three, bar, 0, 4.0).slot == 2);
    CHECK(progressionAt(three, bar, 0, 12.0).slot == 0);
    CHECK(progressionAt(chords, bar, 2, 0.0).slot == 2);

    // The chords' text round-trips, root first.
    const auto text = serialiseChordsJson(chords);
    const auto back = parseChordsJson(text);
    REQUIRE(back.has_value());
    CHECK(*back == chords);
    CHECK_FALSE(parseChordsJson("[[\"H\"]]").has_value());
}

TEST_CASE("Voices are tuned exactly: equal, just and the detune split", "[core]") {
    std::array<int, kMaxVoices> notes{57, 61, 64}; // A3 C#4 E4
    const Voices equal = chordVoices(notes, 3, 0.0, Tuning::equal, 0.0, 48000.0);
    CHECK(equal.voice[0].hz == Approx(220.0).epsilon(1.0e-12));
    CHECK(equal.voice[1].hz == Approx(220.0 * std::exp2(4.0 / 12.0)).epsilon(1.0e-12));
    const Voices just = chordVoices(notes, 3, 0.0, Tuning::just, 0.0, 48000.0);
    CHECK(just.voice[1].hz == Approx(220.0 * 5.0 / 4.0).epsilon(1.0e-12));
    CHECK(just.voice[2].hz == Approx(220.0 * 3.0 / 2.0).epsilon(1.0e-12));
    const Voices detuned = chordVoices(notes, 3, 0.0, Tuning::equal, 20.0, 48000.0);
    CHECK(detuned.voice[0].hz == Approx(220.0).epsilon(1.0e-12)); // the root stays
    CHECK(1200.0 * std::log2(detuned.voice[1].hz / equal.voice[1].hz) == Approx(10.0).margin(1.0e-9));
    CHECK(1200.0 * std::log2(detuned.voice[2].hz / equal.voice[2].hz) == Approx(-10.0).margin(1.0e-9));
    const Voices shifted = chordVoices(notes, 3, 12.0, Tuning::equal, 0.0, 48000.0);
    CHECK(shifted.voice[0].hz == Approx(440.0).epsilon(1.0e-12));
}

TEST_CASE("The Lattice's partial series, decay and damping are the formulas they claim", "[core]") {
    CHECK(partialRatio(Series::harmonic, 5, 0.0) == Approx(5.0));
    CHECK(partialRatio(Series::odd, 3, 0.0) == Approx(5.0));
    CHECK(partialRatio(Series::bar, 2, 0.0) == Approx(2.7565));
    CHECK(partialRatio(Series::bar, 6, 0.0) == Approx((13.0 / 3.0) * (13.0 / 3.0)));
    CHECK(partialRatio(Series::harmonic, 4, 1.0) == Approx(8.0));  // 4^1.5
    CHECK(partialRatio(Series::harmonic, 4, -1.0) == Approx(2.0)); // 4^0.5
    CHECK(partialGain(2.0, -6.0) == Approx(std::pow(10.0, -6.0 / 20.0)));
    CHECK(partialFade(3, 2.25) == Approx(0.25));
    CHECK(partialFade(2, 2.25) == Approx(1.0));
    CHECK(modeT60Seconds(150.0, 1200.0, 0.8) == Approx(1.2));       // below the reference: Decay itself
    CHECK(modeT60Seconds(800.0, 1200.0, 0.5) == Approx(1.2 * 0.5)); // two octaves up at 2^-0.5 each
    // A spectral bin rings and is tamed as a Lattice mode at its frequency is.
    for (double hz : {1.0, 46.875, 119.0, 200.0, 1640.0, 21000.0, 95953.125}) {
        INFO("bin at " << hz << " Hz");
        for (double damp : {0.0, 0.4, 1.0})
            CHECK(binT60Seconds(dampOctaves(hz), 2400.0, damp) ==
                  Approx(modeT60Seconds(hz, 2400.0, damp)).epsilon(1.0e-13));
        for (double focus : {100.0, 900.0, 12000.0})
            CHECK(binTameFocusWeight(tameOctaves(hz) - tameFocusOctaves(focus)) ==
                  Approx(tameFocusWeight(hz, focus)).epsilon(1.0e-13));
    }
    // The SVF damping for a T60 puts its poles at radius 10^(-3 / (fs T60)).
    for (double hz : {60.0, 440.0, 6000.0, 19000.0})
        for (double t60 : {0.03, 0.5, 4.0}) {
            const double fs = 48000.0;
            const double g = std::tan(std::numbers::pi * hz / fs);
            const double k = svfKForT60(hz, t60, fs);
            const double r = std::sqrt((1.0 + g * g - g * k) / (1.0 + g * g + g * k));
            if (k < 2.0 && k > 1.0e-7)
                CHECK(std::pow(r, fs * t60) == Approx(1.0e-3).epsilon(1.0e-6));
        }
}

TEST_CASE("The modulation matrix's sources and destinations are the table's", "[core]") {
    CHECK(kModSourceCount == 21);
    CHECK(modSourceInfo(ModSource::mod1).bipolar);
    CHECK_FALSE(modSourceInfo(ModSource::input).bipolar);
    CHECK(findModSource("Sidechain") == ModSource::sidechain);
    // Every continuous parameter but the macros and the band count is a destination.
    for (const auto& s : kParamSpecs) {
        const bool expected = s.kind == ParamKind::continuous && s.section != Section::macro && s.id != ParamId::bands;
        INFO(s.key);
        CHECK(modDestFor(s.id).has_value() == expected);
    }
    // An empty map sends exactly the source times the amount (bit-identical to a route without one).
    ModSourceValues src{};
    for (int i = 0; i < kModSourceCount; ++i)
        src[static_cast<std::size_t>(i)] = 0.1 * static_cast<double>(i % 7) - 0.3;
    for (int i = 1; i < kModSourceCount; ++i) {
        const auto route = makeRoute(static_cast<ModSource>(i), ParamId::color, 0.37f);
        const double expected = src[static_cast<std::size_t>(i)] * 0.37f;
        CHECK(routeSend(route, src) == expected);
    }
}

TEST_CASE("Presets round-trip their parameters, chords, routes, names and drawn curves", "[core]") {
    PresetData p;
    p.name = "Glass Test";
    p.category = "Keys";
    p.params[ParamId::decay] = 2400.0f;
    p.params[ParamId::engine] = 2.0f;
    p.params[ParamId::vowel] = 1.25f;
    p.params[modParam(1, ModField::shape)] = static_cast<float>(ModShape::custom);
    p.chords[2] = makeChord(9, {3, 7, 10});
    p.routes[5] = makeRoute(ModSource::macro3, ParamId::spin, -0.5f, unipolarMap());
    p.macroNames[2] = "Swirl";
    p.curves[1] = hba::dsp::curves::make({{0.0f, -1.0f}, {0.5f, 1.0f}});
    const auto json = serialisePresetJson(p);
    std::string error;
    const auto back = parsePresetJson(json, &error);
    INFO(error);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (presetCarries(static_cast<ParamId>(i)))
            CHECK(back->params.values[i] == Approx(p.params.values[i]));
    CHECK(back->chords == p.chords);
    CHECK(back->routes == p.routes);
    CHECK(back->macroNames == p.macroNames);
    CHECK(back->curves[1] == p.curves[1]);
    // A Prism Vein 1.0 preset (no version) or an unknown key is refused, not half-read.
    CHECK_FALSE(parsePresetJson("{\"name\": \"Old\", \"color\": 0.5}").has_value());
    CHECK_FALSE(parsePresetJson("{\"version\": 2, \"params\": {\"nope\": 1}}").has_value());
}

TEST_CASE("Every factory preset parses, names eight macros and leaves matrix slots free", "[core][presets]") {
    int count = 0;
    std::set<std::string> names;
    std::set<std::string> gestures;
    std::set<std::set<ModDest>> firstMoves;
    for (const auto& entry : std::filesystem::directory_iterator(PV_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        ++count;
        std::string error;
        const auto p = parsePresetJson(readFile(entry.path()), &error);
        INFO(entry.path().filename().string() << ": " << error);
        REQUIRE(p.has_value());
        const auto shaper = hba::core::Json::parse(readFile(entry.path()))["params"]["gritType"].get<std::string>();
        for (const auto& renamed : pv::kRenamedLabels)
            CHECK(shaper != renamed.was);
        CHECK(names.insert(p->name).second);
        CHECK(gestures.insert(p->macroNames.front()).second);
        std::set<ModDest> targets;
        bool shaped = false;
        for (const auto& r : p->routes) {
            if (r.active() && r.source == macroSource(0)) {
                targets.insert(r.dest);
                shaped = shaped || !r.map.empty();
            }
        }
        CHECK(shaped);
        CHECK(firstMoves.insert(targets).second);
        int used = 0;
        for (const auto& r : p->routes)
            used += r.active() ? 1 : 0;
        CHECK(kModSlotCount - used >= 4);
        for (int k = 0; k < kMacroCount; ++k) {
            CHECK_FALSE(p->macroNames[static_cast<std::size_t>(k)].empty());
            CHECK(p->params[macroParam(k)] == 0.0f); // every macro rests at 0: the preset sounds as designed
            bool routed = false;
            for (const auto& r : p->routes)
                routed = routed || (r.active() && r.source == macroSource(k));
            CHECK(routed);
        }
    }
    CHECK(count == 100);
}

TEST_CASE("A preset that names a renamed choice by its old label loads as by its new one", "[core][preset]") {
    for (const auto& renamed : pv::kRenamedLabels) {
        INFO(renamed.was);
        int choices = 0;
        for (std::size_t i = 0; i < pv::kParamSpecs.size(); ++i) {
            const auto& s = pv::kParamSpecs[i];
            const auto at = std::find(s.choices.begin(), s.choices.end(), renamed.is);
            if (at == s.choices.end())
                continue;
            INFO(s.key);
            pv::PresetData preset;
            preset.name = "Renamed";
            preset.params.values[i] = static_cast<float>(at - s.choices.begin());
            const auto json = pv::serialisePresetJson(preset);
            auto old = hba::core::Json::parse(json);
            REQUIRE(hba::core::test::restoreOldLabel(old, s.key, renamed) == 1);
            const auto now = pv::parsePresetJson(json);
            const auto then = pv::parsePresetJson(old.dump());
            REQUIRE(now.has_value());
            REQUIRE(then.has_value());
            CHECK(now->params.values[i] == preset.params.values[i]);
            CHECK(then->params.values == now->params.values);
            ++choices;
        }
        CHECK(choices > 0);
    }
}
