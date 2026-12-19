// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The pictures held to the sound: what dp/circuit.h says the circuit plays (which is what the editor draws)
// against what Engine::process plays, measured. Each model alone is held to its closed form by the shared
// filters' own tests (modules/dsp/tests/FilterTests.cpp, which run in this binary too).
#include "Rig.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <vector>

using namespace rig;

namespace {
// Log-spaced from 30 Hz to 0.35 of the rate: above it the half-band filters' transition lets a little of the
// circuit's image through, which is the oversampler's doing and not the circuit's.
std::vector<double> frequencies(double rate, int count) {
    std::vector<double> out;
    const double top = 0.35 * rate;
    for (int i = 0; i < count; ++i)
        out.push_back(30.0 * std::pow(top / 30.0, static_cast<double>(i) / static_cast<double>(count - 1)));
    return out;
}

struct Worst {
    double db = 0.0, deg = 0.0;
    void take(Complex measured, Complex want) {
        if (std::abs(want) < 1.0e-3) // below -60 dB a ratio is noise: the absolute error holds it
            return;
        db = std::max(db, std::abs(dbOf(measured) - dbOf(want)));
        deg = std::max(deg, std::abs(std::arg(measured / want)) * 180.0 / hba::dsp::kPi);
    }
};

// Within 0.05 dB and a third of a degree where there is level, and to -90 dB where there is none.
bool agrees(Complex measured, Complex want) { return std::abs(measured - want) <= 0.00577 * std::abs(want) + 3.0e-5; }
} // namespace

