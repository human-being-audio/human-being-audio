// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/banks.h"
#include "pv/engine.h"
#include "pv/preset.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/random.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using Catch::Approx;
using namespace pv;

namespace {

constexpr double kFs = 48000.0;

// A drum-and-bass-ish test signal: a detuned saw pair at 55 Hz, a noise hit every quarter at 172 BPM.
struct TestSignal {
    double p1 = 0.0, p2 = 0.3;
    long n = 0;
    hba::dsp::XorShift32 rng{11u};
    void next(float& l, float& r) {
        p1 += 55.0 * 1.006 / kFs;
        p2 += 55.0 * 0.994 / kFs;
        p1 -= std::floor(p1);
        p2 -= std::floor(p2);
        const long beat = static_cast<long>(kFs * 60.0 / 172.0);
        const double hit = std::exp(-static_cast<double>(n % beat) / (0.01 * kFs)) * rng.nextBipolar() * 0.5;
        l = static_cast<float>(0.25 * (2.0 * p1 - 1.0) + hit);
        r = static_cast<float>(0.25 * (2.0 * p2 - 1.0) + hit);
        ++n;
    }
};

std::unique_ptr<Engine> makeEngine(const Params& p, int os = 2, double fs = kFs) {
    auto e = std::make_unique<Engine>();
    e->setParams(p);
    e->prepare(fs, 512, os);
    return e;
}

// Renders `seconds` of the test signal in blocks of `block`, returns the interleaved output.
std::vector<float> render(Engine& e, double seconds, int block, TestSignal& sig, double bpm = 172.0) {
    const int total = static_cast<int>(seconds * kFs);
    std::vector<float> inL(static_cast<std::size_t>(block)), inR(inL.size()), l(inL.size()), r(inL.size());
    std::vector<float> out;
    out.reserve(static_cast<std::size_t>(total) * 2);
    int done = 0;
    while (done < total) {
        const int n = std::min(block, total - done);
        for (int i = 0; i < n; ++i)
            sig.next(inL[static_cast<std::size_t>(i)], inR[static_cast<std::size_t>(i)]);
        e.setTransport({bpm, static_cast<double>(done) / kFs * bpm / 60.0, true});
        e.process(inL.data(), inR.data(), nullptr, nullptr, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            out.push_back(l[static_cast<std::size_t>(i)]);
            out.push_back(r[static_cast<std::size_t>(i)]);
        }
        done += n;
    }
    return out;
}

double rmsDb(const std::vector<float>& x, std::size_t from = 0) {
    double s = 0.0;
    for (std::size_t i = from; i < x.size(); ++i)
        s += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return 10.0 * std::log10(s / static_cast<double>(std::max<std::size_t>(1, x.size() - from)) + 1.0e-30);
}

// The largest jump in the output's second difference over a window, relative to its typical size: a click stands
// out as a spike many times the signal's own curvature.
double clickiness(const std::vector<float>& x, std::size_t from) {
    std::vector<double> d2;
    for (std::size_t i = from + 4; i + 2 < x.size(); i += 2)
        d2.push_back(std::abs(static_cast<double>(x[i + 2]) - 2.0 * x[i] + static_cast<double>(x[i - 2])));
    std::vector<double> sorted = d2;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<long>(sorted.size() * 99 / 100), sorted.end());
    const double p99 = sorted[sorted.size() * 99 / 100];
    return *std::max_element(d2.begin(), d2.end()) / std::max(p99, 1.0e-9);
}

} // namespace

TEST_CASE("Every engine plays finite, bounded audio in both latency modes, with MIDI chords and a sidechain",
          "[engine]") {
    for (int mode = 0; mode < kEngineCount; ++mode)
        for (int latency = 0; latency < 2; ++latency) {
            Params p = Params::defaults();
            p.set(ParamId::engine, static_cast<float>(mode));
            p.set(ParamId::latencyMode, static_cast<float>(latency));
            p.set(ParamId::chordSource, static_cast<float>(ChordSource::midiElseProgression));
            p.set(ParamId::progression, static_cast<float>(Progression::halfBar));
            p.set(ParamId::spin, 0.8f);
            p.set(ParamId::talk, 0.6f);
            p.set(ParamId::drive, 0.7f);
            auto e = makeEngine(p);
            TestSignal sig;
            auto out = render(*e, 1.0, 256, sig);
            e->noteOn(48, 0.8f);
            e->noteOn(55, 0.7f);
            e->noteOn(63, 0.9f);
            std::vector<float> sc(256, 0.1f), in(256, 0.0f), l(256), r(256);
            for (int b = 0; b < 100; ++b) {
                for (int i = 0; i < 256; ++i) {
                    sc[static_cast<std::size_t>(i)] = static_cast<float>(0.2 * std::sin(0.05 * (b * 256 + i)));
                    in[static_cast<std::size_t>(i)] = static_cast<float>(0.3 * std::sin(0.013 * (b * 256 + i)));
                }
                e->process(in.data(), in.data(), sc.data(), sc.data(), l.data(), r.data(), 256);
                for (int i = 0; i < 256; ++i) {
                    REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                    REQUIRE(std::abs(l[static_cast<std::size_t>(i)]) <= 1.0f);
                    REQUIRE(std::abs(r[static_cast<std::size_t>(i)]) <= 1.0f);
                }
            }
            for (float s : out)
                REQUIRE(std::isfinite(s));
            const auto& t = e->telemetry();
            CHECK(t.midiChord);
            CHECK(t.voiceCount == 3);
            CHECK(t.sidechainConnected);
            CHECK(t.latencySamples == (latency == 1 ? 0 : spectralFftSize(kFs)) + Engine::gritLatencySamples(2));
        }
}

TEST_CASE("The output does not depend on the host's block size", "[engine]") {
    for (int mode = 0; mode < kEngineCount; ++mode) {
        Params p = Params::defaults();
        p.set(ParamId::engine, static_cast<float>(mode));
        p.set(ParamId::progression, static_cast<float>(Progression::halfBar));
        p.set(ParamId::spin, 0.5f);
        p.set(modParam(0, ModField::rate), 9.0f); // 1/16: a fast modulator
        TestSignal a, b;
        auto e1 = makeEngine(p), e2 = makeEngine(p);
        const auto x = render(*e1, 0.6, 512, a);
        const auto y = render(*e2, 0.6, 37, b);
        REQUIRE(x.size() == y.size());
        double maxDiff = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
            maxDiff = std::max(maxDiff, static_cast<double>(std::abs(x[i] - y[i])));
        INFO("engine " << mode);
        // The transport is read per block, so a 37-sample host advances its ppq in smaller steps; everything else is
        // on the 32-sample control tick.
        CHECK(maxDiff < 1.0e-4);
    }
}

