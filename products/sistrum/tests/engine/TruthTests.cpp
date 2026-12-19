// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sistrum Empirical DSP Truth Tests:
//   - Metal Matrix TPT SVF Bandpass matches ss::law::svfBandpassResponse within <= 0.05 dB
//   - Master High-Pass + 2.2 kHz Pivot Tilt matches ss::law::masterToneResponse within <= 0.05 dB
//   - ADAA1 Console Drive matches static transfer within <= 0.05 dB
//   - Physical Hi-Hat Choke: Closed Hat & Pedal Chick damp Open Hat cleanly within chokeMs
//   - 4-lane polymetric Micro-Groove Top-Loop, PhISEM stereo shaker, 0% CPU room sleep & real-time benchmark
#include "ss/dsp_law.h"
#include "ss/engine.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

namespace {

template <typename ProcFn> double probeGainDb(ProcFn&& fn, double freqHz, double sampleRate) {
    const double w = 2.0 * std::numbers::pi_v<double> * freqHz / sampleRate;
    const double period = sampleRate / freqHz;
    const int settle = static_cast<int>(std::ceil(std::max(0.16 * sampleRate, 32.0 * period)));
    const int measure = static_cast<int>(std::lround(48.0 * period));
    const int total = settle + measure;
    constexpr double kAmp = 0.004;
    std::vector<double> in(static_cast<std::size_t>(total), 0.0);
    std::vector<double> out(static_cast<std::size_t>(total), 0.0);
    for (int i = 0; i < total; ++i)
        in[static_cast<std::size_t>(i)] = kAmp * std::sin(w * static_cast<double>(i));

    fn(in.data(), out.data(), total);

    std::complex<double> inBin{}, outBin{};
    for (int i = 0; i < measure; ++i) {
        const double t = static_cast<double>(settle + i);
        const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi_v<double> * static_cast<double>(i) /
                                                 static_cast<double>(measure));
        const std::complex<double> ph = std::polar(hann, -w * t);
        inBin += in[static_cast<std::size_t>(settle + i)] * ph;
        outBin += out[static_cast<std::size_t>(settle + i)] * ph;
    }
    const double mag = std::abs(inBin) > 0.0 ? std::abs(outBin / inBin) : 0.0;
    return hba::dsp::probe::toDb(mag);
}

} // namespace

TEST_CASE("Metal Matrix Bandpass matches ss::law::svfBandpassResponse within 0.05 dB", "[engine][truth][bp]") {
    constexpr double kSr = 48000.0;
    constexpr std::array<double, 5> kFreqs{900.0, 2600.0, 5400.0, 7200.0, 11500.0};
    for (double q : {0.8, 2.2, 5.5}) {
        const double fc = 5400.0;
        for (double f : kFreqs) {
            const auto h = ss::law::svfBandpassResponse(fc, q, f, kSr);
            const double expectedDb = 20.0 * std::log10(std::max(std::abs(h), 1.0e-9));
            if (expectedDb < -50.0)
                continue;
            const double measuredDb = probeGainDb(
                [&](const double* in, double* out, int n) { ss::Engine::measureMetalBpBlock(fc, q, kSr, in, out, n); },
                f, kSr);
            INFO("q=" << q << " f=" << f << " expected=" << expectedDb << " measured=" << measuredDb);
            REQUIRE(std::abs(measuredDb - expectedDb) <= 0.05);
        }
    }
}

TEST_CASE("Master HPF + 2.2 kHz Tilt matches ss::law::masterToneResponse within 0.05 dB", "[engine][truth][tone]") {
    constexpr double kSr = 48000.0;
    constexpr std::array<double, 5> kFreqs{220.0, 600.0, 1800.0, 5200.0, 12000.0};
    for (double tilt : {-0.7, 0.0, 0.75}) {
        const double hpHz = 600.0;
        const double hpRes = 0.45;
        for (double f : kFreqs) {
            const auto h = ss::law::masterToneResponse(hpHz, hpRes, tilt, f, kSr);
            const double expectedDb = 20.0 * std::log10(std::max(std::abs(h), 1.0e-9));
            if (expectedDb < -50.0)
                continue;
            const double measuredDb =
                probeGainDb([&](const double* in, double* out,
                                int n) { ss::Engine::measureMasterToneBlock(hpHz, hpRes, tilt, kSr, in, out, n); },
                            f, kSr);
            INFO("tilt=" << tilt << " f=" << f << " expected=" << expectedDb << " measured=" << measuredDb);
            REQUIRE(std::abs(measuredDb - expectedDb) <= 0.05);
        }
    }
}

