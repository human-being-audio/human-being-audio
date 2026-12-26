// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical DSP truth tests, PictureTruthTests (<= 0.05 dB against hba::dsp::probe), RTSan [engine] checks,
// and real-time throughput benchmark for HBA-3X12.
#include "hx/engine.h"
#include "hx/filter_law.h"
#include "hx/preset.h"
#include "hx/shaper_law.h"
#include "hx/spectrum.h"
#include "hx/vowel.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>
#include <vector>

TEST_CASE("All 10 filter topologies match analytical response within 0.05 dB across spectrum", "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 4096;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    // Small-signal linear regime impulse (-40 dB) so saturators stay strictly linear.
    impulse[0] = 0.01;

    constexpr std::array<double, 8> kTestHz{80.0, 220.0, 550.0, 1200.0, 2400.0, 5200.0, 9600.0, 15000.0};

    for (int m = 0; m < hx::kFilt1ModelCount; ++m) {
        const auto model = static_cast<hx::FilterModel>(m);
        const hx::FilterSpec f1{model, 1400.0, 0.42, 0.35, true};
        const hx::FilterSpec f2{hx::FilterModel::bypass, 8000.0, 0.0, 0.0, true};
        hx::Engine::measureFilterBlock(f1, f2, hx::FilterRouting::series, 0.0, kSr, impulse.data(), out.data(), kLen);

        for (double hz : kTestHz) {
            const auto measured =
                hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
            const double measDb = hba::dsp::probe::toDb(std::abs(measured));
            const double predDb = hx::filterMagnitudeDb(f1, hz, kSr);
            if (predDb < -55.0)
                continue;
            INFO("Model=" << hx::choices::filt1Model[static_cast<std::size_t>(m)] << " hz=" << hz << " meas=" << measDb
                          << " pred=" << predDb);
            CHECK(std::abs(measDb - predDb) <= 0.05);
        }
    }
}

TEST_CASE("The filters said to ignore Shape are the ones it leaves alone", "[truth]") {
    std::vector<double> impulse(512, 0.0);
    impulse[0] = 0.5;
    for (int m = 0; m < static_cast<int>(hx::FilterModel::count); ++m) {
        const auto model = static_cast<hx::FilterModel>(m);
        const auto played = [&](double shape) {
            std::vector<double> out(impulse.size());
            hx::Engine::measureFilterBlock({model, 1400.0, 0.42, shape, true},
                                           {hx::FilterModel::bypass, 8000.0, 0.0, 0.0, true}, hx::FilterRouting::series,
                                           0.0, 48000.0, impulse.data(), out.data(), static_cast<int>(out.size()));
            return out;
        };
        INFO("model " << m);
        CHECK((played(0.0) != played(1.0)) == filterHasShape(model));
    }
}

TEST_CASE("Dual-filter routings (Series, Parallel, Split, Cross-FB) match analytical response within 0.05 dB",
          "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 4096;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    impulse[0] = 0.01;

    const hx::FilterSpec f1{hx::FilterModel::compLp24, 2200.0, 0.35, 0.3, true};
    const hx::FilterSpec f2{hx::FilterModel::morph12, 950.0, 0.30, 0.5, true};
    constexpr std::array<double, 6> kTestHz{120.0, 420.0, 950.0, 2200.0, 5000.0, 10000.0};

    for (int r = 0; r < static_cast<int>(hx::FilterRouting::count); ++r) {
        const auto routing = static_cast<hx::FilterRouting>(r);
        const double bal = (routing == hx::FilterRouting::crossFb) ? 0.55 : 0.25;
        hx::Engine::measureFilterBlock(f1, f2, routing, bal, kSr, impulse.data(), out.data(), kLen);
        for (double hz : kTestHz) {
            const auto measured =
                hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
            const double measDb = hba::dsp::probe::toDb(std::abs(measured));
            const double predDb = hx::dualFilterMagnitudeDb(f1, f2, routing, bal, hz, kSr);
            if (predDb < -55.0)
                continue;
            INFO("Routing=" << hx::choices::filtRouting[static_cast<std::size_t>(r)] << " hz=" << hz
                            << " meas=" << measDb << " pred=" << predDb);
            CHECK(std::abs(measDb - predDb) <= 0.05);
        }
    }
}

TEST_CASE("All 5 ADAA1 shaper transfer curves match static display curve at low frequency", "[truth]") {
    constexpr int kN = 1024;
    std::vector<double> ramp(kN);
    std::vector<double> out(kN);
    for (int i = 0; i < kN; ++i)
        ramp[static_cast<std::size_t>(i)] = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kN - 1);

    for (int m = 0; m < static_cast<int>(hx::DriveMode::count); ++m) {
        const auto mode = static_cast<hx::DriveMode>(m);
        hx::Engine::measureShaperBlock(mode, 0.72, ramp.data(), out.data(), kN);
        for (int i = 4; i < kN - 4; i += 16) {
            const double xMid = 0.5 * (ramp[static_cast<std::size_t>(i)] + ramp[static_cast<std::size_t>(i - 1)]);
            const double pred = hx::evalShaperTransfer(mode, 0.72, xMid);
            CHECK(out[static_cast<std::size_t>(i)] == Catch::Approx(pred).margin(0.004));
        }
    }
}

TEST_CASE("Four voices and the output effects produce finite stereo audio", "[engine]") {
    hx::Engine engine;
    engine.prepare(48000.0, 256);
    hx::Params params;
    params[hx::ParamId::quality] = 1.0f; // 2x oversampling

    params[hx::ParamId::filt1Model] = 0.0f; // Sine LP 24
    params[hx::ParamId::filt2Model] = 4.0f; // Morph 12
    params[hx::ParamId::chorusMix] = 0.35f;
    params[hx::ParamId::phaserMix] = 0.25f;
    params[hx::ParamId::echoMix] = 0.25f;

    hx::Transport tr{128.0, 0.0, true};
    hx::Expression expr{};

    std::array<float, 256> outL{};
    std::array<float, 256> outR{};

    // Trigger 4-note chord
    for (int n : {53, 56, 60, 67})
        engine.noteOn(n, 0.85f, 1);

    double energy = 0.0;
    double diffEnergy = 0.0;
    for (int b = 0; b < 40; ++b) {
        tr.ppq = static_cast<double>(b * 256) / 48000.0 * (128.0 / 60.0);
        if (b == 24) {
            for (int n : {53, 56, 60, 67})
                engine.noteOff(n, 1);
        }
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
            energy += static_cast<double>(outL[static_cast<std::size_t>(i)] * outL[static_cast<std::size_t>(i)]);
            const double d = static_cast<double>(outL[static_cast<std::size_t>(i)] - outR[static_cast<std::size_t>(i)]);
            diffEnergy += d * d;
        }
    }
    CHECK(energy > 1.0);
    CHECK(diffEnergy > 0.05); // True stereo spread from Harmonic pairs and ensemble
    CHECK(engine.tailSeconds(params, hx::defaultRoutes()) > 0.3);
}

TEST_CASE("The three beat rates meet at bar boundaries and run monotonically through Shear", "[engine]") {
    for (const double rate : {0., 2., 5., 8., 16.}) {
        for (const double shear : {-1., -0.1, 0., 0.8, 1.}) {
            double turns = 0.0;
            double prev = 0.0;
            for (int sample = 1; sample <= 1000; ++sample) {
                const double phase = hx::beatPhase(0.001 * sample, rate, shear);
                turns += hba::dsp::frac(phase - prev);
                prev = phase;
            }
            CHECK(prev == 0.);
            CHECK(turns == Catch::Approx(rate).margin(1.e-7));
        }
    }
}

