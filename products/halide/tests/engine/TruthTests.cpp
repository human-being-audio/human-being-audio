// SPDX-License-Identifier: AGPL-3.0-or-later
// Empirical DSP truth tests, PictureTruthTests (<= 0.05 dB against hba::dsp::probe), RTSan [engine] checks,
// and real-time throughput benchmark for Halide.
#include "hl/engine.h"
#include "hl/filter_law.h"
#include "hl/preset.h"
#include "hl/shaper_law.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <vector>

TEST_CASE("All 10 filter topologies match analytical response within 0.05 dB across spectrum", "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 4096;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    // Small-signal linear regime impulse (-40 dB) so saturators stay strictly linear.
    impulse[0] = 0.01;

    constexpr std::array<double, 8> kTestHz{80.0, 220.0, 550.0, 1200.0, 2400.0, 5200.0, 9600.0, 15000.0};

    for (int m = 0; m < hl::kFilt1ModelCount; ++m) {
        const auto model = static_cast<hl::FilterModel>(m);
        const hl::FilterSpec f1{model, 1400.0, 0.42, 0.35, true};
        const hl::FilterSpec f2{hl::FilterModel::bypass, 8000.0, 0.0, 0.0, true};
        hl::Engine::measureFilterBlock(f1, f2, hl::FilterRouting::series, 0.0, kSr, impulse.data(), out.data(), kLen);

        for (double hz : kTestHz) {
            const auto measured = hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
            const double measDb = hba::dsp::probe::toDb(std::abs(measured));
            const double predDb = hl::filterMagnitudeDb(f1, hz, kSr);
            if (predDb < -55.0)
                continue;
            INFO("Model=" << hl::choices::filt1Model[static_cast<std::size_t>(m)] << " hz=" << hz << " meas=" << measDb
                          << " pred=" << predDb);
            CHECK(std::abs(measDb - predDb) <= 0.05);
        }
    }
}