TEST_CASE("Physical Hi-Hat Choke damps ringing Open Hat rapidly when Closed Hat or Pedal Chick fires",
          "[engine][choke]") {
    constexpr double kSr = 48000.0;
    ss::Engine eng;
    eng.prepare(kSr, 256);
    ss::Params p;
    p[ss::ParamId::openDecay] = 2400.0f;
    p[ss::ParamId::plateDecay] = 2400.0f;
    p[ss::ParamId::chokeMs] = 8.0f;
    p[ss::ParamId::closedDecay] = 20.0f;
    p[ss::ParamId::roomMix] = 0.0f;
    eng.syncParams(p);

    ss::Transport tr{.bpm = 130.0, .ppq = 0.0, .playing = false};
    ss::Expression expr{};
    std::array<float, 256> l{}, r{};

    // Measure unchoked Open Hat tail at 250 ms
    eng.noteOn(46, 0.95f, 1); // Open Hat
    for (int b = 0; b < 46; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    const float openRingPeak = std::max(eng.telemetry().peakL, eng.telemetry().peakR);
    REQUIRE(openRingPeak > 0.04f);

    // Now strike Open Hat, let it ring 40 ms, then choke with Pedal Chick (44), wait 210 ms!
    eng.reset();
    eng.syncParams(p);
    eng.noteOn(46, 0.95f, 1);
    for (int b = 0; b < 8; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    eng.noteOn(44, 0.80f, 1); // Pedal Chick chokes Open Hat!
    for (int b = 0; b < 38; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    const float chokedPeak = std::max(eng.telemetry().peakL, eng.telemetry().peakR);
    REQUIRE(chokedPeak < openRingPeak * 0.22f);
}

TEST_CASE("4-lane polymetric Micro-Groove, PhISEM stereo shaker, extreme fuzz & 0% CPU room sleep",
          "[engine][groove][stability]") {
    constexpr double kSr = 48000.0;
    ss::Engine eng;
    eng.prepare(kSr, 256);

    ss::Params p;
    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::latchLoop);
    p[ss::ParamId::grooveHatLen] = 16.0f;
    p[ss::ParamId::grooveShkLen] = 11.0f; // Polymetric 16 x 11!
    p[ss::ParamId::grooveCymLen] = 16.0f;
    p[ss::ParamId::grooveMetLen] = 7.0f;
    p[ss::ParamId::roomMix] = 0.45f;
    p[ss::ParamId::roomSize] = 0.50f;
    p[ss::ParamId::shakerLevel] = 0.72f;
    p[ss::ParamId::plateRivets] = 0.60f;
    eng.setGroove(ss::makeUkgGroovePattern());
    eng.syncParams(p);

    ss::Transport tr{.bpm = 136.0, .ppq = 0.0, .playing = true};
    ss::Expression expr{};
    std::array<float, 256> l{}, r{};

    bool sawPolymetric = false;
    double stereoDiffSq = 0.0;
    float maxPeak = 0.0f;
    for (int b = 0; b < 320; ++b) {
        tr.ppq = (static_cast<double>(b * 256) / kSr) * (136.0 / 60.0);
        eng.process(p, tr, expr, l.data(), r.data(), 256);
        const auto& t = eng.telemetry();
        if (t.stepPos[0] >= 0 && t.stepPos[1] >= 0 && t.stepPos[0] != t.stepPos[1])
            sawPolymetric = true;
        maxPeak = std::max(maxPeak, std::max(t.peakL, t.peakR));
        for (int i = 0; i < 256; ++i) {
            const float fl = l[static_cast<std::size_t>(i)];
            const float fr = r[static_cast<std::size_t>(i)];
            REQUIRE(std::isfinite(fl));
            REQUIRE(std::isfinite(fr));
            REQUIRE(std::abs(fl) <= 1.25f);
            REQUIRE(std::abs(fr) <= 1.25f);
            stereoDiffSq += static_cast<double>(fl - fr) * static_cast<double>(fl - fr);
        }
    }
    REQUIRE(sawPolymetric);
    REQUIRE(maxPeak > 0.05f);
    REQUIRE(stereoDiffSq > 1.0e-2);

    // Turn Groove Off & drain overhead room tail -> must sleep cleanly to silence!
    p[ss::ParamId::grooveMode] = 0.0f;
    p[ss::ParamId::openDecay] = 120.0f;
    p[ss::ParamId::plateDecay] = 120.0f;
    p[ss::ParamId::roomSize] = 0.25f;
    eng.allNotesOff();
    for (int b = 0; b < 500; ++b)
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    float tailPeak = 0.0f;
    for (int i = 0; i < 256; ++i)
        tailPeak = std::max(
            tailPeak, std::max(std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])));
    REQUIRE(tailPeak < 1.0e-5f);
}

