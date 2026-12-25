// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Rig.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

using namespace rig;

namespace {
std::uint32_t nextRand(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}
float randFloat(std::uint32_t& s) { return static_cast<float>(nextRand(s) >> 8) * (1.0f / 16777216.0f); }

float played(const dp::Engine& eng, dp::ParamId id) { return eng.telemetry().played[static_cast<std::size_t>(id)]; }
} // namespace

TEST_CASE("Block-size independence across regular and irregular host buffers", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;
    auto params = dp::Params::defaults(); // Mod 1 sweeping Filter 1
    params[dp::ParamId::motion] = 0.85f;
    params[dp::ParamId::f1Drive] = 0.55f;
    params[dp::ParamId::f1Spread] = 0.4f;
    setModel(params, 0, FilterModel::ladder24);
    setModel(params, 1, FilterModel::combPos);

    Stereo src(total);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / fs;
        src.l[static_cast<std::size_t>(i)] =
            static_cast<float>(0.4 * std::sin(kTwoPi * 55.0 * t) + 0.35 * std::sin(kTwoPi * 330.0 * t) +
                               0.2 * std::sin(kTwoPi * 1140.0 * t));
        src.r[static_cast<std::size_t>(i)] =
            static_cast<float>(0.4 * std::sin(kTwoPi * 55.0 * t) + 0.35 * std::sin(kTwoPi * 332.0 * t) +
                               0.2 * std::sin(kTwoPi * 1135.0 * t));
    }
    const auto renderWithChunk = [&](int chunk) {
        const auto eng = makeEngine(fs, 4, dp::defaultRoutes());
        Stereo out = src;
        const double qps = 172.0 / 60.0 / fs;
        for (int pos = 0; pos < total; pos += chunk) {
            const int n = std::min(chunk, total - pos);
            // Halfway through, the model and the routing change: the switch must not depend on the block either.
            auto p = params;
            if (pos >= total / 2) {
                setModel(p, 0, FilterModel::bp24);
                setRouting(p, dp::Routing::parallel);
            }
            eng->process(p, dp::Transport{172.0, pos * qps, true}, out.l.data() + pos, out.r.data() + pos, n);
        }
        return out;
    };
    const Stereo ref = renderWithChunk(512);
    for (const int chunk : {1, 8, 64, 256}) {
        const Stereo cur = renderWithChunk(chunk);
        CAPTURE(chunk);
        REQUIRE(cur.l == ref.l);
        REQUIRE(cur.r == ref.r);
    }
}

TEST_CASE("Every model in every routing stays finite and under the ceiling with everything at its extreme",
          "[engine]") {
    constexpr double fs = 48000.0;
    const auto eng = makeEngine(fs, 2, dp::defaultRoutes());
    std::uint32_t seed = 0x1337c0deu;
    Stereo buf(128);
    auto params = dp::Params::defaults();
    params[dp::ParamId::motion] = 1.0f;
    params[dp::ParamId::limit] = 1.0f;
    params[dp::ParamId::ceiling] = -0.3f;

    double maxAbs = 0.0;
    for (int block = 0; block < 1200; ++block) {
        if (block % 6 == 0) {
            for (int f = 0; f < 2; ++f) {
                using F = dp::FilterField;
                params[dp::filterParam(f, F::model)] = static_cast<float>((block / 6 + f * 7) % dp::kModelCount);
                params[dp::filterParam(f, F::cutoff)] = 20.0f * std::pow(1000.0f, randFloat(seed));
                params[dp::filterParam(f, F::res)] = block % 5 == 0 ? 1.0f : randFloat(seed);
                params[dp::filterParam(f, F::shape)] = randFloat(seed);
                params[dp::filterParam(f, F::drive)] = block % 4 == 0 ? 1.0f : randFloat(seed);
                params[dp::filterParam(f, F::spread)] = randFloat(seed) * 2.0f - 1.0f;
                params[dp::filterParam(f, F::level)] = randFloat(seed) * 36.0f - 24.0f;
                params[dp::filterParam(f, F::on)] = randFloat(seed) < 0.85f ? 1.0f : 0.0f;
            }
            params[dp::ParamId::routing] = static_cast<float>((block / 18) % 4);
            params[dp::ParamId::balance] = randFloat(seed) * 2.0f - 1.0f;
            params[dp::ParamId::link] = block % 12 == 0 ? 1.0f : 0.0f;
            params[dp::ParamId::inputGain] = 24.0f * randFloat(seed);
            params[dp::ParamId::outputGain] = 24.0f * randFloat(seed);
        }
        for (int i = 0; i < 128; ++i) {
            buf.l[static_cast<std::size_t>(i)] = randFloat(seed) * 2.0f - 1.0f;
            buf.r[static_cast<std::size_t>(i)] = randFloat(seed) * 2.0f - 1.0f;
        }
        eng->process(params, dp::Transport{174.0, block * 0.1, true}, buf.l.data(), buf.r.data(), 128);
        for (int i = 0; i < 128; ++i) {
            const float l = buf.l[static_cast<std::size_t>(i)], r = buf.r[static_cast<std::size_t>(i)];
            REQUIRE(std::isfinite(l));
            REQUIRE(std::isfinite(r));
            maxAbs = std::max(maxAbs, static_cast<double>(std::max(std::abs(l), std::abs(r))));
        }
    }
    CHECK(maxAbs <= 1.0);
}