TEST_CASE("A route with an empty response is bit-identical to the same route without one", "[engine]") {
    Params p = Params::defaults();
    ModRoutes a = defaultRoutes(), b = defaultRoutes();
    for (auto& r : b)
        r.map = hba::dsp::MapCurve{};
    for (auto& r : a)
        r.map = hba::dsp::maps::make({}); // an empty map, made
    auto e1 = makeEngine(p), e2 = makeEngine(p);
    e1->setRoutes(a);
    e2->setRoutes(b);
    TestSignal s1, s2;
    CHECK(render(*e1, 0.5, 256, s1) == render(*e2, 0.5, 256, s2));
}

TEST_CASE("A macro route moves what it is routed to, and the engine reports the value it played", "[engine]") {
    Params p = Params::defaults();
    p.set(ParamId::macro1, 0.0f);
    auto e = makeEngine(p);
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::macro1, ParamId::decay, 1.0f); // three octaves at full
    e->setRoutes(routes);
    TestSignal sig;
    (void)render(*e, 0.05, 256, sig);
    CHECK(e->telemetry().played[static_cast<std::size_t>(ParamId::decay)] == Approx(1200.0f));
    p.set(ParamId::macro1, 0.5f);
    e->setParams(p);
    (void)render(*e, 0.05, 256, sig);
    CHECK(e->telemetry().played[static_cast<std::size_t>(ParamId::decay)] == Approx(1200.0f * std::exp2(1.5f)));
    CHECK(e->telemetry().source[static_cast<std::size_t>(ModSource::macro1)] == Approx(0.5f));
    CHECK(e->telemetry().route[0] == Approx(0.5f));
}

TEST_CASE("The Motion modulators play the shared timing the editor draws", "[engine]") {
    // The phase the engine reports equals laneTimePhase of the time and clock it reports, at every block.
    for (int mode : {0, 1}) {
        Params p = Params::defaults();
        p.set(modParam(0, ModField::on), 1.0f);
        p.set(modParam(0, ModField::mode), static_cast<float>(mode));
        p.set(modParam(0, ModField::rate), 6.0f);
        p.set(modParam(0, ModField::feel), 2.0f);
        p.set(modParam(0, ModField::speed), 1.5f);
        p.set(modParam(0, ModField::swing), 0.62f);
        p.set(modParam(0, ModField::phase), 45.0f);
        auto e = makeEngine(p);
        std::vector<float> in(128, 0.0f), l(128), r(128);
        for (int b = 0; b < 400; ++b) {
            e->setTransport({150.0, static_cast<double>(b * 128) / kFs * 2.5, true});
            e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 128);
            const auto& t = e->telemetry();
            const double expected = hba::dsp::laneTimePhaseAt(t.modTime[0], t.modClock[0]);
            REQUIRE(t.modPhase[0] == Approx(expected).margin(1.0e-6));
        }
    }
}

TEST_CASE("The progression steps the chord with the host's bars and the voices follow it", "[engine]") {
    Params p = Params::defaults();
    p.set(ParamId::progression, static_cast<float>(Progression::oneBar));
    p.set(ParamId::glideMs, 0.0f);
    p.set(ParamId::detune, 0.0f);
    auto e = makeEngine(p);
    const Chords chords = defaultChords();
    e->setChords(chords);
    std::vector<float> in(256, 0.0f), l(256), r(256);
    const double bpm = 120.0;
    for (int bar = 0; bar < 4; ++bar) {
        // A little into the bar.
        const double ppq = 4.0 * bar + 0.5;
        for (int b = 0; b < 3; ++b) {
            e->setTransport({bpm, ppq + b * 256 / kFs * 2.0, true});
            e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
        }
        const auto& t = e->telemetry();
        CHECK(t.slot == bar);
        CHECK(t.chord == chords[static_cast<std::size_t>(bar)]);
        std::array<int, kMaxVoices> notes{};
        const int n = chordNotes(chords[static_cast<std::size_t>(bar)], 0, notes);
        REQUIRE(t.voiceCount == n);
        CHECK(t.voiceHz[0] == Approx(440.0 * std::exp2((notes[0] - 69) / 12.0)).epsilon(1.0e-5));
    }
}

TEST_CASE("Freeze holds the Lattice ringing after the input stops", "[engine]") {
    for (bool frozen : {false, true}) {
        Params p = Params::defaults();
        p.set(ParamId::color, 1.0f);
        p.set(ParamId::decay, 200.0f);
        p.set(ParamId::shield, 0.0f);
        p.set(ParamId::freeze, frozen ? 1.0f : 0.0f);
        p.set(ParamId::subLevelDb, -24.0f);
        auto e = makeEngine(p);
        TestSignal sig;
        // Let it ring in unfrozen, then freeze (or not), then silence.
        Params warm = p;
        warm.set(ParamId::freeze, 0.0f);
        e->setParams(warm);
        (void)render(*e, 1.0, 256, sig);
        e->setParams(p);
        (void)render(*e, 0.05, 256, sig);
        std::vector<float> in(256, 0.0f), l(256), r(256);
        double first = 0.0, last = 0.0;
        for (int b = 0; b < 400; ++b) {
            e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
            double s = 0.0;
            for (float v : l)
                s += static_cast<double>(v) * static_cast<double>(v);
            if (b == 20)
                first = s;
            if (b == 399)
                last = s;
        }
        const double fall = 10.0 * std::log10((last + 1.0e-30) / (first + 1.0e-30));
        INFO("frozen " << frozen << " fall " << fall);
        if (frozen)
            CHECK(fall > -6.0); // a minute to -60 dB: two seconds lose about 2 dB
        else
            CHECK(fall < -60.0);
    }
}

TEST_CASE("Freezing a ringing Lattice keeps the ring at the level it had", "[engine]") {
    // Two runs alike up to the moment the input stops: one lets the ring fade, the other freezes it there. Past the
    // engine's own delay (the first ~20 ms out are still the input), the frozen ring is at least as loud as the fading
    // one, block by block, at every Decay: Freeze holds the ring (a minute to -60 dB), it does not turn it down.
    for (float decayMs : {80.0f, 200.0f, 1200.0f, 6000.0f}) {
        std::array<std::array<double, 12>, 2> level{};
        for (bool frozen : {false, true}) {
            Params p = Params::defaults();
            p.set(ParamId::color, 1.0f);
            p.set(ParamId::decay, decayMs);
            p.set(ParamId::shield, 0.0f);
            p.set(ParamId::subLevelDb, -24.0f);
            auto e = makeEngine(p);
            TestSignal sig;
            (void)render(*e, 1.0, 256, sig);
            p.set(ParamId::freeze, frozen ? 1.0f : 0.0f);
            e->setParams(p);
            std::vector<float> in(256, 0.0f), l(256), r(256);
            for (auto& block : level[frozen ? 1u : 0u]) {
                e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
                for (std::size_t i = 0; i < l.size(); ++i)
                    block += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
            }
        }
        for (std::size_t b = 4; b < 12; ++b) {
            const double held = 10.0 * std::log10((level[1][b] + 1.0e-30) / (level[0][b] + 1.0e-30));
            INFO("decay " << decayMs << " ms, block " << b << ": frozen against fading " << held << " dB");
            CHECK(held > -0.5);
            if (b < 6) // just past the stop the two are still one ring: held where it was, not turned up either
                CHECK(held < 2.0);
        }
    }
}