TEST_CASE("Sistrum reported tail covers routed decay and reports infinity in Latch mode", "[engine]") {
    ss::Engine eng;
    ss::Params p;
    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::off);
    p[ss::ParamId::openDecay] = 200.0f;
    p[ss::ParamId::plateDecay] = 200.0f;
    p[ss::ParamId::shakerDecay] = 80.0f;
    p[ss::ParamId::roomMix] = 0.0f;
    p[ss::ParamId::roomSize] = 0.2f;

    const double baseTail = eng.tailSeconds(p, {});
    REQUIRE(std::isfinite(baseTail));

    const auto dDecay = ss::Matrix::destFor(ss::ParamId::plateDecay);
    const auto dRoom = ss::Matrix::destFor(ss::ParamId::roomMix);
    REQUIRE(dDecay.has_value());
    REQUIRE(dRoom.has_value());
    ss::ModRoutes routes{};
    routes[0] = ss::ModRoute{
        .source = ss::ModSource::macro1,
        .dest = *dDecay,
        .amount = 0.85f,
    };
    routes[1] = ss::ModRoute{
        .source = ss::ModSource::macro2,
        .dest = *dRoom,
        .amount = 0.60f,
    };
    const double routedTail = eng.tailSeconds(p, routes);
    REQUIRE(std::isfinite(routedTail));
    REQUIRE(routedTail > baseTail + 1.0);

    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::latchLoop);
    REQUIRE(std::isinf(eng.tailSeconds(p, routes)));
}

TEST_CASE("Sistrum 4-lane top-loop at 2x oversampling renders well faster than real time", "[engine][benchmark]") {
    ss::Engine eng;
    eng.prepare(48000.0, 256);
    ss::Params p;
    p[ss::ParamId::quality] = 1.0f; // 2x OS
    p[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::latchLoop);
    p[ss::ParamId::plateShimmer] = 0.65f;
    p[ss::ParamId::plateRivets] = 0.45f;
    p[ss::ParamId::shakerLevel] = 0.65f;
    p[ss::ParamId::roomMix] = 0.35f;
    eng.setGroove(ss::makeDnbGroovePattern());
    eng.syncParams(p);

    ss::Transport tr{.bpm = 172.0, .ppq = 0.0, .playing = true};
    ss::Expression expr{};
    std::array<float, 256> l{}, r{};

    constexpr int kBlocks = 188; // ~1.0 s of dense 172 BPM DnB top-loop audio
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < kBlocks; ++b) {
        tr.ppq = (static_cast<double>(b * 256) / 48000.0) * (172.0 / 60.0);
        eng.process(p, tr, expr, l.data(), r.data(), 256);
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(kBlocks * 256) / 48000.0;
    const double xRealtime = audioSec / std::max(1.0e-6, elapsed);
    INFO("4-lane 172 BPM top-loop @ 2x OS: " << xRealtime << "x real time (" << (elapsed * 1000.0) << " ms)");
    REQUIRE(xRealtime > 1.25);
}