TEST_CASE("Transport seeks reset the relative phases in changing meter", "[engine]") {
    hx::Engine engine;
    engine.prepare(48000, 240);
    engine.setRoutes({});
    hx::Params params;
    params[hx::ParamId::shear] = 0;
    engine.noteOn(48, 1.0f);
    std::array<float, 240> left{}, right{};
    for (const double start : {0., 7., -3.5, 124.0}) {
        for (const double quarters : {3.0, 3.5, 4.0}) {
            const hx::Transport tr{120., start + 0.25 * quarters - 0.01, true, quarters, start};
            engine.process(params, tr, {}, left.data(), right.data(), 240);
            const auto& t = engine.telemetry();
            CHECK(t.barPhase == Catch::Approx(0.25).margin(0.00001));
            CHECK(t.beatPhases[0] == Catch::Approx(0.5).margin(0.00001));
            CHECK(t.beatPhases[1] == Catch::Approx(0.25).margin(0.00001));
            CHECK(std::abs(std::remainder(t.beatPhases[2], 1.0)) < 0.00001);
        }
    }
}

TEST_CASE("Polyphonic clocks create exact independent sidebands while preserving the first two harmonics", "[engine]") {
    constexpr int samples = 48000;
    for (int note : {45, 57}) {
        hx::Engine engine;
        engine.prepare(samples, 128);
        engine.setRoutes({});
        hx::Params params;
        using enum hx::ParamId;
        for (auto p :
             {shear, oscBLevel, width, subLevel, filt1Res, filt2Model, driveMode, chorusMix, phaserMix, echoMix, limit})
            params[p] = 0.0f;
        params[oscALevel] = 0.1f;
        params[oscAShape] = 1.f / 3;
        params[ampAttack] = 1;
        params[ampSustain] = 1;
        params[filt1Cutoff] = 18000;
        params[filt1Model] = static_cast<float>(hx::FilterModel::edgeLp24);
        params[filt1EnvAmt] = 0;
        params[filt1KeyTrack] = 0;
        params[velToFilt] = 0;
        engine.noteOn(note, 1);
        std::vector<float> left(samples), right(samples);
        for (int s = -4864; s < samples; s += 128) {
            const int pos = std::max(0, s);
            const int size = s < 0 ? std::min(128, -s) : std::min(128, samples - pos);
            engine.process(params, {240., static_cast<double>(s) / 12000, true}, {}, left.data() + pos,
                           right.data() + pos, size);
        }
        auto tone = [&](double hz) { return std::abs(hba::dsp::probe::spectrumAt(left.data(), samples, hz, samples)); };
        const double fundamental = note == 45 ? 110 : 220;
        for (int h : {1, 2, 3, 7, 8, 20, 21, 37, 65}) {
            const double hz = fundamental * h;
            const double carrier = tone(hz);
            CAPTURE(note, h, carrier);
            REQUIRE(carrier > 0.01);
            for (int delta : {2, 5, 8}) {
                const double ratio = tone(hz + delta) / carrier;
                if (delta == (h < 3 ? 0 : h <= 7 ? 2 : h <= 20 ? 5 : 8))
                    CHECK(ratio == Catch::Approx(1.0).margin(0.01));
                else
                    CHECK(ratio < 0.01);
            }
        }
    }
}

TEST_CASE("Morph 12 and BP 24 stay strictly passive and finite at extreme resonance and drive", "[engine]") {
    constexpr double kSr = 96000.0;
    constexpr int kN = 4096;
    std::vector<double> in(kN, 0.0);
    std::vector<double> out(kN, 0.0);
    for (int i = 0; i < kN / 2; ++i)
        in[static_cast<std::size_t>(i)] = 0.8 * std::sin(hx::kTwoPi * 5000.0 * static_cast<double>(i) / kSr);

    for (hx::FilterModel model : {hx::FilterModel::morph12, hx::FilterModel::bp24}) {
        for (double fc : {5000.0, 15000.0}) {
            const hx::FilterSpec f1{model, fc, 0.98, 0.5, true};
            const hx::FilterSpec f2{hx::FilterModel::bypass, 8000.0, 0.0, 0.0, true};
            const double peak =
                hx::Engine::measureFilterBlock(f1, f2, hx::FilterRouting::series, 0.0, kSr, in.data(), out.data(), kN);
            REQUIRE(std::isfinite(peak));
            CHECK(peak < 25.0);
            // Tail must remain finite and decay cleanly after input ceases.
            for (int i = kN / 2; i < kN; ++i)
                REQUIRE(std::isfinite(out[static_cast<std::size_t>(i)]));
            CHECK(std::abs(out[kN - 1]) < std::max(0.5, peak));
        }
    }
}

TEST_CASE("MPE pitch bend sums master + member semitones, and per-channel pressure/slide route through matrix",
          "[engine]") {
    hx::Engine engine;
    engine.prepare(48000.0, 256);
    hx::Params params;

    params[hx::ParamId::oscAShape] = 0.0f;

    params[hx::ParamId::oscBLevel] = 0.0f;

    params[hx::ParamId::filt1Cutoff] = 18000.0f;
    params[hx::ParamId::filt1Res] = 0.0f;
    params[hx::ParamId::filt2Model] = 0.0f;
    params[hx::ParamId::driveMode] = 0.0f;
    params[hx::ParamId::chorusMix] = 0.0f;
    params[hx::ParamId::phaserMix] = 0.0f;
    params[hx::ParamId::echoMix] = 0.0f;
    params[hx::ParamId::bendRange] = 0.0f; // Master ±2 st

    // Route MPE Pressure -> Filter 1 Cutoff to confirm per-channel pressure is live through the matrix.
    hx::ModRoutes routes{};
    const auto cutDest =
        static_cast<hx::ModDest>(hx::Matrix::kDestIndex[static_cast<std::size_t>(hx::ParamId::filt1Cutoff)]);
    routes[0] = {hx::ModSource::pressure, cutDest, 0.8f};
    routes[1] = hx::Matrix::route(hx::ModSource::slide, hx::ParamId::focus, 0.5f);
    engine.setRoutes(routes);

    // A3 with two master semitones and ten member semitones lands on A4.
    params[hx::ParamId::filt1Cutoff] = 200.0f;
    engine.setVoicing(hx::VoiceMode::poly, hx::GlideMode::legato);
    engine.setChannelPitchBend(2, 10.0f);
    engine.setChannelSlide(2, 0.65f);
    engine.setChannelPressure(2, 0.9f);
    engine.noteOn(57, 0.9f, 2);

    std::vector<float> bufL(8192, 0.0f), bufR(8192, 0.0f);
    hx::Transport tr{120.0, 0.0, true};
    hx::Expression expr{};
    expr.pitchBend = 1.f;
    expr.hasMasterBendSt = true;
    expr.masterBendSt = 2.f;
    for (int pos = 0; pos < 8192; pos += 256)
        engine.process(params, tr, expr, bufL.data() + pos, bufR.data() + pos, 256);

    const double mag440 = std::abs(hba::dsp::probe::spectrumAt(bufL.data() + 2048, 4096, 440.0, 48000.0));
    for (const auto missing : {0., 2., 10.}) {
        const double hz = 220. * std::exp2(missing / 12.);
        const double mag = std::abs(hba::dsp::probe::spectrumAt(bufL.data() + 2048, 4096, hz, 48000.));
        CHECK(mag440 > mag * 8.);
    }
    // Per-channel pressure must open Filter 1 Cutoff well above its 200 Hz rest value.
    CHECK(engine.telemetry().effectiveF1Hz > 1500.0f);
    CHECK(engine.telemetry().source[static_cast<std::size_t>(hx::ModSource::slide)] == 0.65f);
    CHECK(engine.telemetry().modulated[hx::ParamId::focus] > params[hx::ParamId::focus]);
}