TEST_CASE("Turning Decay or Damp while frozen leaves the held ring as it is", "[engine]") {
    // A frozen ring rings a minute whatever Decay says: two frozen runs, one with Decay and Damp moved under the
    // held ring, play the same level over the next half second (a chord's partials beat, so block by block would not).
    std::array<double, 2> level{};
    for (bool moved : {false, true}) {
        Params p = Params::defaults();
        p.set(ParamId::color, 1.0f);
        p.set(ParamId::decay, 200.0f);
        p.set(ParamId::shield, 0.0f);
        p.set(ParamId::subLevelDb, -24.0f);
        auto e = makeEngine(p);
        TestSignal sig;
        (void)render(*e, 1.0, 256, sig);
        p.set(ParamId::freeze, 1.0f);
        e->setParams(p);
        std::vector<float> in(256, 0.0f), l(256), r(256);
        for (int b = 0; b < 100; ++b) {
            if (b == 20 && moved) {
                p.set(ParamId::decay, 4000.0f);
                p.set(ParamId::damp, 0.9f);
                e->setParams(p);
            }
            e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
            if (b < 22)
                continue;
            for (std::size_t i = 0; i < l.size(); ++i)
                level[moved ? 1u : 0u] += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        }
    }
    const double change = 10.0 * std::log10((level[1] + 1.0e-30) / (level[0] + 1.0e-30));
    INFO("moving Decay and Damp under the held ring changed it by " << change << " dB");
    CHECK(std::abs(change) < 0.5);
}

TEST_CASE("Once the input stops the colour rings out for its Decay: the level matcher holds", "[engine]") {
    // The tail falls at the same rate with the matcher as with it held still (from 0.5 s, past the hold's own glide):
    // it does not follow the dry's 0.4 s average down, which cut a 6 s Decay to ~4.4 s.
    for (float decayMs : {1200.0f, 6000.0f}) {
        std::array<double, 2> slope{};
        for (bool held : {false, true}) {
            Params p = Params::defaults();
            p.set(ParamId::color, 1.0f);
            p.set(ParamId::decay, decayMs);
            p.set(ParamId::shield, 0.0f);
            p.set(ParamId::subLevelDb, -24.0f);
            auto e = makeEngine(p);
            TestSignal sig;
            (void)render(*e, 2.0, 256, sig);
            if (held)
                e->holdLevelMatch(true);
            std::vector<float> in(256, 0.0f), l(256), r(256);
            const auto windowDb = [&] { // 0.25 s
                double s = 0.0;
                for (int b = 0; b < 47; ++b) {
                    e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), 256);
                    for (std::size_t i = 0; i < l.size(); ++i)
                        s += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
                }
                return 10.0 * std::log10(s + 1.0e-30);
            };
            (void)windowDb();
            (void)windowDb();
            const double from = windowDb(); // 0.5 to 0.75 s
            (void)windowDb();
            (void)windowDb();
            const double to = windowDb(); // 1.25 to 1.5 s
            slope[held ? 1u : 0u] = (to - from) / (static_cast<double>(3 * 47 * 256) / kFs);
        }
        INFO("decay " << decayMs << " ms: " << slope[0] << " dB/s with the matcher, " << slope[1] << " held");
        CHECK(std::abs(slope[0] - slope[1]) < 0.5);
    }
}

TEST_CASE("Switching engines, chords, Freeze and Grit stays free of clicks", "[engine]") {
    Params p = Params::defaults();
    p.set(ParamId::progression, static_cast<float>(Progression::halfBar));
    p.set(ParamId::glideMs, 30.0f);
    auto e = makeEngine(p);
    TestSignal sig;
    std::vector<float> all;
    for (int step = 0; step < 16; ++step) {
        p.set(ParamId::engine, static_cast<float>(step % kEngineCount));
        p.set(ParamId::freeze, (step / 4) % 2 == 1 ? 1.0f : 0.0f);
        p.set(ParamId::grit, (step % 3) == 0 ? 0.0f : 0.3f);
        e->setParams(p);
        const auto part = render(*e, 0.25, 256, sig);
        all.insert(all.end(), part.begin(), part.end());
    }
    // The test signal's own hits are sharp: a click is a spike far above them.
    CHECK(clickiness(all, static_cast<std::size_t>(kFs)) < 40.0);
}

TEST_CASE("The level matcher holds the colour at the dry body's loudness across engines and decays", "[engine]") {
    // Within 3 dB of the dry body's RMS once settled, for every engine at Color 100%, inside the matcher's +/-24 dB.
    TestSignal ref;
    // Without the grit and the ceiling, which would treat the colour's peakier waveform differently.
    Params dryP = Params::defaults();
    dryP.set(ParamId::color, 0.0f);
    dryP.set(ParamId::shield, 0.0f);
    dryP.set(ParamId::grit, 0.0f);
    dryP.set(ParamId::limitOn, 0.0f);
    auto dry = makeEngine(dryP);
    const double dryDb = rmsDb(render(*dry, 6.0, 256, ref), static_cast<std::size_t>(kFs * 8.0));
    int held = 0; // cases inside the matcher's range: most must be, or the check below proves little
    for (int mode = 0; mode < kEngineCount; ++mode)
        for (float decay : {150.0f, 1200.0f, 6000.0f}) {
            Params p = dryP;
            p.set(ParamId::color, 1.0f);
            p.set(ParamId::engine, static_cast<float>(mode));
            p.set(ParamId::decay, decay);
            auto e = makeEngine(p);
            TestSignal sig;
            const double wetDb = rmsDb(render(*e, 6.0, 256, sig), static_cast<std::size_t>(kFs * 8.0));
            const float matched = e->telemetry().matchDb;
            INFO("engine " << mode << " decay " << decay << " wet " << wetDb << " dry " << dryDb << " match "
                           << matched);
            // A long Lattice ring on an input out of the chord's key catches little but the hits: the matcher can lift
            // it 24 dB and no further (it would lift the noise floor with it).
            if (matched < kMatchRangeDb - 0.1) {
                CHECK(std::abs(wetDb - dryDb) < 3.0);
                ++held;
            } else {
                CHECK(wetDb < dryDb);
            }
        }
    CHECK(held >= 9); // of 12
}