TEST_CASE("Both filters off is the dry signal, to the bit, at any Mix", "[engine]") {
    auto p = still();
    p[dp::ParamId::f1On] = 0.0f;
    p[dp::ParamId::f2On] = 0.0f;
    const Stereo in = pink(8192, -12.0);
    auto dry = p;
    dry[dp::ParamId::mix] = 0.0f;
    const Stereo reference = play(dry, in);
    for (const auto routing : {dp::Routing::serial, dp::Routing::parallel, dp::Routing::leftRight}) {
        setRouting(p, routing);
        for (const float mix : {1.0f, 0.5f}) {
            p[dp::ParamId::mix] = mix;
            const Stereo out = play(p, in);
            CAPTURE(static_cast<int>(routing), mix);
            // At Mix 100% the circuit's wire is the same trip the dry signal takes; between, the two halves add.
            double worst = 0.0;
            for (std::size_t i = 0; i < out.l.size(); ++i)
                worst = std::max(worst, std::abs(static_cast<double>(out.l[i]) - static_cast<double>(reference.l[i])));
            if (mix == 1.0f)
                CHECK(out.l == reference.l);
            CHECK(worst < 1.0e-6);
        }
    }
    // Mid/Side with both off: the mid and the side put back together.
    setRouting(p, dp::Routing::midSide);
    p[dp::ParamId::mix] = 1.0f;
    const Stereo ms = play(p, in);
    double worst = 0.0;
    for (std::size_t i = 0; i < ms.l.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(ms.r[i]) - static_cast<double>(reference.r[i])));
    CHECK(worst < 1.0e-6);
}

TEST_CASE("A sample that is not a number plays as silence and leaves nothing behind", "[engine]") {
    const auto p = still();
    Stereo in = pink(8192, -12.0);
    const Stereo clean = play(p, in);
    in.l[100] = std::numeric_limits<float>::quiet_NaN();
    in.r[101] = std::numeric_limits<float>::infinity();
    const Stereo out = play(p, in);
    for (std::size_t i = 0; i < out.l.size(); ++i)
        REQUIRE((std::isfinite(out.l[i]) && std::isfinite(out.r[i])));
    // Long after the two bad samples the output is what it would have been without them.
    double worst = 0.0;
    for (std::size_t i = 6000; i < out.l.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(out.l[i]) - static_cast<double>(clean.l[i])));
    CHECK(worst < 1.0e-4);
}

TEST_CASE("Clean models leave silence silent, and a filter at full resonance stays bounded with nothing in",
          "[engine]") {
    auto p = still();
    setFilter(p, 0, FilterModel::lp24, 1000.0f, 0.9f);
    setFilter(p, 1, FilterModel::bp12, 2000.0f, 0.9f);
    const Stereo silence(24000);
    const Stereo out = play(p, silence);
    CHECK(peak(out.l) == 0.0);
    CHECK(peak(out.r) == 0.0);

    // The analog models sing on their own at full resonance (their noise floor starts them): bounded, and the
    // limiter holds the ceiling.
    for (const auto model : {FilterModel::ladder24, FilterModel::ms20, FilterModel::variLp, FilterModel::stagger5}) {
        auto q = still();
        setFilter(q, 0, model, 440.0f, 1.0f, 1.0f);
        q[dp::ParamId::f2On] = 0.0f;
        q[dp::ParamId::limit] = 1.0f;
        q[dp::ParamId::outputGain] = 12.0f;
        const Stereo sung = play(q, Stereo(48000));
        CAPTURE(hba::dsp::filterInfo(model).name, peak(sung.l));
        CHECK(std::isfinite(peak(sung.l)));
        CHECK(peak(sung.l) <= 1.0);
    }
}