TEST_CASE("GlideMode::always glides from previous note and high-rate 192kHz Space/Comb stays clean", "[engine]") {
    hx::Engine engine;
    engine.prepare(192000.0, 256);
    hx::Params params;
    params[hx::ParamId::voiceMode] = static_cast<float>(hx::VoiceMode::mono);
    params[hx::ParamId::glideMode] = static_cast<float>(hx::GlideMode::always);
    params[hx::ParamId::glideMs] = 80.0f;
    params[hx::ParamId::filt1Model] = static_cast<float>(hx::FilterModel::combPos);
    params[hx::ParamId::filt1Cutoff] = 120.0f;
    params[hx::ParamId::filt1Res] = 0.55f;
    params[hx::ParamId::filt2Model] = static_cast<float>(hx::FilterModel::sineLp24) + 1.0f;
    params[hx::ParamId::chorusMix] = 0.5f;
    params[hx::ParamId::echoSync] = 1.0f;
    params[hx::ParamId::echoDiv] = 5.0f; // 1/2 note -> 1.0 s @ 120 BPM
    params[hx::ParamId::echoMix] = 0.45f;
    params[hx::ParamId::echoFeedback] = 0.65f;
    params[hx::ParamId::quality] = 2.0f; // 4x OS @ 192 kHz = 768 kHz internal

    engine.setVoicing(hx::VoiceMode::mono, hx::GlideMode::always);
    engine.noteOn(48, 0.85f, 1);
    std::array<float, 256> outL{}, outR{};
    hx::Transport tr{120.0, 0.0, true};
    hx::Expression expr{};
    for (int b = 0; b < 4; ++b)
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
    engine.noteOff(48, 1);
    engine.noteOn(60, 0.85f, 1); // Non-overlapping note in GlideMode::always should start near 48, not jump to 60.
    for (int b = 0; b < 4; ++b) {
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
        for (int i = 0; i < 256; ++i) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
        }
    }
    // Synced 1/2 note echo at 120 BPM with 0.65 feedback must report > 4 s tail even if echoTime is short.
    params[hx::ParamId::echoTime] = 40.0f;
    CHECK(engine.tailSeconds(params, hx::defaultRoutes()) > 4.0);
}

TEST_CASE(
    "With Always, a Poly note glides from the last one played, on a stolen voice too, and Mono and Legato carry on",
    "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a 500 ms glide, so whatever sounds is still far above the last of them.
    const auto play = [](hx::VoiceMode mode, int held) {
        hx::Params p;
        p[hx::ParamId::voiceMode] = static_cast<float>(mode);
        p[hx::ParamId::glideMode] = static_cast<float>(hx::GlideMode::always);
        p[hx::ParamId::glideMs] = 500.0f;
        p[hx::ParamId::ampAttack] = 1.0f;
        p[hx::ParamId::ampSustain] = 1.0f;
        hx::Engine engine;
        engine.prepare(48000.0, 480);
        engine.setVoicing(mode, hx::GlideMode::always);
        std::array<float, 480> l{}, r{};
        const auto pitchAfter = [&](int samples) {
            engine.process(p, {}, {}, l.data(), r.data(), samples);
            return 60.0 + 48.0 * engine.telemetry().source[static_cast<std::size_t>(hx::ModSource::key)];
        };
        double sounding = 0.0;
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 3 * k, 0.8f);
            sounding = pitchAfter(480);
        }
        engine.noteOn(73, 0.8f);
        const double start = pitchAfter(1);
        REQUIRE(engine.telemetry().activeVoices == (mode == hx::VoiceMode::poly ? hx::kMaxVoices : 1));
        return std::pair{sounding, start};
    };
    for (const int held : {hx::kMaxVoices - 1, hx::kMaxVoices}) {
        const double last = 84.0 - 3.0 * (held - 1);
        CAPTURE(held, last);
        CHECK(play(hx::VoiceMode::poly, held).second == Catch::Approx(last).margin(0.05));
        for (const auto mode : {hx::VoiceMode::mono, hx::VoiceMode::legato}) {
            const auto [sounding, start] = play(mode, held);
            CAPTURE(static_cast<int>(mode), sounding);
            REQUIRE(sounding > last + 12.0);
            CHECK(start == Catch::Approx(sounding).margin(0.1));
        }
    }
}

TEST_CASE("benchmark: 4-voice chord at default 2x quality runs well faster than real time", "[benchmark]") {
    hx::Engine engine;
    engine.prepare(48000.0, 256);
    hx::Params params;
    for (int n : {53, 56, 60, 67})
        engine.noteOn(n, 0.85f, 1);
    std::array<float, 256> outL{}, outR{};
    hx::Transport tr{128.0, 0.0, true};
    hx::Expression expr{};

    // Render 2.0 seconds of 4-voice polyphonic audio
    constexpr int kBlocks = 375;
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < kBlocks; ++b)
        engine.process(params, tr, expr, outL.data(), outR.data(), 256);
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(t1 - t0).count();
    const double audioSec = static_cast<double>(kBlocks * 256) / 48000.0;
    const double xRealtime = audioSec / std::max(1.0e-6, elapsed);
    INFO("4-voice chord @ 2x OS: " << xRealtime << "x real time (" << (100.0 / xRealtime) << "% of 1 core)");
    CHECK(engine.telemetry().activeVoices == 4);
    if (!hba::core::test::sweepsSampled())
        CHECK(xRealtime > 1.5);
}

TEST_CASE("Polyphonic aftertouch modulates only the targeted voice", "[mpe]") {
    hx::Params params;

    params[hx::ParamId::oscAShape] = 0.35f;
    params[hx::ParamId::filt1Model] = static_cast<float>(hx::FilterModel::compLp24);
    params[hx::ParamId::filt1Cutoff] = 180.0f;
    params[hx::ParamId::filt1Res] = 0.1f;
    params[hx::ParamId::filt1EnvAmt] = 0.0f;
    params[hx::ParamId::filt1KeyTrack] = 0.0f;
    params[hx::ParamId::filt2Model] = 0.0f;
    params[hx::ParamId::chorusMix] = 0.0f;
    params[hx::ParamId::phaserMix] = 0.0f;
    params[hx::ParamId::echoMix] = 0.0f;

    params[hx::ParamId::limit] = 0.0f;
    params[hx::ParamId::ampAttack] = 1.0f;

    hx::ModRoutes routes{};
    routes[0] = hx::ModRoute{hx::ModSource::pressure, *hx::Matrix::destFor(hx::ParamId::filt1Cutoff), 0.90f, {}};

    auto toneMag = [](const std::vector<float>& sig, double hz, double sr) {
        double re = 0.0, im = 0.0;
        const double w = hx::kTwoPi * hz / sr;
        const double nMinus1 = static_cast<double>(sig.size() - 1u);
        for (std::size_t i = 0; i < sig.size(); ++i) {
            const double win = 0.5 - 0.5 * std::cos(hx::kTwoPi * static_cast<double>(i) / nMinus1);
            const double x = static_cast<double>(sig[i]) * win;
            re += x * std::cos(w * static_cast<double>(i));
            im -= x * std::sin(w * static_cast<double>(i));
        }
        return std::hypot(re, im) * (4.0 / static_cast<double>(sig.size()));
    };

    auto renderPair = [&](float pressOnHigh, bool clearAfter) {
        hx::Engine eng;
        eng.prepare(48000.0, 256);
        eng.setRoutes(routes);
        eng.setOversamplingOverride(1);
        eng.noteOn(48, 0.85f, 1); // C3 = 130.81 Hz (3rd harmonic = 392.44 Hz)
        eng.noteOn(72, 0.85f, 1); // C5 = 523.25 Hz (3rd harmonic = 1569.75 Hz)
        eng.setNotePressure(72, pressOnHigh);
        eng.setNotePressure(48, 0.0f);
        if (clearAfter)
            eng.clearNotePressures();
        std::array<float, 256> l{}, r{};
        std::vector<float> capture;
        capture.reserve(4096);
        for (int b = 0; b < 24; ++b) {
            eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
            if (b >= 8)
                capture.insert(capture.end(), l.begin(), l.end());
        }
        return std::pair{toneMag(capture, 392.44, 48000.0), toneMag(capture, 1569.75, 48000.0)};
    };

    const auto [lowBase, highBase] = renderPair(0.0f, false);
    const auto [lowPressed, highPressed] = renderPair(1.0f, false);
    const auto [lowCleared, highCleared] = renderPair(1.0f, true);

    // Note 48's 3rd harmonic must stay untouched (< 0.5 dB drift) while note 72's 3rd harmonic jumps > 12 dB!
    const double lowDriftDb = std::abs(20.0 * std::log10(std::max(1.0e-7, lowPressed) / std::max(1.0e-7, lowBase)));
    const double highGainDb = 20.0 * std::log10(std::max(1.0e-7, highPressed) / std::max(1.0e-7, highBase));
    CHECK(lowDriftDb < 0.5);
    CHECK(highGainDb > 12.0);
    CHECK(highCleared < highBase * 1.15);
    CHECK(lowCleared > 0.0);
}