namespace {

// A sine at `hz` (white noise at 0 Hz) sampled at `fs`, its right side `balance` of the left.
struct Sine {
    double hz = 220.0, amplitude = 0.2, balance = 1.0;
    double phase = 0.0, fs = kFs;
    hba::dsp::XorShift32 rng{7u};
};

// Plays `seconds` of it and returns every output sample, the two sides interleaved.
std::vector<float> play(Engine& e, double seconds, Sine& in) {
    std::vector<float> out;
    const int total = static_cast<int>(std::lround(seconds * in.fs));
    std::array<float, 64> inL{}, inR{}, l{}, r{};
    for (int done = 0; done < total;) {
        const int n = std::min(static_cast<int>(inL.size()), total - done);
        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
            const double x = in.hz > 0.0 ? std::sin(2.0 * std::numbers::pi * in.phase) : in.rng.nextBipolar();
            in.phase += in.hz / in.fs;
            in.phase -= std::floor(in.phase);
            inL[i] = static_cast<float>(in.amplitude * x);
            inR[i] = static_cast<float>(in.amplitude * in.balance * x);
        }
        e.process(inL.data(), inR.data(), nullptr, nullptr, l.data(), r.data(), n);
        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
            out.push_back(l[i]);
            out.push_back(r[i]);
        }
        done += n;
    }
    return out;
}

std::vector<float> play(Engine& e, double seconds, double hz, double amplitude) {
    Sine in{hz, amplitude};
    return play(e, seconds, in);
}

double playDb(Engine& e, double seconds, double hz, double amplitude) { return rmsDb(play(e, seconds, hz, amplitude)); }

// The loudest 50 ms, looked for every 10 ms.
double loudestDb(const std::vector<float>& x) {
    constexpr std::size_t kWindow = 2 * 2400;
    double most = -300.0;
    for (std::size_t at = 0; at + kWindow <= x.size(); at += kWindow / 5)
        most = std::max(most, rmsDb({x.begin() + static_cast<long>(at), x.begin() + static_cast<long>(at + kWindow)}));
    return most;
}

// The left side's largest second difference: a step in the waveform stands out in it.
double steepest(const std::vector<float>& x) {
    double most = 0.0;
    for (std::size_t i = 2; i + 2 < x.size(); i += 2)
        most = std::max(most, std::abs(static_cast<double>(x[i + 2]) - 2.0 * x[i] + static_cast<double>(x[i - 2])));
    return most;
}

void setEngine(Engine& e, Params& p, EngineMode mode) {
    p.set(ParamId::engine, static_cast<float>(mode));
    e.setParams(p);
}

void setFreeze(Engine& e, Params& p, bool on) {
    p.set(ParamId::freeze, on ? 1.0f : 0.0f);
    e.setParams(p);
}

// How far the output steps at a change of `id` to `to`: the second difference in the 100 ms after it against the most
// either setting has settled, the change landing at `places` of a cycle.
double clickOf(const Params& p, ParamId id, float to, double hz, double balance, int places = 8) {
    double most = 0.0;
    for (int place = 0; place < places; ++place) {
        const double cycle = 1.0 / hz;
        auto e = makeEngine(p);
        Sine sine{hz, 0.4, balance};
        (void)play(*e, 1.0 + place * cycle / places, sine);
        const double before = steepest(play(*e, 0.1, sine));
        Params q = p;
        q.set(id, to);
        e->setParams(q);
        const double during = steepest(play(*e, 0.1, sine));
        (void)play(*e, 0.5, sine);
        const double after = steepest(play(*e, 0.1, sine));
        most = std::max(most, during - std::max(before, after));
    }
    return most;
}

Params colourAlone() {
    Params p = Params::defaults();
    p.set(ParamId::color, 1.0f);
    p.set(ParamId::shield, 0.0f);
    p.set(ParamId::subLevelDb, -24.0f);
    p.set(ParamId::limitOn, 0.0f);
    return p;
}

} // namespace

TEST_CASE("Freeze on the Freeze engine holds the sound it is playing, at its level", "[engine][freeze]") {
    for (double hz : {0.0, 220.0})
        for (float decayMs : {300.0f, 1500.0f, 6000.0f}) {
            Params p = colourAlone();
            p.set(ParamId::engine, static_cast<float>(EngineMode::freeze));
            p.set(ParamId::decay, decayMs);
            auto e = makeEngine(p);
            (void)play(*e, 4.0, hz, 0.2);
            const double playing = playDb(*e, 0.5, hz, 0.2);
            setFreeze(*e, p, true);
            (void)play(*e, 0.2, hz, 0.2);
            (void)play(*e, 0.3, 0.0, 0.0);
            const double held = playDb(*e, 0.5, 0.0, 0.0);
            INFO((hz > 0.0 ? "a 220 Hz sine" : "noise")
                 << ", decay " << decayMs << " ms: playing " << playing << " dB, held " << held << " dB");
            CHECK(std::abs(held - playing) < 2.5);
        }
}

TEST_CASE("Freeze pressed in silence holds silence, whatever played before", "[engine][freeze]") {
    Params p = colourAlone();
    p.set(ParamId::decay, 300.0f);
    std::unique_ptr<Engine> e;
    SECTION("the Vocoder, then the Freeze engine") {
        p.set(ParamId::engine, static_cast<float>(EngineMode::vocoder));
        e = makeEngine(p);
        (void)play(*e, 1.0, 0.0, 0.2);
        setEngine(*e, p, EngineMode::freeze);
        (void)play(*e, 1.0, 0.0, 0.2);
    }
    SECTION("a new instance on the Freeze engine, heard for a moment") {
        p.set(ParamId::engine, static_cast<float>(EngineMode::freeze));
        e = makeEngine(p);
        (void)play(*e, 0.1, 0.0, 0.2);
    }
    SECTION("a cloud held on the Freeze engine and let go on the Lattice") {
        p.set(ParamId::engine, static_cast<float>(EngineMode::freeze));
        e = makeEngine(p);
        (void)play(*e, 1.0, 0.0, 0.2);
        setFreeze(*e, p, true);
        (void)play(*e, 0.5, 0.0, 0.2);
        setEngine(*e, p, EngineMode::lattice);
        (void)play(*e, 0.5, 0.0, 0.0);
        setFreeze(*e, p, false);
    }
    (void)play(*e, 5.0, 0.0, 0.0);
    REQUIRE(playDb(*e, 0.5, 0.0, 0.0) < -120.0);
    setFreeze(*e, p, true);
    (void)play(*e, 0.2, 0.0, 0.0);
    setEngine(*e, p, EngineMode::freeze);
    (void)play(*e, 0.2, 0.0, 0.0);
    CHECK(playDb(*e, 0.5, 0.0, 0.0) < -120.0);
}