TEST_CASE("A new model, a new routing and a filter switched in or out all come without a click", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int block = 64;
    // A steady 110 Hz sine at half scale: its own largest step is 0.0072.
    const Stereo in = sine(block, 110.0, 0.5);
    const double ownStep = 0.5 * kTwoPi * 110.0 / fs;

    const auto worstStepOver = [&](auto&& change, int switches) {
        const auto eng = makeEngine(fs, 4);
        auto p = still();
        setFilter(p, 0, FilterModel::lp12, 900.0f, 0.2f);
        setFilter(p, 1, FilterModel::hp12, 60.0f, 0.1f);
        std::vector<float> all;
        double phase = 0.0;
        const auto run = [&](int blocks) {
            for (int b = 0; b < blocks; ++b) {
                Stereo buf(block);
                for (int i = 0; i < block; ++i) {
                    const auto v = static_cast<float>(0.5 * std::sin(phase));
                    phase += kTwoPi * 110.0 / fs;
                    buf.l[static_cast<std::size_t>(i)] = v;
                    buf.r[static_cast<std::size_t>(i)] = v;
                }
                eng->process(p, dp::Transport{120.0, 0.0, false}, buf.l.data(), buf.r.data(), block);
                all.insert(all.end(), buf.l.begin(), buf.l.end());
            }
        };
        run(40);
        const auto settled = static_cast<int>(all.size());
        for (int s = 0; s < switches; ++s) {
            change(p, s);
            run(12); // 16 ms: longer than the fade
        }
        return maxStep(all, settled);
    };
    (void)in;

    const double models = worstStepOver(
        [](dp::Params& p, int s) {
            // Models whose passband holds a 110 Hz sine at about the level it came in: what is left is the switch.
            constexpr std::array<FilterModel, 8> kModels{FilterModel::lp24,    FilterModel::ladder24, FilterModel::ms20,
                                                         FilterModel::variLp,  FilterModel::morph,    FilterModel::peak,
                                                         FilterModel::allpass, FilterModel::lp12};
            setModel(p, 0, kModels[static_cast<std::size_t>(s) % kModels.size()]);
        },
        24);
    const double routings =
        worstStepOver([](dp::Params& p, int s) { p[dp::ParamId::routing] = static_cast<float>((s + 1) % 4); }, 16);
    const double toggles = worstStepOver(
        [](dp::Params& p, int s) {
            p[s % 2 == 0 ? dp::ParamId::f1On : dp::ParamId::f2On] = (s / 2) % 2 == 0 ? 0.0f : 1.0f;
        },
        16);
    const double links =
        worstStepOver([](dp::Params& p, int s) { p[dp::ParamId::link] = s % 2 == 0 ? 1.0f : 0.0f; }, 8);
    CAPTURE(ownStep, models, routings, toggles, links);
    // No step more than a few times the sine's own: a click would be a step of the signal's whole height.
    CHECK(models < 0.05);
    CHECK(routings < 0.05);
    CHECK(toggles < 0.05);
    CHECK(links < 0.05);
    WARN("largest step on a switch (the sine's own is " << ownStep << "): model " << models << ", routing " << routings
                                                        << ", on/off " << toggles);
}

TEST_CASE("A filter switched off stops running and starts again from rest", "[engine]") {
    // A comb rings long after its input stops. Off for a while and on again, it must not pick up its old tail.
    auto p = still();
    setFilter(p, 0, FilterModel::combPos, 110.0f, 0.95f);
    p[dp::ParamId::f2On] = 0.0f;
    const auto eng = makeEngine(48000.0, 2);
    Stereo burst = pink(4800, -12.0);
    (void)play(*eng, p, burst);
    p[dp::ParamId::f1On] = 0.0f;
    (void)play(*eng, p, Stereo(4800)); // off, silence in: faded out and asleep
    p[dp::ParamId::f1On] = 1.0f;
    const Stereo after = play(*eng, p, Stereo(4800));
    CHECK(peak(after.l) < 1.0e-4);
}

TEST_CASE("Left/Right and Mid/Side keep each filter to its own channel", "[engine]") {
    auto p = still();
    setFilter(p, 0, FilterModel::lp24, 300.0f, 0.2f);
    setFilter(p, 1, FilterModel::hp24, 3000.0f, 0.2f);
    constexpr int n = 24000;
    // Quiet, so the models' own saturation stays out of it (at 0.25 a ladder already gives 0.08 dB).
    constexpr double kQuiet = 0.01;

    // Left/Right: the left output hears only the left input, through Filter 1.
    setRouting(p, dp::Routing::leftRight);
    Stereo in(n);
    const Stereo low = sine(n, 100.0, kQuiet), high = sine(n, 8000.0, kQuiet);
    in.l = low.l; // passes Filter 1's low-pass
    in.r = low.r; // stopped by Filter 2's high-pass
    // What passes comes out at the level the picture draws for it (a resonant filter's passband is not flat).
    const auto drawn = [&p](int which, int channel, double hz) {
        return dbOf(dp::CircuitResponse(dp::Circuit::of(p), 192000.0).filter(which, channel, hz));
    };
    Stereo out = play(p, in);
    CHECK(rmsDb(out.l, n / 2) == Catch::Approx(rmsDb(low.l) + drawn(0, 0, 100.0)).margin(0.02));
    CHECK(rmsDb(out.r, n / 2) < rmsDb(low.l) - 80.0);
    in.l = high.l;
    in.r = high.r;
    out = play(p, in);
    CHECK(rmsDb(out.l, n / 2) < rmsDb(high.l) - 80.0);
    CHECK(rmsDb(out.r, n / 2) == Catch::Approx(rmsDb(high.l) + drawn(1, 1, 8000.0)).margin(0.02));

    // Mid/Side: a low mid passes Filter 1 and stays mono; a low side is stopped by Filter 2.
    setRouting(p, dp::Routing::midSide);
    out = play(p, sine(n, 100.0, kQuiet, 48000.0, 1.0));
    CHECK(out.l == out.r);
    CHECK(rmsDb(out.l, n / 2) == Catch::Approx(rmsDb(low.l) + drawn(0, 0, 100.0)).margin(0.02));
    out = play(p, sine(n, 100.0, kQuiet, 48000.0, -1.0));
    CHECK(rmsDb(out.l, n / 2) < rmsDb(low.l) - 80.0);
    // Balance is the width there: all the way to Filter 1 leaves the mid alone.
    p[dp::ParamId::balance] = -1.0f;
    out = play(p, sine(n, 8000.0, kQuiet, 48000.0, -1.0));
    CHECK(peak(out.l, n / 2) < 1.0e-6);
}

