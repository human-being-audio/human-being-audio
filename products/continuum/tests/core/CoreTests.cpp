// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The laws the engine plays and the editor draws (cn/dsp_law.h), and the parameter table and preset format.
#include "cn/dsp_law.h"
#include "cn/modulation.h"
#include "cn/params.h"
#include "cn/preset.h"

#include <hba/core/preset_canon.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <set>
#include <string>

using namespace cn;
using Catch::Approx;

TEST_CASE("The table keeps Live's banks: macros first, whole banks of eight, unique keys", "[core]") {
    STATIC_REQUIRE(kAutomatableCount == 48);
    std::set<std::string_view> keys;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        CHECK(keys.insert(s.key).second);
        CHECK(findParam(s.key) == static_cast<ParamId>(i));
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);
        if (s.kind != ParamKind::continuous)
            CHECK(s.choices.size() == static_cast<std::size_t>(s.max - s.min + 1.5f));
    }
    for (int m = 0; m < kMacroCount; ++m)
        CHECK(static_cast<int>(macroParam(m)) == m);
}

TEST_CASE("Values read and type the way they are shown", "[core]") {
    CHECK(formatValue(spec(ParamId::ceiling), -0.04f) != "0.0 dB");
    const auto hz = parseValueText(spec(ParamId::guardHz), "0.12k");
    REQUIRE(hz.has_value());
    CHECK(*hz == Approx(120.0f).margin(0.5f));
    const auto ms = parseValueText(spec(ParamId::glide), "0.5 s");
    REQUIRE(ms.has_value());
    CHECK(*ms == Approx(500.0f).margin(0.5f));
    for (const auto& s : kParams) {
        if (s.kind != ParamKind::continuous)
            continue;
        INFO(s.key);
        const auto back = parseValueText(s, formatValue(s, s.def));
        REQUIRE(back.has_value());
        CHECK(*back == Approx(s.def).margin(std::max(0.011f * (s.max - s.min), 1.0e-3f)));
    }
}

TEST_CASE("The analysis window is about 85 ms at every rate: 4096 at 48 kHz, doubling with the rate", "[core]") {
    CHECK(law::fftSizeFor(44100.0) == 4096);
    CHECK(law::fftSizeFor(48000.0) == 4096);
    CHECK(law::fftSizeFor(88200.0) == 8192);
    CHECK(law::fftSizeFor(96000.0) == 8192);
    CHECK(law::fftSizeFor(176400.0) == 16384);
    CHECK(law::fftSizeFor(192000.0) == 16384);
    CHECK(law::fftSizeFor(22050.0) == 2048);
    for (const double sr : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0})
        CHECK(law::fftSizeFor(sr) / sr == Approx(0.0853).margin(0.008));
}

TEST_CASE("Focus asks a partial to stand from 7 dB to 24 dB above the floor", "[core]") {
    CHECK(law::focusDb(0.0) == Approx(7.0));
    CHECK(law::focusDb(1.0) == Approx(24.0));
    CHECK(law::focusDb(0.5) > law::focusDb(0.4));
}

TEST_CASE("Note sets name the pitch classes they say", "[core]") {
    const auto set = [](std::string_view name, int root) {
        for (std::size_t i = 0; i < choices::notes.size(); ++i)
            if (choices::notes[i] == name)
                return law::noteClasses(static_cast<int>(i), root);
        FAIL("no such note set");
        return std::uint16_t{0};
    };
    const auto bits = [](std::initializer_list<int> pcs) {
        std::uint16_t b = 0;
        for (const int pc : pcs)
            b = static_cast<std::uint16_t>(b | (1u << pc));
        return b;
    };
    CHECK(set("Minor", 9) == bits({9, 0, 4})); // A C E
    CHECK(set("Major", 0) == bits({0, 4, 7})); // C E G
    CHECK(set("Fifths", 2) == bits({2, 9}));   // D A
    CHECK(set("Minor Scale", 9) == bits({9, 11, 0, 2, 4, 5, 7}));
    CHECK(set("Dom7", 7) == bits({7, 11, 2, 5})); // G B D F
    CHECK(set("Chromatic", 3) == 0x0fff);
}