TEST_CASE("The Freeze engine picked while Freeze is on holds the input as loud as pressing Freeze on it",
          "[engine][freeze]") {
    std::array<double, 2> held{};
    for (bool latchedFirst : {false, true}) {
        Params p = colourAlone();
        auto e = makeEngine(p);
        e->holdLevelMatch(true);
        (void)play(*e, 1.0, 220.0, 0.2);
        for (int step = 0; step < 2; ++step) {
            if ((step == 0) == latchedFirst)
                setFreeze(*e, p, true);
            else
                setEngine(*e, p, EngineMode::freeze);
            (void)play(*e, 0.5, 220.0, 0.2);
        }
        held[latchedFirst ? 1u : 0u] = playDb(*e, 0.5, 0.0, 0.0);
    }
    INFO("Freeze pressed on the engine " << held[0] << " dB, the engine picked while frozen " << held[1] << " dB");
    CHECK(std::abs(held[1] - held[0]) < 1.0);
}

TEST_CASE("A change of engine arrives near the level it settles at", "[engine]") {
    for (int from = 0; from < kEngineCount; ++from)
        for (int to = 0; to < kEngineCount; ++to) {
            if (from == to)
                continue;
            Params p = colourAlone();
            p.set(ParamId::engine, static_cast<float>(from));
            auto e = makeEngine(p);
            (void)play(*e, 3.0, 0.0, 0.2);
            setEngine(*e, p, static_cast<EngineMode>(to));
            const double arriving = loudestDb(play(*e, 1.0, 0.0, 0.2));
            (void)play(*e, 3.0, 0.0, 0.2);
            const double settled = loudestDb(play(*e, 1.0, 0.0, 0.2));
            INFO("engine " << from << " to " << to << ": loudest 50 ms " << arriving << " dB, settled " << settled);
            CHECK(arriving < settled + 6.0);
        }
}

TEMPLATE_TEST_CASE_SIG("A step to the next factory preset arrives near the level it settles at", "[engine][preset]",
                       ((std::size_t kSlice), kSlice), 0, 1, 2, 3) {
    std::ifstream list(std::filesystem::path(PV_PRESET_DIR) / "programs.txt");
    std::vector<std::string> bank;
    for (std::string line; std::getline(list, line);)
        if (!line.empty())
            bank.push_back(line);
    REQUIRE(bank.size() == 100);
    const auto load = [&bank](Engine& e, std::size_t program, int latency) {
        std::ifstream file(std::filesystem::path(PV_PRESET_DIR) / bank[program]);
        std::stringstream json;
        json << file.rdbuf();
        const auto preset = parsePresetJson(json.str());
        REQUIRE(preset.has_value());
        auto params = preset->params;
        params.set(ParamId::latencyMode, static_cast<float>(latency)); // the session's, so a preset plays in either
        e.setParams(params);
        e.setRoutes(preset->routes);
        e.setChords(preset->chords);
        e.setCurves(preset->curves);
    };
    for (int latency = 0; latency < 2; ++latency)
        for (const auto from : hba::core::test::sweepSlice(bank.size() - 1, kSlice, 4, 5)) {
            auto e = std::make_unique<Engine>();
            load(*e, from, latency);
            e->prepare(kFs, 512, 2);
            (void)play(*e, 3.0, 0.0, 0.2);
            load(*e, from + 1, latency);
            const double arriving = loudestDb(play(*e, 1.0, 0.0, 0.2));
            (void)play(*e, 3.0, 0.0, 0.2);
            const double settled = loudestDb(play(*e, 1.0, 0.0, 0.2));
            INFO((latency == 0 ? "Spectral, " : "Zero, ")
                 << bank[from] << " to " << bank[from + 1] << ": loudest 50 ms " << arriving << " dB, settled "
                 << settled);
            CHECK(arriving < settled + 6.0);
        }
}

TEST_CASE("A control stepped on sixteenths keeps the colour at its level", "[engine]") {
    for (int mode = 0; mode < kEngineCount; ++mode) {
        Params p = colourAlone();
        p.set(ParamId::engine, static_cast<float>(mode));
        auto e = makeEngine(p);
        (void)play(*e, 3.0, 0.0, 0.2);
        const double still = playDb(*e, 1.0, 0.0, 0.2);
        const auto step = [&](double seconds) {
            std::vector<float> out;
            for (int k = 0; k < static_cast<int>(seconds * 172.0 / 15.0); ++k) {
                p.set(ParamId::talk, k % 2 == 0 ? 1.0f : 0.0f);
                e->setParams(p);
                const auto x = play(*e, 15.0 / 172.0, 0.0, 0.2);
                out.insert(out.end(), x.begin(), x.end());
            }
            return rmsDb(out);
        };
        (void)step(4.0);
        const double stepped = step(2.0);
        INFO("engine " << mode << ": " << stepped << " dB stepped, " << still << " dB still");
        CHECK(std::abs(stepped - still) < 3.0);
    }
}

TEST_CASE("Sub Mono and Grit's shaper change without a click", "[engine]") {
    Params p = Params::defaults();
    for (float to : {0.0f, 1.0f}) {
        p.set(ParamId::subMono, 1.0f - to);
        INFO("Sub Mono to " << to);
        CHECK(clickOf(p, ParamId::subMono, to, 50.0, 0.2) < 0.002);
    }
    p.set(ParamId::grit, 0.6f);
    for (std::size_t type = 1; type < spec(ParamId::gritType).choices.size(); ++type) {
        INFO("Tube to " << spec(ParamId::gritType).choices[type]);
        CHECK(clickOf(p, ParamId::gritType, static_cast<float>(type), 220.0, 1.0) < 0.01);
    }
}

TEST_CASE("Every change of engine crosses over without a click", "[engine]") {
    for (int from = 0; from < kEngineCount; ++from)
        for (int to = 0; to < kEngineCount; ++to) {
            if (from == to)
                continue;
            Params p = Params::defaults();
            p.set(ParamId::engine, static_cast<float>(from));
            p.set(ParamId::limitOn, 0.0f); // the ceiling rounds off a loud arrival
            for (double hz : hba::core::test::sweep({110.0, 440.0})) {
                const double click = clickOf(p, ParamId::engine, static_cast<float>(to), hz, 1.0, 4);
                INFO("engine " << from << " to " << to << " at " << hz << " Hz: " << click);
                CHECK(click < (to == static_cast<int>(EngineMode::comb) ? 0.02 : 0.005)); // a string starts plucked
            }
        }
}

TEST_CASE("Air moves without a click", "[engine]") {
    for (const auto& [from, to] : {std::pair{-6.0f, 9.0f}, std::pair{9.0f, -6.0f}, std::pair{0.0f, 3.0f}}) {
        Params p = Params::defaults();
        p.set(ParamId::airDb, from);
        for (double hz : hba::core::test::sweep({440.0, 110.0, 55.0})) {
            const double click = clickOf(p, ParamId::airDb, to, hz, 1.0);
            INFO("Air " << from << " to " << to << " dB at " << hz << " Hz: " << click);
            CHECK(click < 0.003);
        }
    }
}