TEST_CASE("Spread sets the two channels apart in Serial and Parallel and does nothing one to a channel", "[engine]") {
    auto p = still();
    setFilter(p, 0, FilterModel::bp12, 1000.0f, 0.8f);
    p[dp::ParamId::f2On] = 0.0f;
    const Stereo in = sine(24000, 1414.2, 0.1); // half an octave above: where the right channel's band lands
    Stereo out = play(p, in);
    CHECK(out.l == out.r);
    p[dp::ParamId::f1Spread] = 1.0f;
    out = play(p, in);
    CHECK(rmsDb(out.r, 12000) > rmsDb(out.l, 12000) + 12.0);
    p[dp::ParamId::f1Spread] = -1.0f;
    out = play(p, in);
    CHECK(rmsDb(out.l, 12000) > rmsDb(out.r, 12000) + 12.0);
}

TEST_CASE("The wheel, pressure, slide and bend move what they are routed to, and nothing when they rest", "[engine]") {
    constexpr int block = 256;
    auto p = still();
    const Stereo in = pink(block, -18.0);
    const auto run = [&](auto&& gesture) {
        const auto eng = makeEngine(48000.0, 2, dp::defaultRoutes());
        gesture(*eng);
        for (int b = 0; b < 40; ++b) {
            Stereo buf = in;
            eng->process(p, dp::Transport{120.0, 0.0, false}, buf.l.data(), buf.r.data(), block);
        }
        return std::array<float, 3>{played(*eng, dp::ParamId::f1Cutoff), played(*eng, dp::ParamId::f1Res),
                                    played(*eng, dp::ParamId::f2Cutoff)};
    };
    const auto rest = run([](dp::Engine&) {});
    CHECK(rest[0] == Catch::Approx(1200.0f));
    CHECK(rest[1] == Catch::Approx(0.3f));
    CHECK(rest[2] == Catch::Approx(150.0f));
    CHECK(run([](dp::Engine& e) { e.setModWheel(1.0f); })[0] == Catch::Approx(4800.0f).epsilon(1e-3)); // two octaves
    CHECK(run([](dp::Engine& e) { e.setAftertouch(1.0f); })[1] == Catch::Approx(0.6f).margin(1e-3));
    CHECK(run([](dp::Engine& e) { e.setTimbre(1.0f); })[2] == Catch::Approx(600.0f).epsilon(1e-3));
    const auto bent = run([](dp::Engine& e) { e.pitchBend(12.0f); });
    CHECK(bent[0] == Catch::Approx(2400.0f).epsilon(1e-3));
    CHECK(bent[2] == Catch::Approx(300.0f).epsilon(1e-3));
}

TEST_CASE("Key glides 90% of the way in the Glide time and stays on the last note when keys are let go", "[engine]") {
    auto p = still();
    p[dp::ParamId::f1Cutoff] = 261.6256f;
    p[dp::ParamId::glide] = 100.0f;
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::key, dp::ParamId::f1Cutoff, dp::kKeyCutoffAmount);
    const auto eng = makeEngine(48000.0, 2, routes);
    const auto runMs = [&](double ms) {
        Stereo buf(static_cast<int>(ms * 48.0));
        (void)play(*eng, p, buf, 8);
    };
    eng->noteOn(72); // an octave up
    runMs(100.0);
    const double octaves = std::log2(static_cast<double>(played(*eng, dp::ParamId::f1Cutoff)) / 261.6256);
    CHECK(octaves == Catch::Approx(0.9).margin(0.02));
    runMs(1000.0);
    CHECK(played(*eng, dp::ParamId::f1Cutoff) == Catch::Approx(523.2512f).epsilon(1e-3));
    eng->noteOff(72);
    eng->allNotesOff();
    runMs(500.0);
    CHECK(played(*eng, dp::ParamId::f1Cutoff) == Catch::Approx(523.2512f).epsilon(1e-3));
    CHECK_FALSE(eng->telemetry().noteHeld);
}

TEST_CASE("Motion counts elapsed time at the rate and tempo that played it", "[engine][motion]") {
    auto p = dp::Params::defaults();
    p[dp::ParamId::mod1Mode] = static_cast<float>(dp::ModMode::freeRun);
    p[dp::ParamId::mod1Hz] = 1.0f;
    p[dp::ParamId::mod2On] = 1.0f;
    p[dp::ParamId::mod2Mode] = static_cast<float>(dp::ModMode::retrig);
    const auto eng = makeEngine(48000.0, 2, {});
    eng->noteOn(60);
    Stereo buf(64);
    for (int b = 0; b < 75; ++b)
        eng->process(p, {120.0, b * 64 / 24000.0, true}, buf.l.data(), buf.r.data(), 64);
    p[dp::ParamId::mod1Hz] = 2.0f;
    eng->process(p, {60.0, 0.2, true}, buf.l.data(), buf.r.data(), 64);
    const auto& t = eng->telemetry();
    const double elapsed = t.modClock[0] - 0.1;
    CHECK(t.modPhase[0] == Catch::Approx(0.1 + 2 * elapsed).margin(1e-6));
    CHECK(t.modClock[1] == Catch::Approx(0.2 + elapsed).margin(1e-6));
}