TEST_CASE("Osc B shape morph stays bounded across the range", "[osc]") {
    for (int sh = 0; sh < 8; ++sh) {
        hx::Engine eng;
        eng.prepare(48000.0, 256);
        hx::Params params;
        params[hx::ParamId::oscALevel] = 0.0f;
        params[hx::ParamId::oscBShape] = static_cast<float>(sh) / 7;

        params[hx::ParamId::oscBLevel] = 0.85f;
        params[hx::ParamId::oscBPitch] = 0.0f;

        params[hx::ParamId::filt1Cutoff] = 18000.0f;
        params[hx::ParamId::filt2Model] = 0.0f;
        params[hx::ParamId::chorusMix] = 0.0f;
        params[hx::ParamId::phaserMix] = 0.0f;
        params[hx::ParamId::echoMix] = 0.0f;

        eng.setOversamplingOverride(2);
        eng.noteOn(45, 0.85f, 1); // A2 = 110 Hz
        std::array<float, 256> l{}, r{};
        double peak = 0.0;
        double sumSq = 0.0;
        double diffSq = 0.0;
        double prev = 0.0;
        constexpr int kBlocks = 48;
        for (int b = 0; b < kBlocks; ++b) {
            eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
            for (int i = 0; i < 256; ++i) {
                const double s = static_cast<double>(l[static_cast<std::size_t>(i)]);
                REQUIRE(std::isfinite(s));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                peak = std::max(peak, std::abs(s));
                if (b >= 8) {
                    sumSq += s * s;
                    diffSq += (s - prev) * (s - prev);
                }
                prev = s;
            }
        }
        const double rms = std::sqrt(sumSq / static_cast<double>((kBlocks - 8) * 256));
        const double hfRatio = std::sqrt(diffSq / std::max(1.0e-12, sumSq));
        INFO("OscBShape=" << sh << " rms=" << rms << " peak=" << peak << " hfRatio=" << hfRatio);
        CHECK(rms > 0.02);
        CHECK(peak <= 1.05);
        // Chaotic Nyquist/fs/3 bifurcation spikes hfRatio > 0.90; clean periodic waveforms stay well below 0.55.
        CHECK(hfRatio < 0.55);
    }
}

TEST_CASE("MPE ModSource::bend scales by member bend range rather than master bend range", "[mpe]") {
    hx::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    eng.setMemberBendRange(48.0f);

    hx::Params params;
    params[hx::ParamId::bendRange] = 0.0f; // Master = +/-2 st
    params[hx::ParamId::oscAShape] = 0.5f;
    hx::ModRoutes routes{};
    routes[0] = hx::ModRoute{hx::ModSource::bend, *hx::Matrix::destFor(hx::ParamId::oscAShape), 0.5f, {}};
    eng.setRoutes(routes);

    eng.noteOn(60, 0.85f, 2);
    eng.setChannelPitchBend(2, 24.0f); // Half of 48 st member range -> bend source = +0.5 (not clipped to +1.0!)
    std::array<float, 256> l{}, r{};
    eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
    CHECK(eng.telemetry().source[static_cast<std::size_t>(hx::ModSource::bend)] == Catch::Approx(0.5f).margin(0.02f));
}

TEST_CASE("Bypassing Filter 2 flushes stale Comb+ delay energy before re-enabling", "[truth]") {
    hx::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    hx::Params params;
    params[hx::ParamId::filt1Model] = static_cast<float>(hx::FilterModel::compLp24);
    params[hx::ParamId::filt1Cutoff] = 16000.0f;
    params[hx::ParamId::filt2Model] = static_cast<float>(hx::FilterModel::combPos) + 1.0f;
    params[hx::ParamId::filt2Cutoff] = 220.0f;
    params[hx::ParamId::filt2Res] = 0.90f;
    params[hx::ParamId::filtRouting] = static_cast<float>(hx::FilterRouting::series);
    params[hx::ParamId::chorusMix] = 0.0f;
    params[hx::ParamId::phaserMix] = 0.0f;
    params[hx::ParamId::echoMix] = 0.0f;

    params[hx::ParamId::ampAttack] = 1.0f;

    eng.noteOn(60, 0.90f, 1);
    std::array<float, 256> l{}, r{};
    // Charge F2 Comb+ with hot audio
    for (int b = 0; b < 8; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    // Silence oscillators, switch F2 to Bypass long enough for the 12 Hz DC blocker to settle, then re-enable Comb+
    params[hx::ParamId::oscALevel] = 0.0f;
    params[hx::ParamId::oscBLevel] = 0.0f;
    params[hx::ParamId::subLevel] = 0.0f;
    params[hx::ParamId::filt2Model] = 0.0f; // Bypass
    for (int b = 0; b < 32; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    params[hx::ParamId::filt2Model] = static_cast<float>(hx::FilterModel::combPos) + 1.0f;
    double reEnablePeak = 0.0;
    for (int b = 0; b < 4; ++b) {
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        for (float s : l)
            reEnablePeak = std::max(reEnablePeak, static_cast<double>(std::abs(s)));
    }
    CHECK(reEnablePeak < 1.0e-4);
}

TEST_CASE("Dynamic delay pools handle 24 kHz, 48 kHz, and 192 kHz with live 1x to 4x switching", "[engine]") {
    for (double sr : {24000.0, 48000.0, 192000.0}) {
        hx::Engine eng;
        eng.prepare(sr, 256);
        hx::Params params;
        params[hx::ParamId::filt1Model] = static_cast<float>(hx::FilterModel::combPos);
        params[hx::ParamId::filt1Cutoff] = 110.0f;
        params[hx::ParamId::filt1Res] = 0.72f;
        params[hx::ParamId::chorusMix] = 0.45f;
        params[hx::ParamId::echoMix] = 0.45f;
        params[hx::ParamId::echoFeedback] = 0.60f;
        eng.setOversamplingOverride(1);
        eng.noteOn(55, 0.85f, 1);

        std::array<float, 256> l{}, r{};
        double sumSq = 0.0;
        for (int b = 0; b < 12; ++b) {
            if (b == 6)
                eng.setOversamplingOverride(4);
            eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                sumSq += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
            }
        }
        CHECK(sumSq > 1.0e-3);
    }
}

TEST_CASE("Fast cutoff and level automation stays smooth and zipper-free", "[engine]") {
    hx::Engine eng;
    eng.prepare(48000.0, 128);
    eng.setOversamplingOverride(1);
    hx::Params params;

    params[hx::ParamId::oscAShape] = 0.0f; // Pure sine

    params[hx::ParamId::oscALevel] = 0.9f;
    params[hx::ParamId::oscBLevel] = 0.0f;

    params[hx::ParamId::filt1Model] = static_cast<float>(hx::FilterModel::compLp24);
    params[hx::ParamId::filt1Cutoff] = 400.0f;
    params[hx::ParamId::filt1Res] = 0.1f;
    params[hx::ParamId::filt1EnvAmt] = 0.0f;
    params[hx::ParamId::filt2Model] = 0.0f;
    params[hx::ParamId::chorusMix] = 0.0f;
    params[hx::ParamId::phaserMix] = 0.0f;
    params[hx::ParamId::echoMix] = 0.0f;
    params[hx::ParamId::ampAttack] = 1.0f;

    eng.noteOn(57, 0.9f, 1); // 220 Hz sine
    std::array<float, 128> l{}, r{};
    // Let attack settle
    for (int b = 0; b < 8; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 128);

    // Abrupt step jumps in cutoff (400 -> 8000 Hz) and Osc A level (0.9 -> 0.1 -> 0.9) across blocks
    double maxDelta = 0.0;
    double prev = static_cast<double>(l.back());
    for (int b = 0; b < 16; ++b) {
        params[hx::ParamId::filt1Cutoff] = (b & 1) ? 8000.0f : 400.0f;
        params[hx::ParamId::oscALevel] = (b % 3 == 0) ? 0.1f : 0.9f;
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 128);
        for (float s : l) {
            REQUIRE(std::isfinite(s));
            maxDelta = std::max(maxDelta, std::abs(static_cast<double>(s) - prev));
            prev = static_cast<double>(s);
        }
    }
    // Without smoothing, a 0.9 -> 0.1 level step produces ~0.25 instantaneous jump; smoothed stays well under 0.04.
    CHECK(maxDelta < 0.04);
}