TEST_CASE("The spectral window lasts as long at every sample rate, and so does the latency", "[engine]") {
    for (const auto& [fs, points] :
         {std::pair{22050.0, 1024}, std::pair{44100.0, 1024}, std::pair{48000.0, 1024}, std::pair{88200.0, 2048},
          std::pair{96000.0, 2048}, std::pair{176400.0, 4096}, std::pair{192000.0, 4096}, std::pair{384000.0, 8192}}) {
        CAPTURE(fs);
        CHECK(spectralFftSize(fs) == points);
        CHECK(makeEngine(Params::defaults(), 2, fs)->latencySamples() == points + Engine::gritLatencySamples(2));
    }
}

TEST_CASE("The spectral engines play the chord's low notes as loud at every sample rate", "[engine]") {
    // Thirty sines from 80 to 800 Hz, the same at every rate, and what comes out of two bands of them.
    const auto bandsDb = [](EngineMode mode, double fs) {
        Params p = colourAlone();
        p.set(ParamId::engine, static_cast<float>(mode));
        p.set(ParamId::grit, 0.0f);
        auto e = makeEngine(p, 2, fs);
        e->holdLevelMatch(true);
        constexpr int kSines = 30;
        const int block = 512, blocks = static_cast<int>(3.0 * fs) / block;
        std::vector<float> in(block), l(block), r(block);
        struct Band {
            double lowHz, highHz, sum = 0.0;
            hba::dsp::Lr4Highpass high{};
            hba::dsp::Lr4Split low{};
        };
        std::array<Band, 2> bands{{{100.0, 190.0}, {190.0, 370.0}}};
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < block; ++i) {
                const double t = static_cast<double>(b * block + i) / fs;
                double x = 0.0;
                for (int k = 0; k < kSines; ++k)
                    x += std::sin(2.0 * std::numbers::pi * 80.0 * std::pow(10.0, k / 30.0) * t + 2.4 * k * k);
                in[static_cast<std::size_t>(i)] = static_cast<float>(0.03 * x);
            }
            e->process(in.data(), in.data(), nullptr, nullptr, l.data(), r.data(), block);
            for (auto& band : bands)
                for (float x : l) {
                    double below = 0.0, above = 0.0;
                    band.low.process(hba::dsp::butterworth(band.highHz, fs), static_cast<double>(x), below, above);
                    const double y = band.high.process(hba::dsp::butterworth(band.lowHz, fs), below);
                    band.sum += b >= blocks / 4 ? y * y : 0.0;
                }
        }
        std::array<double, 2> db{};
        for (std::size_t i = 0; i < bands.size(); ++i)
            db[i] = 10.0 * std::log10(bands[i].sum / (0.75 * blocks * block) + 1.0e-30);
        return db;
    };
    for (EngineMode mode : {EngineMode::vocoder, EngineMode::freeze}) {
        const auto at48 = bandsDb(mode, 48000.0);
        for (double fs : {44100.0, 96000.0, 192000.0}) {
            const auto db = bandsDb(mode, fs);
            INFO("engine " << static_cast<int>(mode) << " at " << fs << " Hz: 100-190 Hz " << db[0]
                           << " dB, 190-370 Hz " << db[1] << " dB; at 48 kHz " << at48[0] << " and " << at48[1]);
            CHECK(std::abs(db[0] - at48[0]) < 1.5);
            CHECK(std::abs(db[1] - at48[1]) < 1.5);
        }
    }
}

TEST_CASE("The engine's CPU at the worst case (twelve voices, sixteen partials)", "[engine][timing]") {
    for (int mode = 0; mode < kEngineCount; ++mode) {
        Params p = Params::defaults();
        p.set(ParamId::engine, static_cast<float>(mode));
        p.set(ParamId::chordSource, static_cast<float>(ChordSource::midiElseProgression));
        p.set(ParamId::partials, 16.0f);
        p.set(ParamId::spin, 1.0f);
        p.set(ParamId::talk, 1.0f);
        auto e = makeEngine(p, 4);
        for (int n = 0; n < 12; ++n)
            e->noteOn(48 + n * 2, 0.9f);
        TestSignal sig;
        const auto start = std::chrono::steady_clock::now();
        (void)render(*e, 10.0, 256, sig);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        INFO("engine " << mode << ": " << seconds * 10.0 << "% of one core");
        CHECK(seconds < 2.0); // under 20% of a core, generously: the real figure is printed with -s
        WARN("engine " << mode << " uses " << seconds * 10.0 << "% of one core at 48 kHz, 4x grit, 12 x 16 modes");
    }
}

namespace {

// Seconds from the end of `exciteSeconds` of the test signal to the last output sample above -90 dBFS, over
// `renderSeconds` of silence.
double tailAfter(Engine& e, double exciteSeconds, double renderSeconds) {
    TestSignal sig;
    (void)render(e, exciteSeconds, 256, sig);
    constexpr int kBlock = 256;
    const double quiet = std::pow(10.0, -90.0 / 20.0);
    std::array<float, kBlock> silence{}, l{}, r{};
    const long total = static_cast<long>(renderSeconds * kFs);
    long last = -1;
    for (long done = 0; done < total; done += kBlock) {
        e.process(silence.data(), silence.data(), nullptr, nullptr, l.data(), r.data(), kBlock);
        for (int i = 0; i < kBlock; ++i)
            if (std::abs(l[static_cast<std::size_t>(i)]) > quiet || std::abs(r[static_cast<std::size_t>(i)]) > quiet)
                last = done + i;
    }
    return static_cast<double>(last + 1) / kFs;
}

} // namespace

TEST_CASE("Prism Vein rings out inside the tail it reports to the host", "[engine][tail]") {
    const ModRoutes noRoutes{};
    struct Case {
        const char* name;
        EngineMode mode;
        float outputDb;
    };
    for (const Case c :
         {Case{"Lattice", EngineMode::lattice, 0.0f},
          Case{"Lattice at +12 dB out, no limit", EngineMode::lattice, 12.0f},
          Case{"Vocoder", EngineMode::vocoder, 0.0f}, Case{"Freeze engine", EngineMode::freeze, 0.0f},
          Case{"Comb", EngineMode::comb, 0.0f}, Case{"Comb at +12 dB out, no limit", EngineMode::comb, 12.0f}}) {
        Params p = Params::defaults();
        p.set(ParamId::engine, static_cast<float>(c.mode));
        p.set(ParamId::color, 1.0f);
        p.set(ParamId::decay, 3000.0f);
        p.set(ParamId::outputDb, c.outputDb);
        p.set(ParamId::limitOn, c.outputDb > 0.0f ? 0.0f : 1.0f);
        auto e = makeEngine(p);
        e->setRoutes(noRoutes);
        const double reported = e->tailSeconds(p, noRoutes);
        REQUIRE(std::isfinite(reported));
        const double measured = tailAfter(*e, 1.0, reported + 1.0);
        INFO(c.name << ": rang " << measured << " s to -90 dBFS, reported " << reported
                    << " s; lengthen Engine::tailSeconds for what rings past it");
        CHECK(measured <= reported);
    }
}