TEST_CASE("Mod 1 sweeps Filter 1 in time with the host and the engine reports what it played", "[engine]") {
    constexpr double fs = 48000.0, bpm = 120.0;
    auto p = dp::Params::defaults(); // Mod 1: a bar-long sine, on
    p[dp::ParamId::motion] = 1.0f;
    const auto eng = makeEngine(fs, 2, dp::defaultRoutes());
    const double qps = bpm / 60.0 / fs;
    double low = 1.0e9, high = 0.0;
    int pos = 0;
    for (int b = 0; b < 1500; ++b) { // a bar: 2 s
        Stereo buf(64);
        eng->process(p, dp::Transport{bpm, pos * qps, true}, buf.l.data(), buf.r.data(), 64);
        pos += 64;
        const double cutoff = static_cast<double>(played(*eng, dp::ParamId::f1Cutoff));
        low = std::min(low, cutoff);
        high = std::max(high, cutoff);
        const auto& t = eng->telemetry();
        REQUIRE(t.modPhase[0] >= 0.0f);
        REQUIRE(t.modPhase[0] <= 1.0f);
    }
    // An octave and a half each way from 1.2 kHz.
    CHECK(std::log2(high / 1200.0) == Catch::Approx(1.5).margin(0.02));
    CHECK(std::log2(low / 1200.0) == Catch::Approx(-1.5).margin(0.02));
    p[dp::ParamId::motion] = 0.0f;
    p[dp::ParamId::macro5] = 0.5f; // Edge: Filter 2's resonance, +0.45 x reach 0.5 at full
    for (int b = 0; b < 40; ++b) {
        Stereo buf(64);
        eng->process(p, dp::Transport{bpm, 0.0, false}, buf.l.data(), buf.r.data(), 64);
    }
    CHECK(played(*eng, dp::ParamId::f2Res) == Catch::Approx(0.15f + 0.1125f).margin(1e-3f));
    CHECK(eng->telemetry().source[static_cast<std::size_t>(dp::ModSource::macro5)] == Catch::Approx(0.5f));
}

TEST_CASE("A tempo change leaves a held note's Retrig loop where it was and a finished Envelope finished", "[engine]") {
    using P = dp::ParamId;
    constexpr int block = 480; // 10 ms
    auto p = dp::Params::defaults();
    p[P::mod1On] = p[P::mod2On] = 1.0f;
    p[P::mod1Mode] = static_cast<float>(dp::ModMode::retrig);
    p[P::mod2Mode] = static_cast<float>(dp::ModMode::oneShot);
    p[P::mod2Rate] = 9.0f; // 1/16
    p[P::mod2Sustain] = 0.5f;
    const auto eng = makeEngine(48000.0, 2, dp::ModRoutes{});
    dp::Transport host{140.0, 0.0, true};
    const auto run = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            std::array<float, block> l{}, r{};
            eng->process(p, host, l.data(), r.data(), block);
            host.ppq += host.bpm / 60.0 * block / 48000.0;
        }
    };
    const auto& t = eng->telemetry();
    const double lastTick = static_cast<double>(block - dp::Engine::kControlInterval) / 48000.0;

    run(37);
    eng->noteOn(60);
    run(400);
    host.bpm = 60.0;
    run(1);
    CHECK(t.modClock[0] == Catch::Approx(4.0 * 140.0 / 60.0 + lastTick).margin(1.0e-6));
    CHECK(t.modPhase[1] == Catch::Approx(0.5f));

    host.bpm = 140.0;
    eng->noteOff(60);
    run(100);
    REQUIRE(t.modPhase[1] == Catch::Approx(1.0f));
    for (const double bpm : {60.0, 200.0, 90.0}) {
        host.bpm = bpm;
        run(1);
        CHECK(t.modPhase[1] == Catch::Approx(1.0f));
    }
}