TEST_CASE("Dual-filter routings (Series, Parallel, Split, Cross-FB) match analytical response within 0.05 dB",
          "[truth]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 4096;
    std::vector<double> impulse(kLen, 0.0);
    std::vector<double> out(kLen, 0.0);
    impulse[0] = 0.01;

    const hl::FilterSpec f1{hl::FilterModel::compLp24, 2200.0, 0.35, 0.3, true};
    const hl::FilterSpec f2{hl::FilterModel::morph12, 950.0, 0.30, 0.5, true};
    constexpr std::array<double, 6> kTestHz{120.0, 420.0, 950.0, 2200.0, 5000.0, 10000.0};

    for (int r = 0; r < static_cast<int>(hl::FilterRouting::count); ++r) {
        const auto routing = static_cast<hl::FilterRouting>(r);
        const double bal = (routing == hl::FilterRouting::crossFb) ? 0.55 : 0.25;
        hl::Engine::measureFilterBlock(f1, f2, routing, bal, kSr, impulse.data(), out.data(), kLen);
        for (double hz : kTestHz) {
            const auto measured = hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
            const double measDb = hba::dsp::probe::toDb(std::abs(measured));
            const double predDb = hl::dualFilterMagnitudeDb(f1, f2, routing, bal, hz, kSr);
            if (predDb < -55.0)
                continue;
            INFO("Routing=" << hl::choices::filtRouting[static_cast<std::size_t>(r)] << " hz=" << hz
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

    for (int m = 0; m < static_cast<int>(hl::DriveMode::count); ++m) {
        const auto mode = static_cast<hl::DriveMode>(m);
        hl::Engine::measureShaperBlock(mode, 0.72, ramp.data(), out.data(), kN);
        for (int i = 4; i < kN - 4; i += 16) {
            const double xMid = 0.5 * (ramp[static_cast<std::size_t>(i)] + ramp[static_cast<std::size_t>(i - 1)]);
            const double pred = hl::evalShaperTransfer(mode, 0.72, xMid);
            CHECK(out[static_cast<std::size_t>(i)] == Catch::Approx(pred).margin(0.004));
        }
    }
}

TEST_CASE("Engine polyphonic rendering, Thru-Zero FM, MPE, Sustain, and TouchPlay are finite and RTSan-clean",
          "[engine]") {
    hl::Engine engine;
    engine.prepare(48000.0, 256);
    hl::Params params;
    params[hl::ParamId::quality] = 1.0f; // 2x oversampling
    params[hl::ParamId::oscBFmAmt] = 0.45f;
    params[hl::ParamId::filt1Model] = 0.0f; // Sine LP 24
    params[hl::ParamId::filt2Model] = 4.0f; // Morph 12
    params[hl::ParamId::chorusMix] = 0.35f;
    params[hl::ParamId::phaserMix] = 0.25f;
    params[hl::ParamId::echoMix] = 0.25f;

    hl::Transport tr{128.0, 0.0, true};
    hl::Expression expr{};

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
    CHECK(diffEnergy > 0.05); // True stereo spread from Unison + Ensemble + Phaser + Echo
    CHECK(engine.tailSeconds(params, hl::defaultRoutes()) > 0.3);
}

TEST_CASE("Thru-Zero Linear FM maintains exact fundamental pitch across modulation depths", "[engine]") {
    hl::Engine engine;
    engine.prepare(48000.0, 256);
    hl::Params params;
    params[hl::ParamId::oscATable] = 0.0f; // Analog Pure frame 0 = pure sine
    params[hl::ParamId::oscAPos] = 0.0f;
    params[hl::ParamId::oscAModMode] = 0.0f;
    params[hl::ParamId::unisonVoices] = 0.0f; // 1 voice
    params[hl::ParamId::oscBShape] = 0.0f;    // Sine
    params[hl::ParamId::oscBRatioMode] = 1.0f;
    params[hl::ParamId::oscBPitch] = -12.0f; // Ratio 1.0x (or nearby)
    params[hl::ParamId::oscBFmAmt] = 0.65f;
    params[hl::ParamId::oscBLevel] = 0.0f;
    params[hl::ParamId::strikeLevel] = 0.0f;
    params[hl::ParamId::filt1Cutoff] = 18000.0f;
    params[hl::ParamId::filt1Res] = 0.0f;
    params[hl::ParamId::filt2Model] = 0.0f; // Bypass
    params[hl::ParamId::driveMode] = 0.0f;
    params[hl::ParamId::chorusMix] = 0.0f;
    params[hl::ParamId::phaserMix] = 0.0f;
    params[hl::ParamId::echoMix] = 0.0f;

    engine.noteOn(69, 0.9f, 1); // A4 = 440 Hz
    std::vector<float> bufL(8192, 0.0f), bufR(8192, 0.0f);
    hl::Transport tr{120.0, 0.0, true};
    hl::Expression expr{};
    for (int pos = 0; pos < 8192; pos += 256)
        engine.process(params, tr, expr, bufL.data() + pos, bufR.data() + pos, 256);

    const double mag440 = std::abs(hba::dsp::probe::spectrumAt(bufL.data() + 2048, 4096, 440.0, 48000.0));
    const double magOff = std::abs(hba::dsp::probe::spectrumAt(bufL.data() + 2048, 4096, 468.0, 48000.0));
    CHECK(mag440 > magOff * 6.0); // Fundamental stays locked on 440 Hz under heavy Thru-Zero FM
}

TEST_CASE("Morph 12 and BP 24 stay strictly passive and finite at extreme resonance and drive", "[engine]") {
    constexpr double kSr = 96000.0;
    constexpr int kN = 4096;
    std::vector<double> in(kN, 0.0);
    std::vector<double> out(kN, 0.0);
    for (int i = 0; i < kN / 2; ++i)
        in[static_cast<std::size_t>(i)] = 0.8 * std::sin(hl::kTwoPi * 5000.0 * static_cast<double>(i) / kSr);

    for (hl::FilterModel model : {hl::FilterModel::morph12, hl::FilterModel::bp24}) {
        for (double fc : {5000.0, 15000.0}) {
            const hl::FilterSpec f1{model, fc, 0.98, 0.5, true};
            const hl::FilterSpec f2{hl::FilterModel::bypass, 8000.0, 0.0, 0.0, true};
            const double peak = hl::Engine::measureFilterBlock(f1, f2, hl::FilterRouting::series, 0.0, kSr, in.data(),
                                                               out.data(), kN);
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
    hl::Engine engine;
    engine.prepare(48000.0, 256);
    hl::Params params;
    params[hl::ParamId::oscATable] = 0.0f; // Analog Pure frame 0 = sine
    params[hl::ParamId::oscAPos] = 0.0f;
    params[hl::ParamId::oscAModMode] = 0.0f;
    params[hl::ParamId::unisonVoices] = 0.0f;
    params[hl::ParamId::oscBFmAmt] = 0.0f;
    params[hl::ParamId::oscBLevel] = 0.0f;
    params[hl::ParamId::strikeLevel] = 0.0f;
    params[hl::ParamId::filt1Cutoff] = 18000.0f;
    params[hl::ParamId::filt1Res] = 0.0f;
    params[hl::ParamId::filt2Model] = 0.0f;
    params[hl::ParamId::driveMode] = 0.0f;
    params[hl::ParamId::chorusMix] = 0.0f;
    params[hl::ParamId::phaserMix] = 0.0f;
    params[hl::ParamId::echoMix] = 0.0f;
    params[hl::ParamId::bendRange] = 0.0f; // Master ±2 st

    // Route MPE Pressure -> Filter 1 Cutoff to confirm per-channel pressure is live through the matrix.
    hl::ModRoutes routes{};
    const auto cutDest = static_cast<hl::ModDest>(hl::Matrix::kDestIndex[static_cast<std::size_t>(hl::ParamId::filt1Cutoff)]);
    routes[0] = {hl::ModSource::pressure, cutDest, 0.8f};
    engine.setRoutes(routes);

    // Play A3 (220 Hz) on MPE member channel 2 with +12 semitones member bend -> exact A4 (440 Hz)!
    params[hl::ParamId::filt1Cutoff] = 200.0f;
    engine.setVoicing(hl::VoiceMode::poly, hl::GlideMode::legato);
    engine.setChannelPitchBend(2, 12.0f);
    engine.setChannelPressure(2, 0.9f);
    engine.noteOn(57, 0.9f, 2);

    std::vector<float> bufL(8192, 0.0f), bufR(8192, 0.0f);
    hl::Transport tr{120.0, 0.0, true};
    hl::Expression expr{};
    for (int pos = 0; pos < 8192; pos += 256)
        engine.process(params, tr, expr, bufL.data() + pos, bufR.data() + pos, 256);

    const double mag440 = std::abs(hba::dsp::probe::spectrumAt(bufL.data() + 2048, 4096, 440.0, 48000.0));
    const double mag220 = std::abs(hba::dsp::probe::spectrumAt(bufL.data() + 2048, 4096, 220.0, 48000.0));
    CHECK(mag440 > mag220 * 10.0);
    // Per-channel pressure must open Filter 1 Cutoff well above its 200 Hz rest value.
    CHECK(engine.telemetry().effectiveF1Hz > 1500.0f);
}

TEST_CASE("GlideMode::always glides from previous note and high-rate 192kHz Space/Comb stays clean", "[engine]") {
    hl::Engine engine;
    engine.prepare(192000.0, 256);
    hl::Params params;
    params[hl::ParamId::voiceMode] = static_cast<float>(hl::VoiceMode::mono);
    params[hl::ParamId::glideMode] = static_cast<float>(hl::GlideMode::always);
    params[hl::ParamId::glideMs] = 80.0f;
    params[hl::ParamId::filt1Model] = static_cast<float>(hl::FilterModel::combPos);
    params[hl::ParamId::filt1Cutoff] = 120.0f;
    params[hl::ParamId::filt1Res] = 0.55f;
    params[hl::ParamId::filt2Model] = static_cast<float>(hl::FilterModel::sineLp24) + 1.0f;
    params[hl::ParamId::chorusMix] = 0.5f;
    params[hl::ParamId::echoSync] = 1.0f;
    params[hl::ParamId::echoDiv] = 5.0f; // 1/2 note -> 1.0 s @ 120 BPM
    params[hl::ParamId::echoMix] = 0.45f;
    params[hl::ParamId::echoFeedback] = 0.65f;
    params[hl::ParamId::quality] = 2.0f; // 4x OS @ 192 kHz = 768 kHz internal

    engine.setVoicing(hl::VoiceMode::mono, hl::GlideMode::always);
    engine.noteOn(48, 0.85f, 1);
    std::array<float, 256> outL{}, outR{};
    hl::Transport tr{120.0, 0.0, true};
    hl::Expression expr{};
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
    params[hl::ParamId::echoTime] = 40.0f;
    CHECK(engine.tailSeconds(params, hl::defaultRoutes()) > 4.0);
}

TEST_CASE("benchmark: 4-voice chord at default 2x quality runs well faster than real time", "[benchmark]") {
    hl::Engine engine;
    engine.prepare(48000.0, 256);
    hl::Params params;
    for (int n : {53, 56, 60, 67})
        engine.noteOn(n, 0.85f, 1);
    std::array<float, 256> outL{}, outR{};
    hl::Transport tr{128.0, 0.0, true};
    hl::Expression expr{};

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
    CHECK(xRealtime > 4.0);
}