TEST_CASE("Truth: the circuit drawn is the circuit played, in every routing, 0.05 dB", "[truth]") {
    struct Side {
        FilterModel model;
        float cutoff, res, shape, drive, spread, level;
        bool on = true;
    };
    struct Case {
        dp::Routing routing;
        Side first, second;
        float balance, mix, inGain, outGain;
        double rate;
        int quality;
    };
    using M = FilterModel;
    using R = dp::Routing;
    const std::vector<Case> cases{
        // Serial: a band from a low-pass and a high-pass; leaning; one off; the dry beside it.
        {R::serial, {M::lp24, 2400, 0.45f, 0.5f, 0, 0, 0}, {M::hp12, 180, 0.3f, 0.5f, 0, 0, 0}, 0, 1, 0, 0, 48000, 1},
        {R::serial,
         {M::ladder24, 900, 0.5f, 0.5f, 0.3f, 0.5f, -3},
         {M::peak, 3000, 0.6f, 0.5f, 0, -0.4f, 2},
         -0.4f,
         1,
         3,
         -2,
         48000,
         1},
        {R::serial,
         {M::morph, 700, 0.5f, 0.2f, 0, 0, 0},
         {M::variLp, 5000, 0.3f, 0.8f, 0.5f, 0, 0},
         0.6f,
         0.5f,
         0,
         0,
         44100,
         0},
        {R::serial,
         {M::bp12, 1000, 0.4f, 0.5f, 0, 0, 0, false},
         {M::notch, 2000, 0.5f, 0.5f, 0, 1.0f, 0},
         0,
         1,
         0,
         0,
         96000,
         0},
        {R::serial,
         {M::combPos, 220, 0.3f, 0.5f, 0, 0, 0},
         {M::lp12, 6000, 0.2f, 0.5f, 0, 0, 0},
         0,
         0.75f,
         0,
         0,
         48000,
         2},
        // Parallel: two bands, a low-pass beside a high-pass (a notch between them), an open branch.
        {R::parallel, {M::bp24, 400, 0.6f, 0.5f, 0, 0, 0}, {M::bp12, 2600, 0.6f, 0.5f, 0, 0, -4}, 0, 1, 0, 0, 48000, 1},
        {R::parallel,
         {M::lp12, 500, 0.2f, 0.5f, 0, 0.6f, 0},
         {M::hp24, 3000, 0.2f, 0.5f, 0.2f, -0.6f, 0},
         0.3f,
         1,
         0,
         0,
         44100,
         1},
        {R::parallel,
         {M::ms20, 1500, 0.5f, 0.5f, 0, 0, 0},
         {M::allpass, 800, 0.4f, 0.5f, 0, 0, 0},
         -0.7f,
         0.6f,
         -3,
         3,
         48000,
         0},
        {R::parallel,
         {M::vowel, 1200, 0.5f, 0.5f, 0, 0, 0},
         {M::stagger5, 600, 0.3f, 0.5f, 0, 0, 0, false},
         0,
         1,
         0,
         0,
         48000,
         1},
        // One to a channel: the two sides unlike, Balance turning one down, Spread ignored.
        {R::leftRight,
         {M::lp24, 800, 0.5f, 0.5f, 0, 1.0f, 0},
         {M::hp12, 1200, 0.5f, 0.5f, 0, 1.0f, 0},
         0.5f,
         1,
         0,
         0,
         48000,
         1},
        {R::leftRight,
         {M::ladder12, 3000, 0.4f, 0.5f, 0.4f, 0, 0},
         {M::combNeg, 330, 0.25f, 0.5f, 0, 0, 0},
         0,
         0.5f,
         0,
         0,
         96000,
         1},
        {R::midSide,
         {M::lp12, 5000, 0.3f, 0.5f, 0, 0, 0},
         {M::hp24, 250, 0.4f, 0.5f, 0, 0.7f, 3},
         -0.5f,
         1,
         0,
         0,
         48000,
         1},
        {R::midSide,
         {M::variBp, 1000, 0.3f, 0.6f, 0, 0, 0},
         {M::variHp, 400, 0.2f, 0.4f, 0, 0, 0, false},
         0.25f,
         0.8f,
         0,
         0,
         44100,
         2},
    };

    Worst worst;
    int points = 0;
    for (std::size_t c = 0; c < cases.size(); ++c) {
        const Case& k = cases[c];
        auto p = still();
        setRouting(p, k.routing);
        const std::array<const Side*, 2> sides{&k.first, &k.second};
        for (int f = 0; f < 2; ++f) {
            const Side& s = *sides[static_cast<std::size_t>(f)];
            setFilter(p, f, s.model, s.cutoff, s.res, s.shape);
            p[dp::filterParam(f, dp::FilterField::drive)] = s.drive;
            p[dp::filterParam(f, dp::FilterField::spread)] = s.spread;
            p[dp::filterParam(f, dp::FilterField::level)] = s.level;
            p[dp::filterParam(f, dp::FilterField::on)] = s.on ? 1.0f : 0.0f;
        }
        p[dp::ParamId::balance] = k.balance;
        p[dp::ParamId::mix] = k.mix;
        p[dp::ParamId::inputGain] = k.inGain;
        p[dp::ParamId::outputGain] = k.outGain;
        p[dp::ParamId::quality] = static_cast<float>(k.quality);
        const int factor = dp::kQualityFactors[static_cast<std::size_t>(k.quality)];
        const dp::CircuitResponse drawn(dp::Circuit::of(p), k.rate * factor);
        for (int channel = 0; channel < 2; ++channel) {
            REQUIRE(drawn.drawable(channel));
            const Measured measured(p, {}, k.rate, factor, channel);
            for (const double hz : frequencies(k.rate, 12)) {
                const Complex got = measured.at(hz), want = drawn.total(channel, hz);
                CAPTURE(c, channel, hz, dbOf(got), dbOf(want), k.rate, factor);
                CHECK(agrees(got, want));
                worst.take(got, want);
                ++points;
            }
        }
    }
    WARN("the circuit: worst " << worst.db << " dB, " << worst.deg << " degrees over " << cases.size() << " settings, "
                               << points << " points");
    CHECK(worst.db < 0.05);
}