TEST_CASE("The follower hears the input or the sidechain", "[engine]") {
    auto p = still();
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::env, dp::ParamId::f1Cutoff, 0.25f);
    const Stereo loud = sine(9600, 220.0, 0.8), silent(9600);
    const auto envAfter = [&](dp::EnvSource source, const Stereo& main, const Stereo* side) {
        p[dp::ParamId::envSource] = static_cast<float>(source);
        const auto eng = makeEngine(48000.0, 2, routes);
        Stereo buf = main;
        eng->process(p, dp::Transport{120.0, 0.0, false}, buf.l.data(), buf.r.data(), buf.frames(),
                     side != nullptr ? side->l.data() : nullptr, side != nullptr ? side->r.data() : nullptr);
        return static_cast<double>(eng->telemetry().envLevel);
    };
    CHECK(envAfter(dp::EnvSource::input, loud, nullptr) > 0.5);
    CHECK(envAfter(dp::EnvSource::input, silent, &loud) < 1.0e-3);
    CHECK(envAfter(dp::EnvSource::sidechain, silent, &loud) > 0.5);
    CHECK(envAfter(dp::EnvSource::sidechain, loud, &silent) < 1.0e-3);
    // No sidechain connected: the input stands in.
    CHECK(envAfter(dp::EnvSource::sidechain, loud, nullptr) > 0.5);
}