TEST_CASE("Prism Vein's tail follows Decay and its routes, and is infinite where it sounds on its own",
          "[engine][tail]") {
    const ModRoutes noRoutes{};
    Params p = Params::defaults();
    p.set(ParamId::decay, 12000.0f);
    auto e = makeEngine(p);
    const double longest = e->tailSeconds(p, noRoutes);
    INFO("Decay 12 s reports " << longest << " s: a resonance rings 1.5 Decays to -90 dB, plus the latency");
    CHECK(longest >= 1.5 * 12.0 + static_cast<double>(e->latencySamples()) / kFs);

    // Macro 1 at full moves Decay three octaves: 1500 ms reaches 12 s.
    Params routed = p;
    routed.set(ParamId::decay, 1500.0f);
    routed.set(ParamId::macro1, 0.0f);
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::macro1, ParamId::decay, 1.0f);
    INFO("a route to Decay must report the tail at the Decay it can reach");
    CHECK(e->tailSeconds(routed, routes) == Approx(longest));
    CHECK(e->tailSeconds(routed, noRoutes) < longest);

    Params comb = p;
    comb.set(ParamId::engine, static_cast<float>(EngineMode::comb));
    INFO("the Comb rings out within its Decay (and its slowest mode's last moment past it): its tail is finite");
    CHECK(std::isfinite(e->tailSeconds(comb, noRoutes)));
    CHECK(e->tailSeconds(comb, noRoutes) >= longest);

    for (const auto& [name, id, value] :
         {std::tuple{"Freeze", ParamId::freeze, 1.0f}, std::tuple{"the demo loop", ParamId::demo, 1.0f}}) {
        Params q = Params::defaults();
        q.set(id, value);
        INFO(name << " must report an infinite tail");
        CHECK(std::isinf(e->tailSeconds(q, noRoutes)));
    }
}

TEST_CASE("A low Comb note's harmonics ring out within its Decay, so its tail is finite", "[engine][tail]") {
    // A 41.2 Hz note at Decay 1.2 s with no damping, where the old loop's upper harmonics grew: past Decay and the
    // slowest mode's margin it is 60 dB down, and it never rises past its start.
    CombTable one;
    one.count = 1;
    one.voice[0].loop = combLoop(41.2, 1.2, 0.0, kFs);
    one.voice[0].gainL = one.voice[0].gainR = 1.0;
    auto bank = std::make_unique<CombBank>();
    bank->prepare(kFs);
    bank->set(one, 1.0, 1);
    double start = 0.0, later = 0.0, after = 0.0;
    const auto settled = static_cast<long>((1.2 + kCombUnderNoteSeconds) * kFs);
    const long total = static_cast<long>(10.5 * kFs);
    for (long n = 0; n < total; ++n) {
        double l = 0.0, r = 0.0;
        bank->process(n == 0 ? 0.1 : 0.0, l, r);
        if (n < static_cast<long>(0.5 * kFs))
            start = std::max(start, std::abs(l));
        else
            later = std::max(later, std::abs(l));
        if (n >= settled)
            after = std::max(after, std::abs(l));
    }
    INFO("a 41.2 Hz Comb note at Decay 1.2 s peaks " << start << ", then at most " << later << ", and " << after
                                                     << " past " << 1.2 + kCombUnderNoteSeconds << " s");
    CHECK(later <= start);
    CHECK(after <= 1.0e-3 * start);
}

TEST_CASE("Sidechain decay and Comb tame envelope are sample-rate invariant across 48 kHz and 96 kHz", "[engine]") {
    const auto measureScDecay = [](double sr) {
        Params p = Params::defaults();
        p.set(ParamId::latencyMode, static_cast<float>(LatencyMode::zero));
        auto e = std::make_unique<Engine>();
        e->setParams(p);
        e->setRoutes(ModRoutes{});
        e->prepare(sr, 512, 1);

        // Charge sidechainRms_ for 100 ms, then disconnect sidechain for 30 ms.
        // Both durations are exact multiples of kControlStride (32) at 48 kHz and 96 kHz.
        const int chargeN = static_cast<int>(std::lround(0.100 * sr));
        const int decayN = static_cast<int>(std::lround(0.030 * sr));
        std::vector<float> zero(static_cast<std::size_t>(std::max(chargeN, decayN)), 0.0f);
        std::vector<float> sc(static_cast<std::size_t>(chargeN), 0.5f);
        std::vector<float> outL(zero.size(), 0.0f), outR(zero.size(), 0.0f);

        e->process(zero.data(), zero.data(), sc.data(), sc.data(), outL.data(), outR.data(), chargeN);
        e->process(zero.data(), zero.data(), nullptr, nullptr, outL.data(), outR.data(), decayN);

        // One sample with a connected silent sidechain triggers updateControl() at i == 0 before
        // sidechainRms_ is stepped, publishing the decayed sidechain source level.
        float z = 0.0f, oL = 0.0f, oR = 0.0f;
        e->process(&z, &z, &z, &z, &oL, &oR, 1);
        return e->telemetry().source[static_cast<std::size_t>(ModSource::sidechain)];
    };

    const float sc48 = measureScDecay(48000.0);
    const float sc96 = measureScDecay(96000.0);
    REQUIRE(sc48 > 0.2f);
    REQUIRE(sc48 < 0.9f);
    CHECK(sc96 == Approx(sc48).margin(0.02f));

    const auto measureCombTame = [](double sr) {
        Params p = Params::defaults();
        p.set(ParamId::engine, static_cast<float>(EngineMode::comb));
        p.set(ParamId::latencyMode, static_cast<float>(LatencyMode::zero));
        p.set(ParamId::color, 1.0f);
        p.set(ParamId::tame, 1.0f);
        p.set(ParamId::decay, 1000.0f);
        auto e = std::make_unique<Engine>();
        e->setParams(p);
        e->setRoutes(ModRoutes{});
        e->prepare(sr, 512, 1);

        // Excite Comb for 10 ms (~1 combEnv_ time constant) with a deterministic 440 Hz tone.
        const int n = static_cast<int>(std::lround(0.010 * sr));
        std::vector<float> in(static_cast<std::size_t>(n)), outL(in.size()), outR(in.size());
        for (int i = 0; i < n; ++i)
            in[static_cast<std::size_t>(i)] =
                static_cast<float>(0.6 * std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / sr));
        e->process(in.data(), in.data(), nullptr, nullptr, outL.data(), outR.data(), n);
        float z = 0.0f, oL = 0.0f, oR = 0.0f;
        e->process(&z, &z, nullptr, nullptr, &oL, &oR, 1);
        float peakCut = 0.0f;
        for (const float db : e->telemetry().tameDb)
            peakCut = std::max(peakCut, db);
        return peakCut;
    };

    const float tame48 = measureCombTame(48000.0);
    const float tame96 = measureCombTame(96000.0);
    REQUIRE(tame48 > 0.2f);
    CHECK(tame96 == Approx(tame48).margin(0.5f));
}