TEST_CASE("Truth: every model in the circuit is the model drawn, at every Quality", "[truth]") {
    // Each model as Filter 1 of a series pair (Filter 2 off), through the oversampled engine at 2x, 4x and 8x.
    Worst worst;
    for (int m = 0; m < dp::kModelCount; ++m) {
        const FilterModel model = dp::modelAt(m);
        if (!hba::dsp::filterInfo(model).response)
            continue;
        const int quality = m % 3;
        const int factor = dp::kQualityFactors[static_cast<std::size_t>(quality)];
        auto p = still();
        setFilter(p, 0, model, 1100.0f, 0.35f, 0.4f);
        p[dp::ParamId::f2On] = 0.0f;
        p[dp::ParamId::quality] = static_cast<float>(quality);
        const dp::CircuitResponse drawn(dp::Circuit::of(p), 48000.0 * factor);
        const Measured measured(p, {}, 48000.0, factor, 0, 2.0);
        for (const double hz : frequencies(48000.0, 14)) {
            const Complex got = measured.at(hz), want = drawn.total(0, hz);
            CAPTURE(hba::dsp::filterInfo(model).name, factor, hz, dbOf(got), dbOf(want));
            CHECK(agrees(got, want));
            worst.take(got, want);
        }
    }
    WARN("every model through the engine: worst " << worst.db << " dB, " << worst.deg << " degrees");
}

TEST_CASE("Truth: Key tracks a cutoff a semitone per semitone, and Link carries Filter 2 with it", "[truth]") {
    // Two narrow bands in parallel, Filter 1 following the note and Filter 2 linked to it a fifth above.
    auto p = still();
    setRouting(p, dp::Routing::parallel);
    setFilter(p, 0, FilterModel::bp12, 261.6256f, 0.9f);
    setFilter(p, 1, FilterModel::bp12, 392.4384f, 0.9f);
    p[dp::ParamId::link] = 1.0f;
    p[dp::ParamId::glide] = 0.0f;
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::key, dp::ParamId::f1Cutoff, dp::kKeyCutoffAmount);

    const auto peakNear = [](const Measured& m, double hz) {
        double best = 0.0, bestDb = -200.0;
        for (double cents = -150.0; cents <= 150.0; cents += 1.0) {
            const double f = hz * std::exp2(cents / 1200.0);
            const double db = dbOf(m.at(f));
            if (db > bestDb) {
                bestDb = db;
                best = cents;
            }
        }
        return best;
    };
    // Two bands in parallel lean on each other, so each peak sits a few cents off its own cutoff. What is checked is
    // that a played note puts both peaks exactly where setting the cutoffs by hand puts them, to the cent.
    const auto setByHand = [&](double first, double second) {
        auto q = p;
        q[dp::ParamId::link] = 0.0f;
        q[dp::ParamId::f1Cutoff] = static_cast<float>(first);
        q[dp::ParamId::f2Cutoff] = static_cast<float>(second);
        return Measured(q, {}, 48000.0, 4, 0, 1.5);
    };
    for (const int note : {48, 60, 67, 81}) {
        const double first = 261.6256 * std::exp2((note - 60) / 12.0);
        const Measured measured(p, routes, 48000.0, 4, 0, 1.5, note);
        const Measured hand = setByHand(first, first * 1.5);
        CAPTURE(note, first);
        CHECK(std::abs(peakNear(measured, first) - peakNear(hand, first)) <= 1.0);             // Filter 1: on the note
        CHECK(std::abs(peakNear(measured, first * 1.5) - peakNear(hand, first * 1.5)) <= 1.0); // Filter 2: its fifth
        CHECK(std::abs(peakNear(measured, first)) <= 10.0);
    }
    // Unlinked, Filter 2 stays where it is set whatever is played.
    p[dp::ParamId::link] = 0.0f;
    const Measured unlinked(p, routes, 48000.0, 4, 0, 1.5, 72);
    const Measured hand = setByHand(523.2512, 392.4384);
    CHECK(std::abs(peakNear(unlinked, 392.4384) - peakNear(hand, 392.4384)) <= 1.0);
    CHECK(std::abs(peakNear(unlinked, 523.2512) - peakNear(hand, 523.2512)) <= 1.0);
}