TEST_CASE("The reported latency is where an impulse lands", "[engine]") {
    for (const int factor : {2, 4, 8}) {
        auto p = still();
        p[dp::ParamId::mix] = 0.0f;
        const auto eng = makeEngine(48000.0, factor);
        Stereo in(512);
        in.l[0] = 0.5f;
        const Stereo out = play(*eng, p, in);
        const auto at =
            std::max_element(out.l.begin(), out.l.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
        CAPTURE(factor, eng->latencySamples());
        CHECK(std::abs(static_cast<int>(at - out.l.begin()) - eng->latencySamples()) <= 1);
    }
}

TEST_CASE("The limiter holds the ceiling, and off it leaves headroom", "[engine]") {
    auto p = still();
    setFilter(p, 0, FilterModel::bp12, 220.0f, 0.95f);
    p[dp::ParamId::f2On] = 0.0f;
    p[dp::ParamId::outputGain] = 18.0f;
    const Stereo in = sine(24000, 220.0, 0.5);
    p[dp::ParamId::limit] = 1.0f;
    p[dp::ParamId::ceiling] = -3.0f;
    {
        const auto eng = makeEngine(48000.0, 2);
        const Stereo out = play(*eng, p, in);
        CHECK(peak(out.l, 2400) <= std::pow(10.0, -3.0 / 20.0) * 1.001);
        CHECK(eng->telemetry().gainReductionDb > 3.0f);
    }
    p[dp::ParamId::limit] = 0.0f;
    const Stereo open = play(p, in, 48000.0, 2);
    CHECK(peak(open.l, 2400) > 1.5);
    CHECK(peak(open.l, 2400) <= 4.0);
}

TEST_CASE("The engine is active while audio flows and for 300 ms after", "[engine]") {
    auto p = still();
    const auto eng = makeEngine(48000.0, 2);
    (void)play(*eng, p, Stereo(4800));
    CHECK_FALSE(eng->telemetry().active);
    (void)play(*eng, p, sine(4800, 220.0, 0.1));
    CHECK(eng->telemetry().active);
    (void)play(*eng, p, Stereo(9600)); // 200 ms of silence
    CHECK(eng->telemetry().active);
    (void)play(*eng, p, Stereo(9600)); // 400 ms
    CHECK_FALSE(eng->telemetry().active);
    eng->noteOn(60);
    (void)play(*eng, p, Stereo(480));
    CHECK(eng->telemetry().active);
}

TEST_CASE("How fast the engine runs", "[engine][timing]") {
    constexpr double fs = 48000.0;
    constexpr int seconds = 10;
    const Stereo in = pink(static_cast<int>(fs) * seconds, -18.0);
    struct Setting {
        const char* name;
        FilterModel first, second;
        int factor;
    };
    for (const Setting& s : {Setting{"LP 24 + HP 12, 2x", FilterModel::lp24, FilterModel::hp12, 2},
                             Setting{"LP 24 + HP 12, 4x", FilterModel::lp24, FilterModel::hp12, 4},
                             Setting{"Ladder 24 + Vowel, 4x", FilterModel::ladder24, FilterModel::vowel, 4},
                             Setting{"Vari LP + Stagger 5, 8x", FilterModel::variLp, FilterModel::stagger5, 8}}) {
        auto p = dp::Params::defaults();
        setModel(p, 0, s.first);
        setModel(p, 1, s.second);
        const auto eng = makeEngine(fs, s.factor, dp::defaultRoutes());
        const auto start = std::chrono::steady_clock::now();
        Stereo out = in;
        const double qps = 120.0 / 60.0 / fs;
        for (int pos = 0; pos < in.frames(); pos += 128)
            eng->process(p, dp::Transport{120.0, pos * qps, true}, out.l.data() + pos, out.r.data() + pos,
                         std::min(128, in.frames() - pos));
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        WARN(s.name << ": " << static_cast<double>(seconds) / elapsed << "x real time ("
                    << 100.0 * elapsed / static_cast<double>(seconds) << "% of a core at 48 kHz)");
        CHECK(elapsed < static_cast<double>(seconds));
    }
}

namespace {

// The filters at the lowest rate they run at (Quality 2x at 44.1 kHz), where a comb's period is fewest samples.
constexpr double kTailRate = 44100.0;
constexpr int kTailFactor = 2;

// Seconds from the end of a full-scale sine burst at `hz` to the last output sample above -90 dBFS.
double burstTailSeconds(dp::Engine& eng, const dp::Params& p, double hz, double burstSeconds, double renderSeconds) {
    const int burst = static_cast<int>(burstSeconds * kTailRate);
    const int total = burst + static_cast<int>(renderSeconds * kTailRate);
    Stereo in = sine(total, hz, 1.0, kTailRate);
    std::fill(in.l.begin() + burst, in.l.end(), 0.0f);
    std::fill(in.r.begin() + burst, in.r.end(), 0.0f);
    const Stereo out = play(eng, p, in);
    const double floor = std::pow(10.0, -90.0 / 20.0);
    int last = burst;
    for (int i = burst; i < total; ++i) {
        const auto at = static_cast<std::size_t>(i);
        if (std::max(std::abs(static_cast<double>(out.l[at])), std::abs(static_cast<double>(out.r[at]))) > floor)
            last = i;
    }
    return static_cast<double>(last - burst) / kTailRate;
}

// Filter 1 alone.
dp::Params alone(FilterModel model, float hz, float res, float shape = 0.5f) {
    auto p = still();
    setFilter(p, 0, model, hz, res, shape);
    p[dp::filterParam(1, dp::FilterField::on)] = 0.0f;
    return p;
}

// The highest resonance, in steps of 0.05, at which a model's loop stays well clear of singing.
float clearOfSinging(FilterModel model, float hz, float shape) {
    const auto rate = hba::dsp::FilterRate::make(kTailRate * kTailFactor);
    for (int step = 20; step > 0; --step) {
        const double res = 0.05 * static_cast<double>(step);
        hba::dsp::FilterCoefs coefs;
        coefs.set({model, static_cast<double>(hz), res, static_cast<double>(shape), true}, rate);
        if (hba::dsp::FilterResponse(coefs).edge() < 0.9)
            return static_cast<float>(res);
    }
    return 0.0f;
}

} // namespace

TEST_CASE("Diptych's reported tail covers a resonant burst's decay to -90 dBFS wherever it is finite",
          "[engine][tail]") {
    struct Case {
        const char* name;
        dp::Params params;
        double burstHz;
    };
    auto serial = alone(FilterModel::combPos, 20.0f, 1.0f);
    setFilter(serial, 1, FilterModel::lp12, 20.0f, 1.0f);
    serial[dp::filterParam(1, dp::FilterField::on)] = 1.0f;
    const float variRes = clearOfSinging(FilterModel::variLp, 100.0f, 1.0f);
    const float staggerRes = clearOfSinging(FilterModel::stagger5, 100.0f, 0.5f);
    const auto instrument = [](int id, float res = 1.0f) {
        auto p = alone(FilterModel::ladder24, 20.0f, res);
        p[dp::ParamId::f1Instrument] = static_cast<float>(id);
        return p;
    };
    const std::array cases{
        Case{"Nitride Sine LP 24 at full resonance", instrument(1), 20.0},
        Case{"Nitride Morph 12 with real poles", instrument(5, 0.0f), 20.0},
        Case{"Nitride Phase Warp at full feedback", instrument(6), 75.0},
        Case{"Kymogram Dual Resonator at minimum bandwidth", instrument(14), 79.0},
        Case{"Comb+ on its lowest tooth, full feedback", alone(FilterModel::combPos, 20.0f, 1.0f), 20.0},
        Case{"Comb- on its lowest tooth, full feedback", alone(FilterModel::combNeg, 20.0f, 1.0f), 20.0},
        Case{"Comb- tuned high, full feedback, its DC blocker the slowest", alone(FilterModel::combNeg, 2000.0f, 1.0f),
             10.0},
        Case{"LP 12 at 20 Hz, full resonance", alone(FilterModel::lp12, 20.0f, 1.0f), 20.0},
        Case{"BP 24 at 20 Hz, full resonance", alone(FilterModel::bp24, 20.0f, 1.0f), 20.0},
        Case{"Peak at 20 Hz, full resonance", alone(FilterModel::peak, 20.0f, 1.0f), 20.0},
        Case{"Sallen-Key at 20 Hz, just under singing", alone(FilterModel::ms20, 20.0f, 0.94f), 20.0},
        Case{"Vari LP at its steepest, near singing", alone(FilterModel::variLp, 100.0f, variRes, 1.0f), 100.0},
        Case{"Stagger 5, near singing", alone(FilterModel::stagger5, 100.0f, staggerRes), 100.0},
        Case{"Vowel, full focus", alone(FilterModel::vowel, 120.0f, 1.0f), 730.0},
        Case{"FreqShift unshifted, full feedback", alone(FilterModel::freqShift, 1000.0f, 1.0f), 40.0},
        Case{"Comb+ into a resonant LP 12, in series", serial, 20.0},
    };
    for (const Case& c : cases) {
        const auto eng = makeEngine(kTailRate, kTailFactor);
        const double reported = eng->tailSeconds(c.params, dp::ModRoutes{});
        INFO(c.name);
        REQUIRE(std::isfinite(reported));
        const double measured = burstTailSeconds(*eng, c.params, c.burstHz, 1.0, reported + 2.0);
        INFO("it rings " << measured << " s; getTailLengthSeconds() reports " << reported
                         << " s. Engine::tailSeconds must cover how this model rings (engine.cpp: filterRing)");
        CHECK(measured <= reported);
    }
}

TEST_CASE("Diptych reports an infinite tail where a filter can sing, and a singing filter does", "[engine][tail]") {
    const auto eng = makeEngine(48000.0, 2);
    const auto ms20 = alone(FilterModel::ms20, 400.0f, 0.9f);
    CHECK(std::isfinite(eng->tailSeconds(ms20, dp::ModRoutes{})));
    // A route that can carry the resonance past the edge counts as the edge.
    dp::ModRoutes pushed{};
    pushed[0] = dp::makeRoute(dp::ModSource::macro1, dp::ParamId::f1Res, 1.0f);
    CHECK(std::isinf(eng->tailSeconds(ms20, pushed)));

    const auto singing = alone(FilterModel::ms20, 400.0f, 1.0f);
    const auto ladder = alone(FilterModel::ladder24, 400.0f, 0.95f);
    CHECK(std::isinf(eng->tailSeconds(singing, dp::ModRoutes{})));
    CHECK(std::isinf(eng->tailSeconds(ladder, dp::ModRoutes{})));
    CHECK(std::isinf(eng->tailSeconds(alone(FilterModel::ladder6, 400.0f, 0.0f), dp::ModRoutes{})));
    auto ladderOut = ladder;
    ladderOut[dp::filterParam(0, dp::FilterField::on)] = 0.0f;
    CHECK(std::isfinite(eng->tailSeconds(ladderOut, dp::ModRoutes{})));

    for (const auto& p : {singing, ladder}) {
        const auto fresh = makeEngine(kTailRate, kTailFactor);
        INFO("a filter past the edge stopped singing: Engine::tailSeconds can report it finite");
        CHECK(burstTailSeconds(*fresh, p, 400.0, 0.2, 3.0) > 2.9);
    }
}

TEST_CASE("Diptych's tail reads no parameter but Engine::kTailParams", "[engine][tail]") {
    const auto eng = makeEngine(48000.0, 4);
    struct Base {
        const char* name;
        dp::Params params;
        dp::ModRoutes routes;
    };
    const auto routed = [](std::initializer_list<std::pair<dp::ParamId, float>> moves) {
        dp::ModRoutes routes{};
        std::size_t slot = 0;
        for (const auto& [id, amount] : moves)
            routes[slot++] = dp::makeRoute(dp::ModSource::macro1, id, amount);
        return routes;
    };
    // Every parameter the tail reads moves it in one of these: Link carries a route on Filter 1's cutoff to Filter
    // 2's, Spread widens a shared channel's cutoffs, and Shape moves a Vari's slope and an instrument's morph.
    auto linked = still();
    setFilter(linked, 0, FilterModel::lp24, 300.0f, 0.6f);
    setFilter(linked, 1, FilterModel::bp12, 900.0f, 0.7f);
    linked[dp::ParamId::link] = 1.0f;
    auto sloped = still();
    setRouting(sloped, dp::Routing::parallel);
    setFilter(sloped, 0, FilterModel::variLp, 400.0f, 0.3f, 0.4f);
    setFilter(sloped, 1, FilterModel::combPos, 200.0f, 0.6f);
    auto played = still();
    setRouting(played, dp::Routing::serial);
    played[dp::ParamId::f1Instrument] = static_cast<float>(dp::kFirstKymogram);
    played[dp::ParamId::f2Instrument] = 6.0f;
    const std::array bases{
        Base{"the defaults", dp::Params::defaults(), dp::defaultRoutes()},
        Base{"two filters linked", linked,
             routed({{dp::ParamId::f1Cutoff, -0.4f}, {dp::ParamId::f2Level, 0.5f}, {dp::ParamId::f1Drive, -0.5f}})},
        Base{"a Vari and a comb side by side", sloped,
             routed({{dp::ParamId::f1Shape, 0.5f}, {dp::ParamId::f2Spread, 0.8f}, {dp::ParamId::mix, -0.3f}})},
        Base{"two instruments", played,
             routed({{dp::ParamId::f1Shape, 1.0f}, {dp::ParamId::f2Res, -0.4f}, {dp::ParamId::outputGain, 0.3f}})},
    };
    for (const Base& base : bases) {
        const double tail = eng->tailSeconds(base.params, base.routes);
        REQUIRE(std::isfinite(tail));
        for (const auto& spec : dp::kParams) {
            if (std::ranges::find(dp::Engine::kTailParams, spec.id) != dp::Engine::kTailParams.end())
                continue;
            for (const float value : {spec.min, spec.max}) {
                dp::Params moved = base.params;
                moved[spec.id] = value;
                INFO(base.name << ", " << spec.key << " at " << value
                               << ": a parameter the tail reads belongs in Engine::kTailParams, which the plug-in "
                                  "keys its kept tail on");
                CHECK(eng->tailSeconds(moved, base.routes) == tail);
            }
        }
    }
}