TEST_CASE("MPE keeps two unison strings separate through a bend, lift and pedal", "[mpe]") {
    Params p;
    p.set(ParamId::glideMs, 0.0f);
    p.set(ParamId::detune, 0.0f);
    auto e = makeEngine(p);
    TestSignal sig;
    auto& fingers = e->members();
    fingers.noteOn(2, 60, 0.8f);
    fingers.noteOn(16, 60, 0.8f);
    render(*e, 0.1, 127, sig);
    const auto start = e->telemetry();
    REQUIRE(start.midiChord);
    REQUIRE(start.voiceCount == 2);
    REQUIRE(start.voiceHz[0] == start.voiceHz[1]);
    fingers.bend(16, 12);
    fingers.pressure(16, 1.0f);
    fingers.slide(16, 0.6f);
    fingers.sustain(1, true);
    fingers.noteOff(16, 60);
    fingers.bend(16, 0);
    render(*e, 0.15, 127, sig);
    REQUIRE(e->telemetry().voiceHz[0] == start.voiceHz[0]);
    REQUIRE(e->telemetry().voiceHz[1] == Approx(2.0f * start.voiceHz[1]).epsilon(0.001));
    fingers.noteOff(2, 60, 1);
    fingers.sustain(1, false);
    render(*e, 0.5, 127, sig);
    REQUIRE_FALSE(e->telemetry().midiChord);
}

TEST_CASE("Pressure catches only its own string and slide can pick out an overtone", "[mpe]") {
    Voices v;
    v.count = 2;
    v.voice[0].hz = 220;
    v.voice[1].hz = 330;
    LatticeShape s;
    s.partials = 12;
    s.decayMs = 400;
    ModeTable a, b;
    buildModes(v, s, kFs, a);
    v.voice[1].pressure = 1.0;
    v.voice[1].slide = 1.0;
    buildModes(v, s, kFs, b);
    for (std::size_t i = 0; i < kMaxPartials; ++i) {
        REQUIRE(b.mode[i].k == a.mode[i].k);
        REQUIRE(b.mode[i].gainL == a.mode[i].gainL);
    }
    REQUIRE(b.mode[kMaxPartials].k < 0.01 * a.mode[kMaxPartials].k);
    REQUIRE(b.mode[kMaxPartials].kOut == a.mode[kMaxPartials].kOut);
    REQUIRE(b.mode[kMaxPartials + 7].gainL > 2.0 * a.mode[kMaxPartials + 7].gainL);
    REQUIRE(b.mode[kMaxPartials].gainL < a.mode[kMaxPartials].gainL);
}

TEST_CASE("MPE hold changes chord on a new phrase and the display drops lifted strings", "[mpe]") {
    Params p;
    p.set(ParamId::hold, 1.0f);
    auto e = makeEngine(p);
    TestSignal sig;
    auto& f = e->members();
    f.noteOn(2, 60, 1);
    f.noteOn(3, 67, 1);
    render(*e, 0.1, 61, sig);
    f.noteOff(2, 60);
    f.noteOff(3, 67);
    render(*e, 0.45, 61, sig);
    REQUIRE(e->telemetry().voiceCount == 2);
    f.noteOn(15, 57, 1);
    render(*e, 0.1, 61, sig);
    REQUIRE(e->telemetry().voiceCount == 1);
    f.noteOn(16, 62, 1);
    render(*e, 0.1, 61, sig);
    const float hz = e->telemetry().voiceHz[1];
    p.set(ParamId::hold, 0.0f);
    e->setParams(p);
    f.noteOff(15, 57, 1);
    render(*e, 0.1, 61, sig);
    REQUIRE(e->telemetry().voiceCount == 1);
    REQUIRE(e->telemetry().voiceHz[0] == hz);
    f.panic(16);
    render(*e, 0.1, 61, sig);
    REQUIRE_FALSE(e->telemetry().midiChord);
}

TEST_CASE("A ringing MPE string keeps the same gain whichever finger lifts first", "[mpe]") {
    Params p;
    p.set(ParamId::detune, 0.0f);
    const auto gains = [&](int lift, double elapsed) {
        auto e = makeEngine(p);
        TestSignal sig;
        auto& f = e->members();
        f.noteOn(2, 60, 1);
        f.noteOn(3, 60, 1);
        render(*e, 0.18, 64, sig);
        f.noteOff(lift, 60, 1);
        render(*e, elapsed, 64, sig);
        Voices strings;
        const auto& t = e->telemetry();
        strings.voice = t.playedVoices;
        // Reproduce the bank's string indices, including a silent slot before the survivor.
        if (t.voiceCount == 1 && lift == 2) {
            strings.voice[1] = strings.voice[0];
            strings.voice[0].level = 0.0;
        }
        strings.count = t.voiceCount == 1 && lift == 3 ? 1 : 2;
        const auto survivor = lift == 2 ? 1u : 0u;
        LatticeShape shape;
        shape.width = 0;
        ModeTable modes;
        CombTable combs;
        buildModes(strings, shape, kFs, modes);
        buildCombs(strings, shape, kFs, combs);
        return std::array{modes.mode[survivor * kMaxPartials].gainL, combs.voice[survivor].gainL};
    };
    const auto start = gains(2, 0.001);
    const auto end = gains(2, 0.09);
    const auto alternate = gains(3, 0.09);
    for (std::size_t i = 0; i < start.size(); ++i) {
        CHECK(end[i] == Approx(alternate[i]));
        CHECK(end[i] > 1.2 * start[i]);
    }
}

TEST_CASE("Default Progression mode keeps the preset chord when MIDI notes pass through", "[engine][midi]") {
    Params p = Params::defaults();
    REQUIRE(p.choice(ParamId::chordSource) == static_cast<int>(ChordSource::progression));
    auto e = makeEngine(p);
    TestSignal sig;
    e->noteOn(61, 0.9f);
    (void)render(*e, 0.1, 256, sig);
    const auto& t = e->telemetry();
    CHECK_FALSE(t.midiChord);
    CHECK(t.chord == defaultChords()[0]);
}