TEST_CASE("A lone partial's shares: all of it, nearest tone first, nothing too small to hear", "[core]") {
    law::Tones tones;
    law::noteTones(law::noteClasses(3, 9), 9, 20000.0, 0.0, tones); // A minor
    for (double m = 40.0; m <= 90.0; m += 0.37) {
        const double hz = 440.0 * std::exp2((m - 69.0) / 12.0);
        const auto shares = law::sharesOf(hz, tones, 1.5);
        INFO("midi " << m);
        REQUIRE(shares.count >= 1);
        double sum = 0.0;
        for (int i = 0; i < shares.count; ++i) {
            sum += static_cast<double>(shares.share[static_cast<std::size_t>(i)].share);
            CHECK(static_cast<double>(shares.share[static_cast<std::size_t>(i)].share) >= law::kMinShare - 1.0e-6);
        }
        CHECK(sum == Approx(1.0).margin(1.0e-5));
    }
    // A partial on a tone is heard there; one between tones heads mostly for the nearer.
    const auto onA = law::sharesOf(440.0, tones, 1.5);
    double toA = 0.0;
    double energy = 0.0;
    for (int i = 0; i < onA.count; ++i) {
        energy += static_cast<double>(onA.share[static_cast<std::size_t>(i)].energy);
        if (std::abs(onA.share[static_cast<std::size_t>(i)].hz - 440.0f) < 0.5f)
            toA += static_cast<double>(onA.share[static_cast<std::size_t>(i)].energy);
    }
    CHECK(energy == Approx(1.0).margin(1.0e-5));
    CHECK(toA > 0.97);
    const double f4 = 440.0 * std::exp2(-4.0 / 12.0);
    const auto onF = law::sharesOf(f4, tones, 1.5);
    int best = 0;
    for (int i = 1; i < onF.count; ++i)
        if (onF.share[static_cast<std::size_t>(i)].share > onF.share[static_cast<std::size_t>(best)].share)
            best = i;
    CHECK(onF.share[static_cast<std::size_t>(best)].hz == Approx(440.0 * std::exp2(-5.0 / 12.0)).epsilon(1.0e-4));
}

TEST_CASE("Morph, Shift and Stretch move a pitch the way the Glide page draws them", "[core]") {
    const double hz = 300.0;
    CHECK(law::playedRatio(hz, 2.0, 0.0, 0.0, 0.0, 130.8) == Approx(1.0));
    CHECK(law::playedRatio(hz, 2.0, 1.0, 0.0, 0.0, 130.8) == Approx(std::exp2(2.0 / 12.0)));
    CHECK(law::playedRatio(hz, 2.0, 0.5, 0.0, 0.0, 130.8) == Approx(std::exp2(1.0 / 12.0)));
    CHECK(law::playedRatio(hz, 0.0, 1.0, 12.0, 0.0, 130.8) == Approx(2.0));
    // Stretch leaves the pivot where it is and spreads the rest around it.
    CHECK(law::playedRatio(130.8, 0.0, 1.0, 0.0, 1.0, 130.8) == Approx(1.0));
    CHECK(law::playedRatio(261.6, 0.0, 1.0, 0.0, 1.0, 130.8) == Approx(std::sqrt(2.0)).epsilon(1.0e-3));
}

TEST_CASE("Echo time is the note value at the tempo, between one window and four seconds", "[core]") {
    CHECK(law::playedEchoSeconds(3, 120.0, 48000.0) == Approx(0.25));             // 1/8 at 120
    CHECK(law::playedEchoSeconds(9, 120.0, 48000.0) == Approx(2.0));              // 1 bar at 120
    CHECK(law::playedEchoSeconds(0, 300.0, 48000.0) == Approx(4097.0 / 48000.0)); // one window and a sample
    CHECK(law::playedEchoSeconds(9, 20.0, 48000.0) == Approx(law::kMaxEchoSeconds));
}