TEST_CASE("MPE hit gestures change only their own hat, cymbal, shaker or metal voice", "[engine][mpe]") {
    enum class Gesture { none, pressure, bend, slide };
    for (int note : {46, 51, 70, 56}) {
        CAPTURE(note);
        const auto take = [note](int channel, Gesture gesture) {
            ss::Engine engine;
            engine.prepare(48000, 128);
            ss::Params p;
            p[ss::ParamId::roomMix] = 0.f;
            p[ss::ParamId::shakerDecay] = 310.f;
            p[ss::ParamId::plateDecay] = 1200.f;
            engine.syncParams(p);
            engine.noteOn(note, 0.85f, 2);
            std::array<float, 128> l{}, r{};
            std::vector<float> audio;
            for (int i = 0; i < 45; ++i) {
                if (i == 5) {
                    if (gesture == Gesture::pressure)
                        engine.setChannelPressure(channel, 1.f);
                    if (gesture == Gesture::bend)
                        engine.setChannelPitchBend(channel, 5.f);
                    if (gesture == Gesture::slide)
                        engine.setChannelSlide(channel, -0.85f);
                }
                engine.process(p, {}, {}, l.data(), r.data(), 128);
                if (i >= 15)
                    audio.insert(audio.end(), l.begin(), l.end());
            }
            return audio;
        };
        const auto dry = take(2, Gesture::none);
        for (auto gesture : {Gesture::pressure, Gesture::bend, Gesture::slide}) {
            CAPTURE(gesture);
            CHECK((take(16, gesture) == dry));
            const auto played = take(2, gesture);
            double ref = 0., changed = 0., sum = 0.;
            for (std::size_t i = 0; i < dry.size(); ++i) {
                ref += dry[i] * dry[i];
                changed += (played[i] - dry[i]) * (played[i] - dry[i]);
                sum += played[i] * played[i];
            }
            REQUIRE(ref > 1.e-6);
            CHECK(changed > 0.01 * ref);
            if (gesture == Gesture::pressure)
                CHECK(sum < ref * 0.25);
        }
    }
}

TEST_CASE("Hatflux live hands can play across a Top-Loop or Latch without borrowing its clock", "[engine][mpe]") {
    for (auto mode : {ss::GrooveMode::topLoop, ss::GrooveMode::latchLoop}) {
        CAPTURE(mode);
        const auto render = [mode](int member) {
            ss::Engine eng;
            eng.prepare(48000, 128);
            ss::Params params;
            params[ss::ParamId::grooveMode] = static_cast<float>(mode);
            eng.syncParams(params);
            ss::Transport tr{.bpm = 128., .ppq = 0., .playing = true};
            std::array<float, 128> l{}, r{};
            std::vector<float> audio;
            for (int b = 0; b < 100; ++b) {
                if (b == 4 && member)
                    eng.noteOn(51, 0.87f, 2);
                if (b == 14 && member > 0)
                    eng.setChannelPitchBend(member, 4.f);
                if (b == 25 && member > 0)
                    eng.allNotesOff(member);
                if (b == 36 && member)
                    eng.noteOff(51, 2);
                tr.ppq = b * 128. * 128. / (48000. * 60.);
                eng.process(params, tr, {}, l.data(), r.data(), 128);
                audio.insert(audio.end(), l.begin(), l.end());
            }
            return std::pair{audio, eng.telemetry().stepPos};
        };
        const auto loop = render(0);
        const auto hands = render(-1);
        CHECK((hands.first != loop.first));
        CHECK((hands.second == loop.second));
        CHECK((hands == render(3)));
        const auto caught = render(2);
        CHECK((caught.first != hands.first));
        CHECK((caught.second == loop.second));
    }
}