TEST_CASE("Truth: Drive keeps a programme's level and a quiet signal rises by what the picture shows", "[truth]") {
    // Pink noise at -18 dBFS RMS through one wide-open clean filter, at every quarter of Drive's travel.
    auto p = still();
    setFilter(p, 0, FilterModel::lp12, 20000.0f, 0.0f);
    p[dp::ParamId::f2On] = 0.0f;
    const Stereo programme = pink(48000, -18.0);
    const Stereo quiet = pink(48000, -60.0);
    const double programmeIn = rmsDb(programme.l), quietIn = rmsDb(quiet.l);
    // The wide-open low-pass still trims the top of the noise (0.18 dB); the quiet signal's rise is over that.
    const double undriven = rmsDb(play(p, quiet).l, 4800) - quietIn;
    double widest = 0.0;
    for (const float drive : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        p[dp::ParamId::f1Drive] = drive;
        const double loud = rmsDb(play(p, programme).l, 4800) - programmeIn;
        const double soft = rmsDb(play(p, quiet).l, 4800) - quietIn - undriven;
        const double drawn = dbOf(dp::CircuitResponse(dp::Circuit::of(p), 192000.0).filter(0, 0, 1000.0));
        CAPTURE(drive, loud, soft, drawn);
        CHECK(std::abs(loud) < 3.0);
        CHECK(soft == Catch::Approx(drawn).margin(0.01));
        CHECK(drawn == Catch::Approx(static_cast<double>(drive) * 6.0).margin(0.01));
        widest = std::max(widest, std::abs(loud));
    }
    WARN("drive: a -18 dBFS programme stays within " << widest << " dB of its level across the travel");
}

TEST_CASE("Truth: the meter reads the sample peaks the engine plays", "[truth]") {
    auto p = still();
    p[dp::ParamId::inputGain] = -6.0f;
    p[dp::ParamId::mix] = 0.0f;
    const auto engine = makeEngine(48000.0, 4);
    const Stereo in = sine(4800, 441.0, 0.5);
    const Stereo out = play(*engine, p, in, 4800);
    const auto& t = engine->telemetry();
    CHECK(static_cast<double>(t.inPeakL) == Catch::Approx(0.5 * std::pow(10.0, -6.0 / 20.0)).epsilon(0.002));
    CHECK(static_cast<double>(t.outPeakL) == Catch::Approx(peak(out.l)).epsilon(1e-6));
    CHECK(t.gainReductionDb == 0.0f);
}

TEST_CASE("Instrument selections replace both studio models in the sound and picture", "[engine][truth]") {
    auto p = still();
    // A dormant shifter must neither hide the picture nor change the chosen circuit.
    setFilter(p, 0, FilterModel::freqShift, 950.0f, 0.45f, 0.35f);
    setFilter(p, 1, FilterModel::ladder24, 675.0f, 0.33f, 0.6f);
    p[dp::ParamId::f1Instrument] = 6.0f;
    p[dp::ParamId::f2Instrument] = 20.0f;
    p[dp::ParamId::f1Spread] = 0.5f;
    p[dp::ParamId::mix] = 0.72f;
    const auto engine = makeEngine(48000.0, 4);
    CHECK(std::isfinite(engine->tailSeconds(p, {})));
    for (const auto route :
         {dp::Routing::serial, dp::Routing::parallel, dp::Routing::leftRight, dp::Routing::midSide}) {
        setRouting(p, route);
        const dp::CircuitResponse drawn(dp::Circuit::of(p), 192000.0);
        for (int ch = 0; ch < 2; ++ch) {
            REQUIRE(drawn.drawable(ch));
            const Measured measured(p, {}, 48000.0, 4, ch, 0.5);
            for (const double hz : frequencies(48000.0, 16)) {
                CAPTURE(route, ch, hz);
                CHECK(agrees(measured.at(hz), drawn.total(ch, hz)));
            }
        }
    }
}