TEST_CASE("Echo Tilt keeps the louder end at unity and slopes across 100 Hz to 10 kHz", "[core]") {
    CHECK(law::echoTiltDb(100.0, -6.0) == Approx(0.0));
    CHECK(law::echoTiltDb(10000.0, -6.0) == Approx(-6.0));
    CHECK(law::echoTiltDb(1000.0, -6.0) == Approx(-3.0));
    CHECK(law::echoTiltDb(100.0, 6.0) == Approx(-6.0));
    CHECK(law::echoTiltDb(10000.0, 6.0) == Approx(0.0));
    CHECK(law::echoTiltDb(20.0, 6.0) == Approx(-6.0));
}

TEST_CASE("A preset survives its own file, and a file without a value takes the default", "[core]") {
    Preset p;
    p.name = "Round Trip";
    p.category = "Test";
    p.params[ParamId::morph] = 0.37f;
    p.params[ParamId::notes] = 9.0f;
    p.params[ParamId::echoTime] = 7.0f;
    p.macroNames[0] = "Drift";
    const auto back = parsePreset(serialisePreset(p));
    REQUIRE(back.has_value());
    CHECK(back->name == "Round Trip");
    CHECK(back->params[ParamId::morph] == Approx(0.37f));
    CHECK(back->params.choice(ParamId::notes) == 9);
    CHECK(back->params.choice(ParamId::echoTime) == 7);
    CHECK(back->macroNames[0] == "Drift");
    const auto sparse = parsePreset(R"({"version": 2, "name": "Sparse", "params": {"morph": 0.5}})");
    REQUIRE(sparse.has_value());
    CHECK(sparse->params[ParamId::reach] == Approx(spec(ParamId::reach).def));
}

TEST_CASE("presets/init.json is what a new instance plays, as the plug-in would save it", "[core]") {
    const std::string text = hba::core::readPresetText(std::filesystem::path(CN_PRESETS_DIR) / "init.json");
    REQUIRE_FALSE(text.empty());
    const auto init = cn::parsePreset(text);
    REQUIRE(init);
    const cn::Preset fresh;
    INFO("Change defaultRoutes()/defaultMacroNames() in core/src/modulation.cpp or the table's defaults to match, "
         "or rewrite presets/init.json from them, then run tools/generate_presets.py");
    CHECK(init->macroNames == fresh.macroNames);
    CHECK(init->routes == fresh.routes);
    CHECK(init->curves == fresh.curves);
    for (int i = 0; i < cn::kParamCount; ++i) {
        const auto id = static_cast<cn::ParamId>(i);
        if (cn::presetCarries(id)) {
            INFO(cn::spec(id).key);
            CHECK(init->params[id] == fresh.params[id]);
        }
    }
    CHECK(cn::serialisePreset(fresh) == text);
}

TEST_CASE("A Harmonics target on its lowest root reaches 20 kHz: a series cut short pulls the top down", "[core]") {
    law::Tones tones;
    const double f0 = law::harmonicsRootHz(0, 0); // C1
    law::harmonicTones(f0, 0.0, 20000.0, tones);
    CHECK(tones.count == static_cast<int>(std::floor(20000.0 / f0)));
    CHECK(tones.tone[static_cast<std::size_t>(tones.count - 1)].hz > 19900.0f);
}