TEST_CASE("Space FX Phaser and Hadamard Echo flush stale feedback when muted and re-enabled", "[engine]") {
    hx::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    hx::Params params;
    params[hx::ParamId::phaserMix] = 0.85f;
    params[hx::ParamId::phaserFeedback] = 0.80f;
    params[hx::ParamId::echoSync] = 0.0f; // Unsynced so echoTime = 120 ms governs the exact delay
    params[hx::ParamId::echoMix] = 0.75f;
    params[hx::ParamId::echoTime] = 120.0f;
    params[hx::ParamId::echoFeedback] = 0.82f;
    params[hx::ParamId::echoDiffusion] = 0.8f;
    params[hx::ParamId::chorusMix] = 0.0f;
    params[hx::ParamId::ampAttack] = 1.0f;
    params[hx::ParamId::ampRelease] = 10.0f;

    eng.noteOn(60, 0.9f, 1);
    std::array<float, 256> l{}, r{};
    // Run 80 blocks (426 ms > 3.5x the 120 ms delay) so mainL/mainR, diff[0..7], and feedback are thoroughly charged
    for (int b = 0; b < 80; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    // Release note and verify Echo tail is genuinely active before muting
    eng.noteOff(60, 1);
    double tailPeak = 0.0;
    for (int b = 0; b < 32; ++b) {
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        if (b >= 12) {
            for (float s : l)
                tailPeak = std::max(tailPeak, static_cast<double>(std::abs(s)));
        }
    }
    REQUIRE(tailPeak > 0.02);

    // Give the mix smoothers time to reach silence.
    params[hx::ParamId::phaserMix] = 0.0f;
    params[hx::ParamId::echoMix] = 0.0f;
    for (int b = 0; b < 48; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    // Re-enable both at a long 1200 ms delay with silent input -> zero stale burst anywhere in the ring!
    params[hx::ParamId::phaserMix] = 0.85f;
    params[hx::ParamId::echoMix] = 0.80f;
    params[hx::ParamId::echoTime] = 1200.0f;
    double burstPeak = 0.0;
    for (int b = 0; b < 24; ++b) {
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
        for (int i = 0; i < 256; ++i) {
            burstPeak = std::max(burstPeak, static_cast<double>(std::abs(l[static_cast<std::size_t>(i)])));
            burstPeak = std::max(burstPeak, static_cast<double>(std::abs(r[static_cast<std::size_t>(i)])));
        }
    }
    CHECK(burstPeak < 1.0e-4);
}

TEST_CASE("Adversarial deterministic DSP fuzz across all filters, routings, shapers, sample rates, and voice stealing",
          "[engine]") {
    std::uint32_t rng = 0x51A7C0DEu;
    auto nextU = [&]() noexcept -> double {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>((rng >> 8) & 0xFFFFFFu) / 16777216.0;
    };

    constexpr std::array<double, 5> kRates{24000.0, 44100.0, 48000.0, 96000.0, 192000.0};
    for (double sr : kRates) {
        hx::Engine eng;
        eng.prepare(sr, 256);
        eng.setOversamplingOverride(1);
        std::array<float, 256> l{}, r{};

        // 24 extreme patches per sample rate = 120 adversarial combinations covering every filter, routing, and shaper!
        for (int c = 0; c < 24; ++c) {
            hx::Params p;
            for (auto id : {hx::ParamId::oscAShape, hx::ParamId::oscBShape, hx::ParamId::oscBLevel, hx::ParamId::split,
                            hx::ParamId::width})
                p[id] = static_cast<float>(nextU());
            p[hx::ParamId::shear] = static_cast<float>(nextU() * 2.0 - 1.0);
            p[hx::ParamId::detune] = static_cast<float>(nextU() * 24.0);
            for (auto id : {hx::ParamId::lowRate, hx::ParamId::midRate, hx::ParamId::highRate})
                p[id] = static_cast<float>(nextU() * 16.0);
            for (auto id : {hx::ParamId::lowGain, hx::ParamId::midGain, hx::ParamId::highGain})
                p[id] = static_cast<float>(nextU() * 36.0 - 24.0);
            p[hx::ParamId::filt1Model] = static_cast<float>(c % hx::kFilt1ModelCount);
            p[hx::ParamId::filt1Cutoff] = static_cast<float>(20.0 * std::pow(1000.0, nextU()));
            p[hx::ParamId::filt1Res] = static_cast<float>(0.6 + 0.4 * nextU());
            p[hx::ParamId::filt1Shape] = static_cast<float>(nextU());
            p[hx::ParamId::focus] = static_cast<float>(nextU());
            p[hx::ParamId::driveMode] = static_cast<float>(c % static_cast<int>(hx::DriveMode::count));
            p[hx::ParamId::driveAmt] = static_cast<float>(0.5 + 0.5 * nextU());
            p[hx::ParamId::filt2Model] = static_cast<float>(c % hx::kFilt2ModelCount);
            p[hx::ParamId::filt2Cutoff] = static_cast<float>(20.0 * std::pow(1000.0, nextU()));
            p[hx::ParamId::filt2Res] = static_cast<float>(0.6 + 0.4 * nextU());
            p[hx::ParamId::filtRouting] = static_cast<float>(c % static_cast<int>(hx::FilterRouting::count));
            p[hx::ParamId::filtBalance] = static_cast<float>(nextU() * 2.0 - 1.0);
            p[hx::ParamId::subLevel] = static_cast<float>(nextU());
            p[hx::ParamId::chorusMix] = static_cast<float>(nextU());
            p[hx::ParamId::phaserMix] = static_cast<float>(nextU());
            p[hx::ParamId::echoMix] = static_cast<float>(nextU());
            p[hx::ParamId::echoFeedback] = static_cast<float>(0.5 + 0.42 * nextU());
            p[hx::ParamId::limit] = 1.0f;

            // Voice-stealing storm: trigger 16 overlapping notes across 12 voices while switching DriveMode mid-chord
            for (int n = 0; n < 16; ++n)
                eng.noteOn(36 + ((c * 5 + n * 3) % 60), 0.9f, 1);

            for (int b = 0; b < 4; ++b) {
                if (b == 2) {
                    p[hx::ParamId::driveMode] = static_cast<float>((c + 2) % static_cast<int>(hx::DriveMode::count));
                    p[hx::ParamId::filt1Model] = static_cast<float>((c + 3) % hx::kFilt1ModelCount);
                }
                eng.process(p, {128.0, static_cast<double>(b) * 0.01, true}, {}, l.data(), r.data(), 256);
                for (int i = 0; i < 256; ++i) {
                    REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                    REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                    REQUIRE(std::abs(l[static_cast<std::size_t>(i)]) < 2.0f);
                    REQUIRE(std::abs(r[static_cast<std::size_t>(i)]) < 2.0f);
                }
            }
            eng.allNotesOff();
        }
    }
}

TEST_CASE("Sustain pedal holds Envelope Motion lanes at sustain and releases them when lifted", "[engine]") {
    hx::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    hx::Params p;
    p[hx::ParamId::mod1On] = 1.0f;
    p[hx::ParamId::mod1Mode] = static_cast<float>(hx::ModMode::oneShot);
    p[hx::ParamId::mod1Shape] = static_cast<float>(hx::ModShape::adsr);
    p[hx::ParamId::mod1Rate] = 7.0f; // 1/4 beat = 1.0 quarter note in kLaneLengthQuarters
    p[hx::ParamId::mod1Sustain] = 0.5f;
    p[hx::ParamId::mod1Depth] = 1.0f;
    p[hx::ParamId::ampRelease] = 2000.0f;

    std::array<float, 256> l{}, r{};
    hx::Expression expr{};
    expr.sustain = true;
    eng.noteOn(60, 0.85f, 1);

    // Advance past the sustain point (0.5 quarters at 120 BPM = 0.25 s = 12000 samples) while key is held
    for (int b = 0; b < 60; ++b)
        eng.process(p, {120.0, static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);

    // Lift the key while CC64 sustain is still down: Envelope Motion lane must stay at sustain (not release yet)
    eng.noteOff(60, 1);
    for (int b = 0; b < 60; ++b)
        eng.process(p, {120.0, 0.64 + static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);
    const float phaseWhileSustained = eng.telemetry().modPhases[0];
    CHECK(phaseWhileSustained == Catch::Approx(0.5f).margin(0.05f));

    // Lift CC64 sustain: Envelope Motion lane must now advance past sustain to the end of the cycle
    expr.sustain = false;
    for (int b = 0; b < 80; ++b)
        eng.process(p, {120.0, 1.28 + static_cast<double>(b) * (256.0 / 24000.0), true}, expr, l.data(), r.data(), 256);
    CHECK(eng.telemetry().modPhases[0] > 0.85f);
}

TEST_CASE("Motion telemetry modClock publishes the clock matching each lane's clock mode", "[engine]") {
    hx::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    hx::Params p;
    p[hx::ParamId::mod1On] = 1.0f;
    p[hx::ParamId::mod1Mode] = static_cast<float>(hx::ModMode::sync);
    p[hx::ParamId::mod2On] = 1.0f;
    p[hx::ParamId::mod2Mode] = static_cast<float>(hx::ModMode::freeRun);
    p[hx::ParamId::mod3On] = 1.0f;
    p[hx::ParamId::mod3Mode] = static_cast<float>(hx::ModMode::freeRetrig);
    p[hx::ParamId::mod4On] = 1.0f;
    p[hx::ParamId::mod4Mode] = static_cast<float>(hx::ModMode::retrig);

    std::array<float, 256> l{}, r{};
    // Let free clock advance for 0.5 s before triggering a note, with host transport at ppq = 4.0
    for (int b = 0; b < 94; ++b)
        eng.process(p, {120.0, 4.0, false}, {}, l.data(), r.data(), 256);

    eng.noteOn(60, 0.85f, 1);
    eng.process(p, {120.0, 10.0, true}, {}, l.data(), r.data(), 256);
    const auto& tel = eng.telemetry();
    CHECK(tel.modClock[0] == Catch::Approx(10.0).margin(0.02));
    CHECK(tel.modClock[1] > 0.45);
    CHECK(tel.modClock[2] < 0.05);
    CHECK(tel.modClock[3] < 0.05);
}

TEST_CASE("Mono and legato restore the previous held member's expression", "[engine]") {
    for (const auto mode : {hx::VoiceMode::mono, hx::VoiceMode::legato}) {
        hx::Engine e;
        e.prepare(48000, 128);
        e.setVoicing(mode, hx::GlideMode::legato);
        hx::Params params;
        params[hx::ParamId::voiceMode] = static_cast<float>(mode);
        std::array<float, 128> l{}, r{};
        e.noteOn(60, 0.35f, 2);
        e.setChannelSlide(2, 0.8f);
        e.setChannelPitchBend(2, 12.0f);
        e.process(params, {}, {}, l.data(), r.data(), 128);
        e.noteOn(63, 0.9f, 3);
        e.setNotePressure(60, 0.7f);
        e.process(params, {}, {}, l.data(), r.data(), 128);
        e.noteOff(63, 3);
        for (int b = 0; b < 16; ++b) // the velocity eases back
            e.process(params, {}, {}, l.data(), r.data(), 128);
        const auto& t = e.telemetry();
        CHECK(t.voices[0].midiNote == 60);
        CHECK(t.source[static_cast<std::size_t>(hx::ModSource::vel)] == Catch::Approx(0.35f));
        CHECK(t.source[static_cast<std::size_t>(hx::ModSource::slide)] == Catch::Approx(0.8f));
        CHECK(t.source[static_cast<std::size_t>(hx::ModSource::pressure)] == Catch::Approx(0.7f));
        CHECK(t.source[static_cast<std::size_t>(hx::ModSource::bend)] == Catch::Approx(0.25f));
    }
}

TEST_CASE("A voicing mode change cannot leave active polyphonic notes", "[engine]") {
    hx::Engine e;
    e.prepare(48000, 256);
    hx::Params p;
    p[hx::ParamId::ampRelease] = 10;
    std::array<float, 256> l{}, r{};
    e.noteOn(60, 1.f);
    e.noteOn(64, 1.f);
    e.process(p, {}, {}, l.data(), r.data(), 256);
    REQUIRE(e.telemetry().activeVoices == 2);
    e.setVoicing(hx::VoiceMode::mono, hx::GlideMode::legato);
    p[hx::ParamId::voiceMode] = static_cast<float>(hx::VoiceMode::mono);
    e.noteOff(64);
    e.noteOff(60);
    for (int i = 0; i < 8; ++i)
        e.process(p, {}, {}, l.data(), r.data(), 256);
    CHECK(e.telemetry().activeVoices == 0);
}

TEST_CASE("Touch audition follows a held key change and releases the previous pitch", "[engine]") {
    hx::Engine e;
    e.prepare(48000, 256);
    hx::Params p;
    p[hx::ParamId::ampRelease] = 10;
    std::array<float, 256> l{}, r{};
    e.setTouchPlayState(true, 48);
    e.process(p, {}, {}, l.data(), r.data(), 256);
    e.setTouchPlayState(true, 60);
    for (int i = 0; i < 8; ++i)
        e.process(p, {}, {}, l.data(), r.data(), 256);
    REQUIRE(e.telemetry().activeVoices == 1);
    for (auto& v : e.telemetry().voices)
        if (v.active)
            CHECK(v.midiNote == 60);
    e.setTouchPlayState(false, 60);
    for (int i = 0; i < 8; ++i)
        e.process(p, {}, {}, l.data(), r.data(), 256);
    CHECK(e.telemetry().activeVoices == 0);
}

TEST_CASE("A pedal arriving on the same sample as note-off holds that key immediately", "[engine]") {
    hx::Engine e;
    e.prepare(48000, 256);
    hx::Params p;
    p[hx::ParamId::ampRelease] = 10;
    std::array<float, 256> l{}, r{};
    e.noteOn(65, 1.f);
    e.process(p, {}, {}, l.data(), r.data(), 256);
    e.setSustain(true);
    e.noteOff(65);
    hx::Expression pedal{};
    pedal.sustain = true;
    for (int i = 0; i < 8; ++i)
        e.process(p, {}, pedal, l.data(), r.data(), 256);
    CHECK(e.telemetry().activeVoices == 1);
    e.setSustain(false);
    for (int i = 0; i < 8; ++i)
        e.process(p, {}, {}, l.data(), r.data(), 256);
    CHECK(e.telemetry().activeVoices == 0);
}

TEST_CASE("The live partial display obeys Nyquist, level smoothing and the current voice", "[engine]") {
    hx::Engine e;
    e.prepare(48000., 128);
    hx::Params p;
    p[hx::ParamId::oscBLevel] = 0.0f;
    p[hx::ParamId::oscAShape] = 1.f / 3;
    p[hx::ParamId::ampRelease] = 10.f;
    p[hx::ParamId::split] = 1.f;
    std::array<float, 128> l{}, r{};
    e.noteOn(45, 1.f);
    e.process(p, {}, {}, l.data(), r.data(), 128);
    CHECK(e.telemetry().harmonics[127] > 0.001f);
    e.noteOn(69, 1.f);
    e.process(p, {}, {}, l.data(), r.data(), 128);
    CHECK(e.telemetry().harmonics[20] > 0.001f);
    for (std::size_t i = 54; i < 128; ++i)
        CHECK(e.telemetry().harmonics[i] == 0.f);
    const double before = e.telemetry().harmonics[0];
    p[hx::ParamId::oscALevel] = 0.0f;
    e.process(p, {}, {}, l.data(), r.data(), 1);
    const double after = e.telemetry().harmonics[0];
    CHECK(after < before);
    CHECK(after > before * 0.95);
    e.allNotesOff();
    for (int i = 0; i < 12; ++i)
        e.process(p, {}, {}, l.data(), r.data(), 128);
    REQUIRE(e.telemetry().activeVoices == 0);
    CHECK(e.telemetry().harmonics[0] == 0.f);
}

TEST_CASE("Tail accounts for routed echoes and long feedback", "[engine]") {
    hx::Engine e;
    e.prepare(48000., 128);
    hx::Params p;
    p[hx::ParamId::echoMix] = 0.f;
    p[hx::ParamId::echoFeedback] = 0.90f;
    p[hx::ParamId::echoSync] = 0.f;
    p[hx::ParamId::echoTime] = 1000.f;
    hx::ModRoutes routes{};
    routes[0] = hx::Matrix::route(hx::ModSource::wheel, hx::ParamId::echoMix, 1.f);
    CHECK(e.tailSeconds(p, {}) < 1.);
    CHECK(e.tailSeconds(p, routes) > 40.);
    p[hx::ParamId::echoFeedback] = .3f;
    p[hx::ParamId::echoTime] = 500.f;
    const double quiet = e.tailSeconds(p, routes);
    routes[1] = hx::Matrix::route(hx::ModSource::wheel, hx::ParamId::echoFeedback, 1.f);
    CHECK(e.tailSeconds(p, routes) > quiet);
    const double longer = e.tailSeconds(p, routes);
    routes[2] = hx::Matrix::route(hx::ModSource::wheel, hx::ParamId::echoTime, 1.f);
    CHECK(e.tailSeconds(p, routes) > longer);
    const double echo = e.tailSeconds(p, routes);
    routes[3] = hx::Matrix::route(hx::ModSource::wheel, hx::ParamId::ampRelease, 1.f);
    CHECK(e.tailSeconds(p, routes) > echo);
}

TEST_CASE("Pressure routed to sustain moves only that MPE member's envelope", "[engine]") {
    hx::Engine e;
    e.prepare(48000., 256);
    hx::Params p;
    p[hx::ParamId::ampSustain] = 0.1f;
    p[hx::ParamId::ampDecay] = 5.f;
    p[hx::ParamId::ampAttack] = 0.8f;
    hx::ModRoutes routes{};
    routes[0] = hx::Matrix::route(hx::ModSource::pressure, hx::ParamId::ampSustain, 1.f);
    e.setRoutes(routes);
    e.noteOn(56, 0.9f, 2);
    e.noteOn(69, 0.9f, 3);
    e.setChannelPressure(3, 1.f);
    std::array<float, 256> l{}, r{};
    for (int i = 0; i < 20; ++i)
        e.process(p, {}, {}, l.data(), r.data(), 256);
    CHECK(e.telemetry().voices[0].ampEnv < .2f);
    CHECK(e.telemetry().voices[1].ampEnv > .5f);
}

TEST_CASE("Filter readouts track the final lead voice through both envelope sweeps", "[engine]") {
    hx::Engine e;
    e.prepare(48000., 128);
    hx::Params p;
    p[hx::ParamId::filt1KeyTrack] = p[hx::ParamId::filt2KeyTrack] = p[hx::ParamId::velToFilt] = 0.f;
    p[hx::ParamId::filt1Cutoff] = 400.f;
    p[hx::ParamId::filt2Cutoff] = 1200.f;
    p[hx::ParamId::filt1EnvAmt] = 0.5f;
    p[hx::ParamId::filt2EnvAmt] = -0.5f;
    p[hx::ParamId::fltAttack] = 50.f;
    std::array<float, 128> l{}, r{};
    e.noteOn(44, .7f);
    e.process(p, {}, {}, l.data(), r.data(), 128);
    e.noteOn(60, .9f);
    for (int i = 0; i < 5; ++i) {
        e.process(p, {}, {}, l.data(), r.data(), 128);
        const auto& t = e.telemetry();
        const auto factor = std::exp2(2.6 * t.voices[1].fltEnv);
        CHECK(t.effectiveF1Hz == Catch::Approx(400. * factor).margin(.05));
        CHECK(t.effectiveF2Hz == Catch::Approx(1200. / factor).margin(.05));
    }
}

TEST_CASE("Touch HOLD and MIDI own the same pitch separately across pedal and all notes off", "[engine]") {
    for (const auto mode : {hx::VoiceMode::poly, hx::VoiceMode::mono, hx::VoiceMode::legato}) {
        CAPTURE(static_cast<int>(mode));
        hx::Engine e;
        e.prepare(48000., 256);
        hx::Params p;
        p[hx::ParamId::voiceMode] = static_cast<float>(mode);
        p[hx::ParamId::ampRelease] = 10.f;
        std::array<float, 256> l{}, r{};
        hx::Expression expr{};
        const auto play = [&] {
            for (int i = 0; i < 8; ++i)
                e.process(p, {}, expr, l.data(), r.data(), 256);
            return e.telemetry().activeVoices;
        };
        e.setTouchPlayState(true, 60);
        REQUIRE(play() == 1);
        e.noteOn(60, .6f, 1);
        CHECK(play() == (mode == hx::VoiceMode::poly ? 2 : 1));
        e.noteOff(60, 1);
        CHECK(play() == 1);
        e.noteOn(64, .6f, 1);
        play();
        e.allNotesOff();
        CHECK(play() == 1);
        CHECK(e.telemetry().voices[0].midiNote == 60);
        expr.sustain = true;
        e.setTouchPlayState(false, 60);
        CHECK(play() == 0);
    }
}

TEST_CASE("Host tempo includes both endpoints of 20 to 400 BPM", "[engine]") {
    for (double bpm : {20., 400.}) {
        hx::Engine e;
        e.prepare(48000., 128);
        std::array<float, 128> l{}, r{};
        e.process({}, {bpm, 0., true}, {}, l.data(), r.data(), 128);
        CHECK(e.telemetry().barPhase == Catch::Approx(128. * bpm / (48000. * 60. * 4.)));
    }
}

TEST_CASE("The lead oscillator spectrum follows the note actually held when the newest release ends", "[engine]") {
    hx::Engine e;
    e.prepare(48000, 128);
    hx::Params p;
    p[hx::ParamId::ampRelease] = 10;
    p[hx::ParamId::lowRate] = 2;
    hx::ModRoutes routes{};
    routes[0] = {hx::ModSource::vel, *hx::Matrix::destFor(hx::ParamId::lowRate), 1.f, {}};
    e.setRoutes(routes);
    std::array<float, 128> l{}, r{};
    e.noteOn(60, 0.01f, 2);
    auto process = [&] { e.process(p, {120., 1., true}, {}, l.data(), r.data(), 32); };
    process();
    const auto baseline = e.telemetry();
    REQUIRE(baseline.activeVoices == 1);
    e.noteOn(67, 1.f, 3);
    process();
    REQUIRE(e.telemetry().activeVoices == 2);
    e.noteOff(67, 3);
    for (int block = 0; block < 25 && e.telemetry().activeVoices == 2; ++block)
        process();
    REQUIRE(e.telemetry().activeVoices == 1);
    CHECK(e.telemetry().beatPhases[0] == Catch::Approx(baseline.beatPhases[0]));
    CHECK(e.telemetry().modulated[hx::ParamId::lowRate] == 2.f);
    CHECK(e.telemetry().source[static_cast<std::size_t>(hx::ModSource::vel)] == 0.01f);
}

TEST_CASE("A free-running clock keeps the last host bar origin when PPQ disappears in odd meter", "[engine]") {
    hx::Engine e;
    e.prepare(48000., 128);
    std::array<float, 128> l{}, r{};
    e.process({}, {150., 25.75, true, 3.5, 24.}, {}, l.data(), r.data(), 128);
    e.process({}, {150., 0., false, 3.5, 0.}, {}, l.data(), r.data(), 128);
    CHECK(e.telemetry().barPhase == Catch::Approx(.5 + 256. * 150. / (60. * 48000. * 3.5)));
}

TEST_CASE("HBA-3X12's formant return leaves a lone Sub Anchor sample-exact across all quality steps",
          "[engine][vowel]") {
    for (int os : {1, 2, 4}) {
        auto render = [&](float mix, float a) {
            hx::Engine e;
            e.prepare(48000, 256);
            e.setOversamplingOverride(os);
            hx::Params params;
            params[hx::ParamId::oscALevel] = a;
            params[hx::ParamId::oscBLevel] = 0.f;
            params[hx::ParamId::subLevel] = 1.f;
            params[hx::ParamId::vowelMix] = mix;
            params[hx::ParamId::vowelPosition] = .5f;
            params[hx::ParamId::limit] = 0.f;
            std::vector<float> left(4800), right(4800);
            e.noteOn(60, .9f);
            e.process(params, {120., 0., true}, {}, left.data(), right.data(), 4800);
            return left;
        };
        const auto dry = render(0, 0);
        REQUIRE(*std::max_element(dry.begin(), dry.end()) > .001f);
        CHECK((render(1, 0) == dry));
        CHECK((render(1, 1) != render(0, 1)));
    }
}

TEST_CASE("Vowel gain includes the dry path, and its stereo impulse matches the picture", "[truth][vowel]") {
    for (double rate : {44100., 96000., 192000.}) {
        for (double position : {0., .25, .375, .5, .75, 1.}) {
            for (double focus : {0., .42, 1.}) {
                CAPTURE(rate, position, focus);
                const hx::VowelLaw settings{position, focus, .87};
                const auto coefs = settings.coefficients(rate);
                hx::VowelBus bus;
                REQUIRE(bus.set(settings, rate, true));
                const auto ir = hba::dsp::probe::impulseResponses(
                    [&](double x) {
                        double left = x, right = 0.;
                        bus.add(x, 0., left, right);
                        return std::array{left, right};
                    },
                    rate, 1.);
                REQUIRE(ir[0].diedAway);
                CHECK(*std::max_element(ir[1].samples.begin(), ir[1].samples.end()) == 0.);
                for (double hz : {50., 100., 270., 410., 730., 1090., 1840., 2290., 3010., 6000.}) {
                    const double db = hx::VowelLaw::gainDb(coefs, settings.mix, hz, rate);
                    CAPTURE(hz);
                    CHECK(std::abs(db - ir[0].gainDbAt(hz)) < .05);
                }
            }
        }
    }
}

TEST_CASE("Vowel bypass sleeps after a smooth fade and forgets the last sound", "[engine][vowel]") {
    hx::VowelBus bus;
    constexpr double rate = 48000.;
    REQUIRE_FALSE(bus.set({}, rate, true));
    REQUIRE(bus.set({1., 1., 1.}, rate, false));
    double l = 0., r = 0.;
    bus.add(1., 0., l, r);
    CHECK(bus.played().mix < .01);
    for (int i = 0; i < 16000; ++i)
        bus.add(0., 0., l, r);
    CHECK(bus.played().mix > .999);
    REQUIRE(bus.set({}, rate, false));
    bus.add(0., 0., l, r);
    CHECK(bus.played().mix > .99);
    for (int i = 0; i < 16000; ++i)
        bus.add(0., 0., l, r);
    REQUIRE_FALSE(bus.set({}, rate, false));
    REQUIRE(bus.set({.5, .5, 1.}, rate, false));
    l = r = 0.;
    bus.add(0., 0., l, r);
    CHECK(l == 0.);
    CHECK(r == 0.);
}

TEST_CASE("One note's echo dies away with Diffusion and Echo Feedback at the top", "[engine]") {
    using P = hx::ParamId;
    constexpr int block = 480; // 10 ms
    hx::Params p;
    p[P::echoMix] = 1.f;
    p[P::echoSync] = 0.f;
    p[P::echoTime] = 40.f;
    p[P::echoFeedback] = .9f;
    p[P::echoDiffusion] = 1.f;
    p[P::echoDamp] = 0.f;
    hx::Engine e;
    e.prepare(48000., block);
    std::array<float, block> l{}, r{};
    const auto peak = [&](int blocks) {
        float top = 0.f;
        for (int i = 0; i < blocks; ++i) {
            e.process(p, {}, {}, l.data(), r.data(), block);
            top = std::max({top, e.telemetry().peakL, e.telemetry().peakR});
        }
        return top;
    };
    e.noteOn(48, .9f);
    CHECK(peak(25) > .05f);
    e.noteOff(48);
    (void)peak(300);
    const float early = peak(100), late = [&] {
        (void)peak(700);
        return peak(100);
    }();
    CHECK(early < .02f);
    CHECK(late < .5f * early);
}

TEST_CASE("The tail lasts as long as the echo where Diffusion adds to its feedback", "[engine]") {
    using P = hx::ParamId;
    constexpr int kBlock = 240; // 5 ms
    hx::Engine e;
    e.prepare(48000., kBlock);
    hx::Params p;
    p[P::ampRelease] = 50.f;
    p[P::echoMix] = 1.f;
    p[P::echoSync] = 0.f;
    p[P::echoTime] = 100.f;
    p[P::echoFeedback] = .75f;
    p[P::echoDamp] = .35f;
    p[P::echoDiffusion] = 1.f;
    const double tail = e.tailSeconds(p, {});
    std::array<float, kBlock> l{}, r{};
    const auto peak = [&] {
        float top = 0.f;
        e.process(p, {}, {}, l.data(), r.data(), kBlock);
        for (std::size_t i = 0; i < l.size(); ++i)
            top = std::max({top, std::abs(l[i]), std::abs(r[i])});
        return top;
    };
    // A note near the loop's slowest mode, held until the echo has filled.
    e.noteOn(73, .9f);
    float held = 0.f;
    for (int b = 0; b < 200; ++b)
        held = std::max(held, peak());
    REQUIRE(held > .05f);
    e.noteOff(73);
    double sounds = 0.;
    for (int b = 1; b <= static_cast<int>(200. * (tail + 2.)); ++b)
        if (peak() > .001f * held)
            sounds = b / 200.;
    CHECK(sounds <= tail);

    // A route that can take Diffusion away again leaves the longest tail reported.
    hx::ModRoutes routes{};
    routes[0] = hx::Matrix::route(hx::ModSource::wheel, P::echoDiffusion, -1.f);
    CHECK(e.tailSeconds(p, routes) == Catch::Approx(tail));
    p[P::echoDiffusion] = .5f;
    CHECK(e.tailSeconds(p, {}) < tail);
}