TEST_CASE("The guard splits half a bin under its first bin, and what Shift takes under it is lost", "[core]") {
    constexpr double sr = 48000.0;
    const double binHz = sr / law::fftSizeFor(sr);
    const double split = law::guardSplitHz(110.0, sr);
    CHECK(split == Approx((std::ceil(110.0 / binHz) - 0.5) * binHz));
    CHECK(law::aboveGuard(split + 0.5, 110.0, sr));
    CHECK_FALSE(law::aboveGuard(split - 0.5, 110.0, sr));
    // A partial moved well above the split keeps all of itself; one moved well under it, nothing.
    CHECK(law::guardKeeps(300.0, 150.0, 110.0, sr) == Approx(1.0).margin(1.0e-6));
    CHECK(law::guardKeeps(300.0, 300.0, 110.0, sr) == Approx(1.0).margin(1.0e-6));
    CHECK(law::guardKeeps(200.0, 100.0, 110.0, sr) < 1.0e-3);
    // Across the split, part of its lobe: the more of it under, the less is kept.
    const double part = law::guardKeeps(220.0, 110.0, 110.0, sr);
    CHECK(part > 0.3);
    CHECK(part < 0.9);
    // A partial on the split's first bin: unmoved, its lobe under the split passes where it is, so all of it is
    // heard; moved up, that part stays behind.
    const double first = std::ceil(110.0 / binHz) * binHz;
    CHECK(law::guardKeeps(first, first, 110.0, sr) == Approx(1.0).margin(1.0e-6));
    const double up = law::guardKeeps(first, first * 2.0, 110.0, sr);
    CHECK(up > 0.5);
    CHECK(up < 0.95);
}

TEST_CASE("A voice is the target's tone nearest its interval, found within the snap, never the partial's own",
          "[core]") {
    // The search looks only within kVoiceSnap of the interval; it finds what a scan of every tone finds.
    const auto scan = [](double base, double want, const law::Tones& tones) {
        double best = 0.0, bestMiss = law::kVoiceSnap, bestWeight = 0.0;
        for (int i = 0; i < tones.count; ++i) {
            const auto& t = tones.tone[static_cast<std::size_t>(i)];
            const double d = law::semitonesBetween(base, static_cast<double>(t.hz));
            if (std::abs(d) < law::kVoiceApart)
                continue;
            const double miss = std::abs(d - want);
            const auto w = static_cast<double>(t.weight);
            if (miss < bestMiss - 1.0e-9 || (std::abs(miss - bestMiss) <= 1.0e-9 && w > bestWeight)) {
                best = static_cast<double>(t.hz);
                bestMiss = miss;
                bestWeight = w;
            }
        }
        return best;
    };
    law::Tones series, scale;
    law::harmonicTones(law::harmonicsRootHz(0, 0), 0.4, 20000.0, series);
    law::noteTones(0b101010110101, 0, 20000.0, 0.0, scale); // C major
    int compared = 0;
    for (const auto* tones : {&series, &scale})
        for (double base = 60.0; base < 12000.0; base *= 1.0371)
            for (const auto& voicing : law::kVoicings)
                for (int v = 0; v < voicing.count; ++v)
                    for (const double octaves : {-1.0, 0.0, 1.0}) {
                        const double want = voicing.semitones[static_cast<std::size_t>(v)] + 12.0 * octaves;
                        if (std::abs(want) < law::kVoiceApart)
                            continue;
                        INFO("base " << base << " Hz, want " << want << " st");
                        CHECK(law::voiceHz(base, want, *tones) == scan(base, want, *tones));
                        ++compared;
                    }
    CHECK(compared > 1000);
    // Register can ask an octave voicing for the partial's own pitch: there is no voice there, not a neighbour.
    for (const double base : {261.63, 440.0, 1046.5})
        CHECK(law::voiceHz(base, 0.0, scale) == 0.0);
}

TEST_CASE("Custom Notes reads and is typed as the intervals of its notes from the root", "[core]") {
    const auto& s = spec(ParamId::customNotes);
    CHECK(formatValue(s, 145.0f) == "1 3 5");
    CHECK(formatValue(s, 137.0f) == "1 b3 5");
    CHECK(parseValueText(s, "1 b3 5 b7") == std::optional<float>(1161.0f));
    CHECK(parseValueText(s, "b3, 5") == std::optional<float>(137.0f)); // the root is always there
    CHECK(parseValueText(s, "1 9") == std::nullopt);
    for (int set = 1; set < 4096; set += 2)
        CHECK(parseValueText(s, formatValue(s, static_cast<float>(set))) ==
              std::optional<float>(static_cast<float>(set)));
}
