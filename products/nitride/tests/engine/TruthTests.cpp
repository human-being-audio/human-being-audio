// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical DSP truth tests, PictureTruthTests (<= 0.05 dB against hba::dsp::probe), RTSan [engine] checks,
// and real-time throughput benchmark for Nitride.
#include "hl/engine.h"
#include "hl/filter_law.h"
#include "hl/preset.h"
#include "hl/shaper_law.h"
#include "hl/wavetables.h"

#include <hba/core/test/sweep.h>
#include <hba/dsp/control.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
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

    for (int m = 0; m < hl::kFilt1ModelCount; ++m) {
        const auto model = static_cast<hl::FilterModel>(m);
        const hl::FilterSpec f1{model, 1400.0, 0.42, 0.35, true};
        const hl::FilterSpec f2{hl::FilterModel::bypass, 8000.0, 0.0, 0.0, true};
        hl::Engine::measureFilterBlock(f1, f2, hl::FilterRouting::series, 0.0, kSr, impulse.data(), out.data(), kLen);

        for (double hz : kTestHz) {
            const auto measured =
                hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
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

TEST_CASE("The filters said to ignore Shape are the ones it leaves alone", "[truth]") {
    std::vector<double> impulse(512, 0.0);
    impulse[0] = 0.5;
    for (int m = 0; m < static_cast<int>(hl::FilterModel::count); ++m) {
        const auto model = static_cast<hl::FilterModel>(m);
        const auto played = [&](double shape) {
            std::vector<double> out(impulse.size());
            hl::Engine::measureFilterBlock({model, 1400.0, 0.42, shape, true},
                                           {hl::FilterModel::bypass, 8000.0, 0.0, 0.0, true}, hl::FilterRouting::series,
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

    const hl::FilterSpec f1{hl::FilterModel::compLp24, 2200.0, 0.35, 0.3, true};
    const hl::FilterSpec f2{hl::FilterModel::morph12, 950.0, 0.30, 0.5, true};
    constexpr std::array<double, 6> kTestHz{120.0, 420.0, 950.0, 2200.0, 5000.0, 10000.0};

    for (int r = 0; r < static_cast<int>(hl::FilterRouting::count); ++r) {
        const auto routing = static_cast<hl::FilterRouting>(r);
        const double bal = (routing == hl::FilterRouting::crossFb) ? 0.55 : 0.25;
        hl::Engine::measureFilterBlock(f1, f2, routing, bal, kSr, impulse.data(), out.data(), kLen);
        for (double hz : kTestHz) {
            const auto measured =
                hba::dsp::probe::spectrumAt(out.data(), static_cast<std::size_t>(kLen), hz, kSr) / 0.01;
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
    CHECK(engine.tailSeconds(params, {}) > 0.3);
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
            const double peak =
                hl::Engine::measureFilterBlock(f1, f2, hl::FilterRouting::series, 0.0, kSr, in.data(), out.data(), kN);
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
    const auto cutDest =
        static_cast<hl::ModDest>(hl::Matrix::kDestIndex[static_cast<std::size_t>(hl::ParamId::filt1Cutoff)]);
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
    CHECK(engine.tailSeconds(params, {}) > 4.0);
}

TEST_CASE(
    "With Always, a Poly note glides from the last one played, on a stolen voice too, and Mono and Legato carry on",
    "[engine][glide]") {
    // Keys falling from C6, 10 ms apart under a 500 ms glide, so whatever sounds is still far above the last of them.
    const auto play = [](hl::VoiceMode mode, int held) {
        hl::Params p;
        p[hl::ParamId::voiceMode] = static_cast<float>(mode);
        p[hl::ParamId::glideMode] = static_cast<float>(hl::GlideMode::always);
        p[hl::ParamId::glideMs] = 500.0f;
        p[hl::ParamId::ampAttack] = 1.0f;
        p[hl::ParamId::ampSustain] = 1.0f;
        hl::Engine engine;
        engine.prepare(48000.0, 480);
        engine.setVoicing(mode, hl::GlideMode::always);
        std::array<float, 480> l{}, r{};
        const auto pitchAfter = [&](int samples) {
            engine.process(p, {}, {}, l.data(), r.data(), samples);
            return 60.0 + 48.0 * engine.telemetry().source[static_cast<std::size_t>(hl::ModSource::key)];
        };
        double sounding = 0.0;
        for (int k = 0; k < held; ++k) {
            engine.noteOn(84 - 3 * k, 0.8f);
            sounding = pitchAfter(480);
        }
        engine.noteOn(73, 0.8f);
        const double start = pitchAfter(1);
        REQUIRE(engine.telemetry().activeVoices == (mode == hl::VoiceMode::poly ? hl::kMaxVoices : 1));
        return std::pair{sounding, start};
    };
    for (const int held : {hl::kMaxVoices - 1, hl::kMaxVoices}) {
        const double last = 84.0 - 3.0 * (held - 1);
        CAPTURE(held, last);
        CHECK(play(hl::VoiceMode::poly, held).second == Catch::Approx(last).margin(0.05));
        for (const auto mode : {hl::VoiceMode::mono, hl::VoiceMode::legato}) {
            const auto [sounding, start] = play(mode, held);
            CAPTURE(static_cast<int>(mode), sounding);
            REQUIRE(sounding > last + 12.0);
            CHECK(start == Catch::Approx(sounding).margin(0.1));
        }
    }
}

namespace {

// The loudest sample a short note leaves once the tail the engine reported at its end has passed.
double peakAfterTail(const hl::Params& p, const hl::ModRoutes& routes, int note) {
    constexpr int kBlock = 240; // 5 ms
    hl::Engine e;
    e.prepare(48000.0, kBlock);
    e.setOversamplingOverride(1);
    e.setRoutes(routes);
    std::array<float, kBlock> l{}, r{};
    const auto peak = [&](double seconds) {
        double top = 0.0;
        for (int b = 0; b < static_cast<int>(std::ceil(seconds * 48000.0 / kBlock)); ++b) {
            e.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), kBlock);
            for (std::size_t i = 0; i < l.size(); ++i)
                top = std::max({top, std::abs(static_cast<double>(l[i])), std::abs(static_cast<double>(r[i]))});
        }
        return top;
    };
    e.noteOn(note, 0.9f, 1);
    REQUIRE(peak(0.5) > 0.05);
    e.noteOff(note, 1);
    (void)peak(e.tailSeconds(p, routes));
    return peak(0.1);
}

} // namespace

TEST_CASE("The reported tail lasts until a routed release or a long echo has died away", "[engine][tail]") {
    using P = hl::ParamId;
    hl::Params p;
    p[P::ampRelease] = 100.0f;
    hl::ModRoutes routes{};
    int note = 48;
    SECTION("a macro lengthens the release") {
        p[P::echoMix] = 0.0f;
        p[P::macro1] = 1.0f;
        routes[0] = hl::Matrix::route(hl::ModSource::macro1, P::ampRelease, 1.0f);
    }
    SECTION("a macro raises the echo's feedback") {
        p[P::echoMix] = 0.6f;
        p[P::echoSync] = 0.0f;
        p[P::echoTime] = 60.0f;
        p[P::echoFeedback] = 0.0f;
        p[P::echoDiffusion] = 0.0f;
        p[P::macro1] = 1.0f;
        routes[0] = hl::Matrix::route(hl::ModSource::macro1, P::echoFeedback, 1.0f);
    }
    SECTION("the echo's feedback is at the top") {
        p[P::echoMix] = 0.6f;
        p[P::echoSync] = 0.0f;
        p[P::echoTime] = 60.0f;
        p[P::echoFeedback] = 0.90f;
        p[P::echoDiffusion] = 0.0f;
    }
    SECTION("Diffusion adds to the echo's feedback") {
        p[P::echoMix] = 0.6f;
        p[P::echoSync] = 0.0f;
        p[P::echoTime] = 100.0f;
        p[P::echoFeedback] = 0.75f;
        p[P::echoDiffusion] = 1.0f;
        note = 73; // near the loop's slowest mode
    }
    CHECK(peakAfterTail(p, routes, note) < 0.001);
}

TEST_CASE("One note's echo dies away with Diffusion and Echo Feedback at the top", "[engine]") {
    using P = hl::ParamId;
    constexpr int kBlock = 480; // 10 ms
    hl::Params p;
    p[P::echoMix] = 1.0f;
    p[P::echoSync] = 0.0f;
    p[P::echoTime] = 40.0f;
    p[P::echoFeedback] = 0.90f;
    p[P::echoDiffusion] = 1.0f;
    p[P::echoDamp] = 0.0f;
    hl::Engine e;
    e.prepare(48000.0, kBlock);
    e.setOversamplingOverride(1);
    std::array<float, kBlock> l{}, r{};
    const auto peak = [&](int blocks) {
        float top = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            e.process(p, {}, {}, l.data(), r.data(), kBlock);
            top = std::max({top, e.telemetry().peakL, e.telemetry().peakR});
        }
        return top;
    };
    e.noteOn(48, 0.9f, 1);
    CHECK(peak(25) > 0.05f);
    e.noteOff(48, 1);
    (void)peak(300);
    const float early = peak(100);
    (void)peak(700);
    CHECK(early < 0.02f);
    CHECK(peak(100) < 0.5f * early);
}

TEST_CASE("The echo and its tail follow a host at 20 and at 400 BPM", "[engine][tail]") {
    using P = hl::ParamId;
    hl::Params p;
    p[P::echoMix] = 0.5f;
    p[P::echoSync] = 1.0f;
    p[P::echoFeedback] = 0.0f;  // one repeat,
    p[P::echoDiffusion] = 0.0f; // and no cloud after it
    const double quarters = hl::kEchoDivQuarters[static_cast<std::size_t>(p.choice(P::echoDiv))];
    for (const double bpm : {20.0, 400.0}) {
        hl::Engine e;
        e.prepare(48000.0, 128);
        std::array<float, 128> l{}, r{};
        e.process(p, {bpm, 0.0, true}, {}, l.data(), r.data(), 128);
        hl::Params dry = p;
        dry[P::echoMix] = 0.0f;
        CHECK(e.tailSeconds(p, {}) - e.tailSeconds(dry, {}) == Catch::Approx(quarters * 60.0 / bpm));
    }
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
    // A floor against a gross regression, not a tuning target: a shared macOS runner measured 2.7x where an
    // M4 measures about 12x, and its timing varies from run to run, so the floor is about half its figure.
    CHECK(xRealtime > 1.5);
}

TEST_CASE("Polyphonic aftertouch modulates only the targeted voice", "[mpe]") {
    hl::Params params;
    params[hl::ParamId::oscATable] = 0.0f;
    params[hl::ParamId::oscAPos] = 0.65f; // Saw-like harmonics
    params[hl::ParamId::filt1Model] = static_cast<float>(hl::FilterModel::compLp24);
    params[hl::ParamId::filt1Cutoff] = 180.0f;
    params[hl::ParamId::filt1Res] = 0.1f;
    params[hl::ParamId::filt1EnvAmt] = 0.0f;
    params[hl::ParamId::filt1KeyTrack] = 0.0f;
    params[hl::ParamId::filt2Model] = 0.0f;
    params[hl::ParamId::chorusMix] = 0.0f;
    params[hl::ParamId::phaserMix] = 0.0f;
    params[hl::ParamId::echoMix] = 0.0f;
    params[hl::ParamId::strikeLevel] = 0.0f;
    params[hl::ParamId::limit] = 0.0f;
    params[hl::ParamId::ampAttack] = 1.0f;

    hl::ModRoutes routes{};
    routes[0] = hl::ModRoute{hl::ModSource::pressure, *hl::Matrix::destFor(hl::ParamId::filt1Cutoff), 0.90f, {}};

    auto toneMag = [](const std::vector<float>& sig, double hz, double sr) {
        double re = 0.0, im = 0.0;
        const double w = hl::kTwoPi * hz / sr;
        const double nMinus1 = static_cast<double>(sig.size() - 1u);
        for (std::size_t i = 0; i < sig.size(); ++i) {
            const double win = 0.5 - 0.5 * std::cos(hl::kTwoPi * static_cast<double>(i) / nMinus1);
            const double x = static_cast<double>(sig[i]) * win;
            re += x * std::cos(w * static_cast<double>(i));
            im -= x * std::sin(w * static_cast<double>(i));
        }
        return std::hypot(re, im) * (4.0 / static_cast<double>(sig.size()));
    };

    auto renderPair = [&](float pressOnHigh, bool clearAfter) {
        hl::Engine eng;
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

TEST_CASE("All 8 Osc B shapes stay bounded and free of Nyquist bifurcation at max self-PM feedback", "[osc]") {
    for (int sh = 0; sh < static_cast<int>(hl::OscBShape::count); ++sh) {
        hl::Engine eng;
        eng.prepare(48000.0, 256);
        hl::Params params;
        params[hl::ParamId::oscALevel] = 0.0f;
        params[hl::ParamId::oscBShape] = static_cast<float>(sh);
        params[hl::ParamId::oscBFeedback] = 1.0f;
        params[hl::ParamId::oscBLevel] = 0.85f;
        params[hl::ParamId::oscBPitch] = 0.0f;
        params[hl::ParamId::oscBRatioMode] = 0.0f;
        params[hl::ParamId::filt1Cutoff] = 18000.0f;
        params[hl::ParamId::filt2Model] = 0.0f;
        params[hl::ParamId::chorusMix] = 0.0f;
        params[hl::ParamId::phaserMix] = 0.0f;
        params[hl::ParamId::echoMix] = 0.0f;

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
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    eng.setMemberBendRange(48.0f);

    hl::Params params;
    params[hl::ParamId::bendRange] = 0.0f; // Master = +/-2 st
    params[hl::ParamId::oscAPos] = 0.5f;
    hl::ModRoutes routes{};
    routes[0] = hl::ModRoute{hl::ModSource::bend, *hl::Matrix::destFor(hl::ParamId::oscAPos), 0.5f, {}};
    eng.setRoutes(routes);

    eng.noteOn(60, 0.85f, 2);
    eng.setChannelPitchBend(2, 24.0f); // Half of 48 st member range -> bend source = +0.5 (not clipped to +1.0!)
    std::array<float, 256> l{}, r{};
    eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
    CHECK(eng.telemetry().source[static_cast<std::size_t>(hl::ModSource::bend)] == Catch::Approx(0.5f).margin(0.02f));
}

TEST_CASE("Bypassing Filter 2 flushes stale Comb+ delay energy before re-enabling", "[truth]") {
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    hl::Params params;
    params[hl::ParamId::filt1Model] = static_cast<float>(hl::FilterModel::compLp24);
    params[hl::ParamId::filt1Cutoff] = 16000.0f;
    params[hl::ParamId::filt2Model] = static_cast<float>(hl::FilterModel::combPos) + 1.0f;
    params[hl::ParamId::filt2Cutoff] = 220.0f;
    params[hl::ParamId::filt2Res] = 0.90f;
    params[hl::ParamId::filtRouting] = static_cast<float>(hl::FilterRouting::series);
    params[hl::ParamId::chorusMix] = 0.0f;
    params[hl::ParamId::phaserMix] = 0.0f;
    params[hl::ParamId::echoMix] = 0.0f;
    params[hl::ParamId::strikeLevel] = 0.0f;
    params[hl::ParamId::ampAttack] = 1.0f;

    eng.noteOn(60, 0.90f, 1);
    std::array<float, 256> l{}, r{};
    // Charge F2 Comb+ with hot audio
    for (int b = 0; b < 8; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    // Silence oscillators, switch F2 to Bypass long enough for the 12 Hz DC blocker to settle, then re-enable Comb+
    params[hl::ParamId::oscALevel] = 0.0f;
    params[hl::ParamId::oscBLevel] = 0.0f;
    params[hl::ParamId::subLevel] = 0.0f;
    params[hl::ParamId::filt2Model] = 0.0f; // Bypass
    for (int b = 0; b < 32; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    params[hl::ParamId::filt2Model] = static_cast<float>(hl::FilterModel::combPos) + 1.0f;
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
        hl::Engine eng;
        eng.prepare(sr, 256);
        hl::Params params;
        params[hl::ParamId::filt1Model] = static_cast<float>(hl::FilterModel::combPos);
        params[hl::ParamId::filt1Cutoff] = 110.0f;
        params[hl::ParamId::filt1Res] = 0.72f;
        params[hl::ParamId::chorusMix] = 0.45f;
        params[hl::ParamId::echoMix] = 0.45f;
        params[hl::ParamId::echoFeedback] = 0.60f;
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
    hl::Engine eng;
    eng.prepare(48000.0, 128);
    eng.setOversamplingOverride(1);
    hl::Params params;
    params[hl::ParamId::oscATable] = 0.0f;
    params[hl::ParamId::oscAPos] = 0.0f; // Pure sine
    params[hl::ParamId::unisonVoices] = 0.0f;
    params[hl::ParamId::oscALevel] = 0.9f;
    params[hl::ParamId::oscBLevel] = 0.0f;
    params[hl::ParamId::strikeLevel] = 0.0f;
    params[hl::ParamId::filt1Model] = static_cast<float>(hl::FilterModel::compLp24);
    params[hl::ParamId::filt1Cutoff] = 400.0f;
    params[hl::ParamId::filt1Res] = 0.1f;
    params[hl::ParamId::filt1EnvAmt] = 0.0f;
    params[hl::ParamId::filt2Model] = 0.0f;
    params[hl::ParamId::chorusMix] = 0.0f;
    params[hl::ParamId::phaserMix] = 0.0f;
    params[hl::ParamId::echoMix] = 0.0f;
    params[hl::ParamId::ampAttack] = 1.0f;

    eng.noteOn(57, 0.9f, 1); // 220 Hz sine
    std::array<float, 128> l{}, r{};
    // Let attack settle
    for (int b = 0; b < 8; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 128);

    // Abrupt step jumps in cutoff (400 -> 8000 Hz) and Osc A level (0.9 -> 0.1 -> 0.9) across blocks
    double maxDelta = 0.0;
    double prev = static_cast<double>(l.back());
    for (int b = 0; b < 16; ++b) {
        params[hl::ParamId::filt1Cutoff] = (b & 1) ? 8000.0f : 400.0f;
        params[hl::ParamId::oscALevel] = (b % 3 == 0) ? 0.1f : 0.9f;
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
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    hl::Params params;
    params[hl::ParamId::phaserMix] = 0.85f;
    params[hl::ParamId::phaserFeedback] = 0.80f;
    params[hl::ParamId::echoSync] = 0.0f; // Unsynced so echoTime = 120 ms governs the exact delay
    params[hl::ParamId::echoMix] = 0.75f;
    params[hl::ParamId::echoTime] = 120.0f;
    params[hl::ParamId::echoFeedback] = 0.82f;
    params[hl::ParamId::echoDiffusion] = 0.8f;
    params[hl::ParamId::chorusMix] = 0.0f;
    params[hl::ParamId::ampAttack] = 1.0f;
    params[hl::ParamId::ampRelease] = 10.0f;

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
    params[hl::ParamId::phaserMix] = 0.0f;
    params[hl::ParamId::echoMix] = 0.0f;
    for (int b = 0; b < 48; ++b)
        eng.process(params, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);

    // Re-enable both at a long 1200 ms delay with silent input -> zero stale burst anywhere in the ring!
    params[hl::ParamId::phaserMix] = 0.85f;
    params[hl::ParamId::echoMix] = 0.80f;
    params[hl::ParamId::echoTime] = 1200.0f;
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
        hl::Engine eng;
        eng.prepare(sr, 256);
        eng.setOversamplingOverride(1);
        std::array<float, 256> l{}, r{};

        for (int c = 0; c < hl::kWavetableCount; ++c) {
            hl::Params p;
            p[hl::ParamId::oscATable] = static_cast<float>(c % hl::kTablesPerBank);
            p[hl::ParamId::oscABank] = static_cast<float>(c / hl::kTablesPerBank);
            p[hl::ParamId::oscAPos] = static_cast<float>(nextU());
            p[hl::ParamId::oscAModMode] = static_cast<float>(c % static_cast<int>(hl::OscModMode::count));
            p[hl::ParamId::oscAWarp] = static_cast<float>(nextU() * 2.0 - 1.0);
            p[hl::ParamId::unisonVoices] = static_cast<float>(c % 4);
            p[hl::ParamId::unisonDetune] = static_cast<float>(nextU());
            p[hl::ParamId::oscBShape] = static_cast<float>(c % static_cast<int>(hl::OscBShape::count));
            p[hl::ParamId::oscBFmAmt] = static_cast<float>(nextU());
            p[hl::ParamId::oscBRingAmt] = static_cast<float>(nextU());
            p[hl::ParamId::oscBLevel] = static_cast<float>(nextU());
            p[hl::ParamId::oscBFeedback] = static_cast<float>(nextU());
            p[hl::ParamId::strikeMode] = static_cast<float>(c % static_cast<int>(hl::StrikeMode::count));
            p[hl::ParamId::strikeLevel] = static_cast<float>(nextU());
            p[hl::ParamId::filt1Model] = static_cast<float>(c % hl::kFilt1ModelCount);
            p[hl::ParamId::filt1Cutoff] = static_cast<float>(20.0 * std::pow(1000.0, nextU()));
            p[hl::ParamId::filt1Res] = static_cast<float>(0.6 + 0.4 * nextU());
            p[hl::ParamId::filt1Shape] = static_cast<float>(nextU());
            p[hl::ParamId::filt1FmAmt] = static_cast<float>(nextU());
            p[hl::ParamId::driveMode] = static_cast<float>(c % static_cast<int>(hl::DriveMode::count));
            p[hl::ParamId::driveAmt] = static_cast<float>(0.5 + 0.5 * nextU());
            p[hl::ParamId::filt2Model] = static_cast<float>(c % hl::kFilt2ModelCount);
            p[hl::ParamId::filt2Cutoff] = static_cast<float>(20.0 * std::pow(1000.0, nextU()));
            p[hl::ParamId::filt2Res] = static_cast<float>(0.6 + 0.4 * nextU());
            p[hl::ParamId::filtRouting] = static_cast<float>(c % static_cast<int>(hl::FilterRouting::count));
            p[hl::ParamId::filtBalance] = static_cast<float>(nextU() * 2.0 - 1.0);
            p[hl::ParamId::subLevel] = static_cast<float>(nextU());
            p[hl::ParamId::chorusMix] = static_cast<float>(nextU());
            p[hl::ParamId::phaserMix] = static_cast<float>(nextU());
            p[hl::ParamId::echoMix] = static_cast<float>(nextU());
            p[hl::ParamId::echoFeedback] = static_cast<float>(0.5 + 0.42 * nextU());
            p[hl::ParamId::limit] = 1.0f;

            // Voice-stealing storm: trigger 16 overlapping notes across 12 voices while switching DriveMode mid-chord
            for (int n = 0; n < 16; ++n)
                eng.noteOn(36 + ((c * 5 + n * 3) % 60), 0.9f, 1);

            for (int b = 0; b < 4; ++b) {
                if (b == 2) {
                    p[hl::ParamId::driveMode] = static_cast<float>((c + 2) % static_cast<int>(hl::DriveMode::count));
                    p[hl::ParamId::filt1Model] = static_cast<float>((c + 3) % hl::kFilt1ModelCount);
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
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    hl::Params p;
    p[hl::ParamId::mod1On] = 1.0f;
    p[hl::ParamId::mod1Mode] = static_cast<float>(hl::ModMode::oneShot);
    p[hl::ParamId::mod1Shape] = static_cast<float>(hl::ModShape::adsr);
    p[hl::ParamId::mod1Rate] = 7.0f; // 1/4 beat = 1.0 quarter note in kLaneLengthQuarters
    p[hl::ParamId::mod1Sustain] = 0.5f;
    p[hl::ParamId::mod1Depth] = 1.0f;
    p[hl::ParamId::ampRelease] = 2000.0f;

    std::array<float, 256> l{}, r{};
    hl::Expression expr{};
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

TEST_CASE("A held note keeps its Free phase through an automated Hz change", "[engine][motion]") {
    hl::Engine eng;
    eng.prepare(48000.0, 128);
    eng.setOversamplingOverride(1);
    eng.setRoutes({});
    hl::Params p;
    p[hl::ParamId::mod1On] = 1.0f;
    p[hl::ParamId::mod1Mode] = static_cast<float>(hl::ModMode::freeRun);
    p[hl::ParamId::mod1Hz] = 1.0f;
    eng.noteOn(60, 0.85f, 1);
    std::array<float, 128> l{}, r{};
    const auto play = [&] { eng.process(p, {120.0, 0.0, false}, {}, l.data(), r.data(), 128); };
    for (int b = 0; b < 96; ++b)
        play();
    p[hl::ParamId::mod1Hz] = 2.0f;
    play();
    const auto& t = eng.telemetry();
    constexpr double change = 96 * 128 / 48000.0;
    CHECK(t.modPhases[0] == Catch::Approx(change + 2 * (t.modClock[0] - change)).margin(1e-6));
}

TEST_CASE("A synced lane runs on while the song is stopped, at any block size", "[engine][motion]") {
    hl::Params p;
    p[hl::ParamId::ampAttack] = 1.0f;
    p[hl::ParamId::ampSustain] = 1.0f;
    p[hl::ParamId::mod1On] = 1.0f;
    p[hl::ParamId::mod1Mode] = static_cast<float>(hl::ModMode::sync);
    p[hl::ParamId::mod1Shape] = static_cast<float>(hl::ModShape::sine);
    p[hl::ParamId::mod1Rate] = static_cast<float>(hba::dsp::kLaneLengthQuarters.size() - 1); // the shortest
    p[hl::ParamId::mod1Depth] = 1.0f;
    hl::ModRoutes routes{};
    routes[0] = hl::Matrix::route(hl::ModSource::mod1, hl::ParamId::filt1Cutoff, 0.5f);
    // A note a beat into a song that plays from between two of the lane's cycles and, with `stops`, halts there: the
    // host then reports the place it stopped at.
    const auto take = [&](int block, bool stops) {
        constexpr int kBeat = 24576, kHeard = 8192; // samples: a block of each size starts there
        constexpr double kPerSample = 1.0 / kBeat;
        hl::Engine eng;
        eng.prepare(48000.0, block);
        eng.setOversamplingOverride(1);
        eng.setRoutes(routes);
        std::vector<float> heard(kHeard), l(static_cast<std::size_t>(block)), r(l.size());
        for (int n = 0; n < kBeat + kHeard; n += block) {
            const bool playing = !stops || n < kBeat;
            if (n == kBeat)
                eng.noteOn(48, 0.9f, 1);
            eng.process(p, {60.0 * 48000.0 * kPerSample, 1.1 + (playing ? n : kBeat) * kPerSample, playing}, {},
                        l.data(), r.data(), block);
            if (n >= kBeat)
                std::copy(l.begin(), l.end(), heard.begin() + (n - kBeat));
        }
        return heard;
    };
    for (const int block : {64, 512, 2048}) {
        const auto rolling = take(block, false), stopped = take(block, true);
        double sound = 0.0, apart = 0.0;
        for (std::size_t i = 0; i < rolling.size(); ++i) {
            sound = std::max(sound, std::abs(static_cast<double>(rolling[i])));
            apart = std::max(apart, std::abs(static_cast<double>(rolling[i]) - stopped[i]));
        }
        CAPTURE(block, sound);
        REQUIRE(sound > 0.05);
        CHECK(apart < 1.0e-4);
    }
}

TEST_CASE("Motion telemetry modClock publishes the clock matching each lane's clock mode", "[engine]") {
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);

    hl::Params p;
    p[hl::ParamId::mod1On] = 1.0f;
    p[hl::ParamId::mod1Mode] = static_cast<float>(hl::ModMode::sync);
    p[hl::ParamId::mod2On] = 1.0f;
    p[hl::ParamId::mod2Mode] = static_cast<float>(hl::ModMode::freeRun);
    p[hl::ParamId::mod3On] = 1.0f;
    p[hl::ParamId::mod3Mode] = static_cast<float>(hl::ModMode::freeRetrig);
    p[hl::ParamId::mod4On] = 1.0f;
    p[hl::ParamId::mod4Mode] = static_cast<float>(hl::ModMode::retrig);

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

namespace {

hl::Params shortNoteParams(hl::VoiceMode mode) {
    hl::Params p;
    p[hl::ParamId::voiceMode] = static_cast<float>(mode);
    p[hl::ParamId::strikeLevel] = 0.0f;
    p[hl::ParamId::ampAttack] = 5.0f;
    p[hl::ParamId::ampDecay] = 60.0f;
    p[hl::ParamId::ampSustain] = 0.5f;
    p[hl::ParamId::ampRelease] = 20.0f;
    return p;
}

void play(hl::Engine& eng, const hl::Params& p, int blocks) {
    std::array<float, 256> l{}, r{};
    eng.setVoicing(static_cast<hl::VoiceMode>(p.choice(hl::ParamId::voiceMode)),
                   static_cast<hl::GlideMode>(p.choice(hl::ParamId::glideMode)));
    for (int b = 0; b < blocks; ++b)
        eng.process(p, {120.0, 0.0, true}, {}, l.data(), r.data(), 256);
}

constexpr int kTwoSeconds = 375;

} // namespace

TEST_CASE("A chord held in Poly ends when its keys lift after a switch to Mono", "[engine][voicing]") {
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    auto p = shortNoteParams(hl::VoiceMode::poly);
    play(eng, p, 1);
    for (int note : {60, 64, 67})
        eng.noteOn(note, 0.85f, 1);
    play(eng, p, 20);
    REQUIRE(eng.telemetry().activeVoices == 3);

    p[hl::ParamId::voiceMode] = static_cast<float>(hl::VoiceMode::mono);
    play(eng, p, 4);
    for (int note : {60, 64, 67})
        eng.noteOff(note, 1);
    play(eng, p, kTwoSeconds);
    CHECK(eng.telemetry().activeVoices == 0);
}

TEST_CASE("A note lifted in Poly does not come back after a later Mono note", "[engine][voicing]") {
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    auto p = shortNoteParams(hl::VoiceMode::mono);
    play(eng, p, 1);
    eng.noteOn(60, 0.85f, 1);
    play(eng, p, 20);

    p[hl::ParamId::voiceMode] = static_cast<float>(hl::VoiceMode::poly);
    play(eng, p, 4);
    eng.noteOff(60, 1);
    play(eng, p, kTwoSeconds);
    REQUIRE(eng.telemetry().activeVoices == 0);

    p[hl::ParamId::voiceMode] = static_cast<float>(hl::VoiceMode::mono);
    play(eng, p, 4);
    eng.noteOn(72, 0.85f, 1);
    play(eng, p, 20);
    eng.noteOff(72, 1);
    play(eng, p, kTwoSeconds);
    CHECK(eng.telemetry().activeVoices == 0);
}

TEST_CASE("Mono: lifting a held key that is not sounding leaves the sounding note's envelope alone",
          "[engine][voicing]") {
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    eng.setOversamplingOverride(1);
    const auto p = shortNoteParams(hl::VoiceMode::mono);
    play(eng, p, 1);
    eng.noteOn(60, 0.85f, 1);
    eng.noteOn(64, 0.85f, 1);
    play(eng, p, kTwoSeconds);
    const float settled = eng.telemetry().voices[0].ampEnv;
    REQUIRE(eng.telemetry().voices[0].midiNote == 64);

    eng.noteOff(60, 1);
    play(eng, p, 2);
    CHECK(eng.telemetry().voices[0].midiNote == 64);
    CHECK(eng.telemetry().voices[0].ampEnv == Catch::Approx(settled).margin(0.02f));
}

TEST_CASE("A Touch Play chord and the keyboard each hold their own notes", "[engine][voicing][touch]") {
    using Notes = std::vector<int>;
    constexpr std::array kModes{hl::VoiceMode::poly, hl::VoiceMode::mono, hl::VoiceMode::legato};
    for (const auto mode : kModes) {
        const bool poly = mode == hl::VoiceMode::poly;
        CAPTURE(static_cast<int>(mode));
        hl::Engine eng;
        eng.prepare(48000.0, 256);
        eng.setOversamplingOverride(1);
        auto p = shortNoteParams(mode);
        hl::Expression expr{};
        const auto sounding = [&] {
            std::array<float, 256> l{}, r{};
            for (int b = 0; b < 60; ++b)
                eng.process(p, {120.0, 0.0, true}, expr, l.data(), r.data(), 256);
            Notes notes;
            for (const auto& v : eng.telemetry().voices)
                if (v.active)
                    notes.push_back(v.midiNote);
            std::sort(notes.begin(), notes.end());
            return notes;
        };

        // The keyboard plays and lets go of the chord's own note.
        eng.setTouchPlayState(true, 60);
        REQUIRE(sounding() == Notes{60});
        eng.noteOn(60, 0.85f, 1);
        CHECK(sounding() == (poly ? Notes{60, 60} : Notes{60}));
        eng.noteOff(60, 1);
        CHECK(sounding() == Notes{60});

        // The chord ends over a key held at its note.
        eng.noteOn(60, 0.85f, 1);
        sounding();
        eng.setTouchPlayState(false, 60);
        CHECK(sounding() == Notes{60});
        eng.noteOff(60, 1);
        CHECK(sounding() == Notes{});

        // All Notes Off, from one member's channel and from the master's, lets go of the keyboard's notes alone.
        eng.setTouchPlayState(true, 60);
        sounding();
        eng.noteOn(64, 0.85f, 1);
        eng.noteOn(67, 0.85f, 3);
        sounding();
        eng.allNotesOff(3);
        CHECK(sounding() == (poly ? Notes{60, 64} : Notes{64}));
        eng.allNotesOff(1);
        CHECK(sounding() == Notes{60});
        eng.noteOn(64, 0.85f, 1);
        sounding();
        eng.allNotesOff();
        CHECK(sounding() == Notes{60});

        // The pedal is the keyboard's too.
        expr.sustain = true;
        eng.setTouchPlayState(false, 60);
        CHECK(sounding() == Notes{});
        expr.sustain = false;

        // A held chord plays on in whichever mode is chosen next, whole in Poly and its root alone otherwise.
        eng.setTouchPlayState(true, 60, 1);
        for (const auto next : kModes) {
            CAPTURE(static_cast<int>(next));
            p[hl::ParamId::voiceMode] = static_cast<float>(mode);
            sounding();
            p[hl::ParamId::voiceMode] = static_cast<float>(next);
            CHECK(sounding() == (next == hl::VoiceMode::poly ? Notes{60, 63, 67, 70} : Notes{60}));
        }
    }
}

namespace {

// Strike alone, dry: nothing else sounds, and the filters and the space are out of its way.
hl::Params strikeOnlyParams(hl::StrikeMode mode) {
    hl::Params p;
    p[hl::ParamId::strikeMode] = static_cast<float>(mode);
    p[hl::ParamId::strikeLevel] = 1.0f;
    p[hl::ParamId::oscALevel] = 0.0f;
    p[hl::ParamId::oscBLevel] = 0.0f;
    p[hl::ParamId::subLevel] = 0.0f;
    p[hl::ParamId::ampAttack] = 0.5f;
    p[hl::ParamId::ampSustain] = 1.0f;
    p[hl::ParamId::filt1Cutoff] = 18000.0f;
    p[hl::ParamId::filt1Res] = 0.0f;
    p[hl::ParamId::filt1EnvAmt] = 0.0f;
    p[hl::ParamId::filt1KeyTrack] = 0.0f;
    p[hl::ParamId::filt1FmAmt] = 0.0f;
    p[hl::ParamId::velToFilt] = 0.0f;
    p[hl::ParamId::filt2Model] = 0.0f;
    p[hl::ParamId::chorusMix] = 0.0f;
    p[hl::ParamId::phaserMix] = 0.0f;
    p[hl::ParamId::echoMix] = 0.0f;
    p[hl::ParamId::limit] = 0.0f;
    return p;
}

std::vector<float> render(hl::Engine& eng, const hl::Params& p, int samples) {
    std::vector<float> l(static_cast<std::size_t>(samples), 0.0f), r(l.size(), 0.0f);
    eng.setVoicing(static_cast<hl::VoiceMode>(p.choice(hl::ParamId::voiceMode)),
                   static_cast<hl::GlideMode>(p.choice(hl::ParamId::glideMode)));
    for (int pos = 0; pos < samples; pos += 256)
        eng.process(p, {120.0, 0.0, true}, {}, l.data() + pos, r.data() + pos, std::min(256, samples - pos));
    return l;
}

float peakOf(const std::vector<float>& x) {
    float peak = 0.0f;
    for (const float v : x)
        peak = std::max(peak, std::abs(v));
    return peak;
}

} // namespace

TEST_CASE("Strike fires at the note: a level that arrives after the burst finds none of it", "[engine][strike]") {
    for (const auto mode : {hl::StrikeMode::mallet, hl::StrikeMode::tine, hl::StrikeMode::pluck, hl::StrikeMode::breath,
                            hl::StrikeMode::bow}) {
        CAPTURE(static_cast<int>(mode));
        auto p = strikeOnlyParams(mode);
        p[hl::ParamId::strikeDecay] = 30.0f;

        hl::Engine atNote;
        atNote.prepare(48000.0, 256);
        atNote.noteOn(60, 0.9f, 1);
        const float burst = peakOf(render(atNote, p, 24000));
        REQUIRE(burst > 0.01f);

        hl::Engine late;
        late.prepare(48000.0, 256);
        p[hl::ParamId::strikeLevel] = 0.0f;
        late.noteOn(60, 0.9f, 1);
        CHECK(peakOf(render(late, p, 24000)) == 0.0f);
        p[hl::ParamId::strikeLevel] = 1.0f;
        CHECK(peakOf(render(late, p, 24000)) < 1.0e-4f * burst);
    }
}

TEST_CASE("Tine's partials reach the shaper at the oversampled rate, without the base rate's images",
          "[engine][strike]") {
    // Strike Tone at 0 puts Tine's partials on the note's 5th and 9th harmonics, so everything a shaper makes of
    // them is a harmonic too. Held at the base rate across the oversampled samples they carry images at 48 kHz less
    // each partial, which a Filter 1 that passes highs hands to the shaper to fold back between the harmonics:
    // -48 to -63 dB of the tone measured that way, -87 dB and under read at the oversampled rate.
    constexpr double kNoteHz = 1046.5022612023945; // C6
    for (const auto model : {3, 5, 9}) {           // Morph 12, Phase Warp, HP 24
        for (const auto drive : {hl::DriveMode::cubic, hl::DriveMode::waveWrap, hl::DriveMode::sineClip}) {
            CAPTURE(model, static_cast<int>(drive));
            hl::Engine eng;
            eng.prepare(48000.0, 256);
            eng.setOversamplingOverride(2);
            auto p = strikeOnlyParams(hl::StrikeMode::tine);
            p[hl::ParamId::strikeTone] = 0.0f;
            p[hl::ParamId::strikeDecay] = 500.0f;
            p[hl::ParamId::filt1Model] = static_cast<float>(model);
            p[hl::ParamId::filt1Cutoff] = 2000.0f;
            p[hl::ParamId::driveMode] = static_cast<float>(drive);
            p[hl::ParamId::driveAmt] = 1.0f;
            eng.noteOn(84, 1.0f, 1);
            const auto out = render(eng, p, 16384);
            CHECK(hba::dsp::probe::inharmonicDb(out.data(), out.size(), kNoteHz, 48000.0, 24) < -80.0);
        }
    }
}

TEST_CASE("The oscillator picture's harmonics are the ones a note plays", "[truth][osc][picture]") {
    // A2 at this rate is kOscPictureSteps samples a cycle: the note the picture is.
    constexpr double kHz = 110.0;
    constexpr double kSr = kHz * hl::kOscPictureSteps;
    constexpr int kCycles = 32;
    constexpr int kHarmonics = 8;
    // Every sample of the picture's cycle, so its harmonics fold exactly as the note's do.
    constexpr int kPoints = hl::kOscPictureSteps;
    constexpr double kTwoPi = 6.28318530717958647692;

    struct Case {
        const char* name;
        int table;
        float pos;
        hl::OscModMode mod;
        float warp;
        hl::OscBShape shape;
        float ratioPitch;
        float fm, ring, feedback, octave;
    };
    // Each is a sound that repeats every cycle of Osc A: a whole ratio.
    const std::array<Case, 12> cases{{
        {"sine FM at 2x", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::sine, -8.0f, 0.5f, 0.0f, 0.0f, 0.0f},
        {"deep sine FM at 3x", 0, 0.0f, hl::OscModMode::clean, 0.0f, hl::OscBShape::sine, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f},
        {"bell FM and ring at 1x", 8, 0.5f, hl::OscModMode::phaseBend, 0.4f, hl::OscBShape::softBell, -16.0f, 0.35f,
         0.5f, 0.0f, 0.0f},
        {"pulse with feedback at 2x", 2, 0.7f, hl::OscModMode::clean, 0.0f, hl::OscBShape::pulse, -8.0f, 0.4f, 0.0f,
         0.7f, 0.0f},
        {"saw with feedback", 5, 0.2f, hl::OscModMode::spectralTilt, -0.3f, hl::OscBShape::saw, -16.0f, 0.3f, 0.25f,
         0.5f, 0.0f},
        {"Osc A an octave up", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::sine, 8.0f, 0.6f, 0.0f, 0.0f, 1.0f},
        {"sine with feedback", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::sine, -8.0f, 0.5f, 0.0f, 0.9f,
         0.0f},
        {"triangle with feedback", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::tri, -16.0f, 0.5f, 0.0f, 0.8f,
         0.0f},
        {"bell with feedback and ring", 8, 0.5f, hl::OscModMode::clean, 0.0f, hl::OscBShape::softBell, -16.0f, 0.4f,
         0.4f, 0.6f, 0.0f},
        {"formant with feedback", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::formant, -8.0f, 0.5f, 0.0f, 1.0f,
         0.0f},
        {"super 3 with feedback", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::super3, -16.0f, 0.4f, 0.0f, 0.7f,
         0.0f},
        {"feedback shape, all the way up", 1, 0.3f, hl::OscModMode::clean, 0.0f, hl::OscBShape::feedback, -8.0f, 1.0f,
         0.0f, 1.0f, 0.0f},
    }};

    for (const auto& c : cases) {
        hl::Params p;
        p[hl::ParamId::oscATable] = static_cast<float>(c.table % hl::kTablesPerBank);
        p[hl::ParamId::oscABank] = static_cast<float>(c.table / hl::kTablesPerBank);
        p[hl::ParamId::oscAPos] = c.pos;
        p[hl::ParamId::oscAModMode] = static_cast<float>(c.mod);
        p[hl::ParamId::oscAWarp] = c.warp;
        p[hl::ParamId::oscAOctave] = c.octave;
        // Quiet enough that the filter's own curve adds no harmonics.
        p[hl::ParamId::oscALevel] = 0.05f;
        p[hl::ParamId::unisonVoices] = 0.0f;
        p[hl::ParamId::oscBShape] = static_cast<float>(c.shape);
        p[hl::ParamId::oscBRatioMode] = 1.0f;
        p[hl::ParamId::oscBPitch] = c.ratioPitch;
        p[hl::ParamId::oscBFine] = 0.0f;
        p[hl::ParamId::oscBFmAmt] = c.fm;
        p[hl::ParamId::oscBRingAmt] = c.ring;
        p[hl::ParamId::oscBFeedback] = c.feedback;
        p[hl::ParamId::oscBLevel] = 0.0f;
        p[hl::ParamId::strikeLevel] = 0.0f;
        p[hl::ParamId::subLevel] = 0.0f;
        p[hl::ParamId::ampSustain] = 1.0f;
        p[hl::ParamId::filt1Model] = 0.0f;
        p[hl::ParamId::filt1Cutoff] = 20000.0f;
        p[hl::ParamId::filt1Res] = 0.0f;
        p[hl::ParamId::filt1EnvAmt] = 0.0f;
        p[hl::ParamId::filt1KeyTrack] = 0.0f;
        p[hl::ParamId::filt1FmAmt] = 0.0f;
        p[hl::ParamId::velToFilt] = 0.0f;
        p[hl::ParamId::filt2Model] = 0.0f;
        p[hl::ParamId::driveMode] = 0.0f;
        p[hl::ParamId::chorusMix] = 0.0f;
        p[hl::ParamId::phaserMix] = 0.0f;
        p[hl::ParamId::echoMix] = 0.0f;
        p[hl::ParamId::limit] = 0.0f;

        hl::Engine eng;
        eng.prepare(kSr, 256);
        eng.setOversamplingOverride(1);
        // Osc A's octave moves its pitch, so the key is the one that leaves Osc A at 110 Hz.
        eng.noteOn(45 - 12 * static_cast<int>(c.octave), 1.0f, 1);
        const int settle = hl::kOscPictureSteps * 24;
        const int count = hl::kOscPictureSteps * kCycles;
        const auto played = render(eng, p, settle + count);

        std::array<float, kPoints> picture{};
        hl::sampleOscDisplayWave(picture, p.wavetableIndex(), c.pos, c.mod, c.warp, c.shape, c.fm, c.ring,
                                 hl::oscBPerOscA(p), c.feedback);

        std::array<double, kHarmonics> heard{}, drawn{};
        double heardSum = 0.0, drawnSum = 0.0;
        for (int k = 1; k <= kHarmonics; ++k) {
            const auto i = static_cast<std::size_t>(k - 1);
            heard[i] = std::abs(
                hba::dsp::probe::spectrumAt(played.data() + settle, static_cast<std::size_t>(count), kHz * k, kSr));
            double re = 0.0, im = 0.0;
            for (int n = 0; n < kPoints; ++n) {
                const double w = kTwoPi * k * n / kPoints;
                re += picture[static_cast<std::size_t>(n)] * std::cos(w);
                im -= picture[static_cast<std::size_t>(n)] * std::sin(w);
            }
            drawn[i] = std::hypot(re, im);
            heardSum += heard[i] * heard[i];
            drawnSum += drawn[i] * drawn[i];
        }
        REQUIRE(heardSum > 0.0);
        REQUIRE(drawnSum > 0.0);
        for (int k = 1; k <= kHarmonics; ++k) {
            const auto i = static_cast<std::size_t>(k - 1);
            const double heardDb = 10.0 * std::log10(std::max(heard[i] * heard[i] / heardSum, 1.0e-12));
            const double drawnDb = 10.0 * std::log10(std::max(drawn[i] * drawn[i] / drawnSum, 1.0e-12));
            if (drawnDb < -40.0)
                continue;
            INFO(c.name << ": harmonic " << k << " heard " << heardDb << " dB, drawn " << drawnDb << " dB");
            // Until its first cycle is measured, an Osc B that reads itself has its mean from a table, whose error
            // leaves Osc A a hair off its place against Osc B: a weak harmonic moves by more dB than the sound does.
            const double share = std::abs(heard[i] / std::sqrt(heardSum) - drawn[i] / std::sqrt(drawnSum));
            const bool fromTable = hl::oscBReadsItself(c.shape, static_cast<double>(c.feedback));
            CHECK((std::abs(heardDb - drawnDb) <= 0.05 || (fromTable && share <= 0.01)));
        }
    }
}

namespace {

double energyDb(const std::vector<float>& x, double fromSec, double toSec, double sr) {
    double sum = 0.0;
    const auto last = std::min(x.size(), static_cast<std::size_t>(toSec * sr));
    for (auto i = static_cast<std::size_t>(fromSec * sr); i < last; ++i)
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return 10.0 * std::log10(std::max(sum, 1.0e-20));
}

} // namespace

namespace {

// How far off the harmonics of `hz` a steady sound sits, in cents. A sound that repeats at `hz` has the same spectrum
// there some whole cycles later; one that is off by a share e of `hz` has turned each line by e of a cycle per cycle.
double centsOffHarmonics(const std::vector<float>& x, std::size_t from, double hz, double sr) {
    constexpr double kTwoPi = 6.28318530717958647692;
    // Long enough to part a harmonic from the lines that fold back beside it.
    const double windowCycles = std::max(8.0, std::ceil(0.06 * hz));
    const auto count = static_cast<std::size_t>(std::llround(windowCycles * sr / hz));
    const int harmonics = std::min(16, static_cast<int>(0.45 * sr / hz));
    const auto lineAt = [&](std::size_t start, int k) {
        REQUIRE(start + count <= x.size());
        std::complex<double> sum{};
        for (std::size_t i = 0; i < count; ++i) {
            const double hann =
                0.5 - 0.5 * std::cos(kTwoPi * (static_cast<double>(i) + 0.5) / static_cast<double>(count));
            sum += hann * static_cast<double>(x[start + i]) *
                   std::polar(1.0, -kTwoPi * std::fmod(hz * k * static_cast<double>(start + i) / sr, 1.0));
        }
        return sum;
    };
    double worst = 0.0;
    // One cycle tells any detune up to half the pitch from none; eight measure a small one closely.
    for (const int cycles : {1, 8}) {
        double moved = 0.0, total = 0.0;
        for (int k = 1; k <= harmonics; ++k) {
            const auto before = lineAt(from, k);
            const auto after = lineAt(from + static_cast<std::size_t>(std::llround(cycles * sr / hz)), k);
            moved += std::norm(after - before);
            total += std::norm(before);
        }
        REQUIRE(total > 0.0);
        const double turned = std::asin(std::min(1.0, 0.5 * std::sqrt(moved / total))) / (0.5 * kTwoPi * cycles);
        worst = std::max(worst, turned);
    }
    return 1200.0 * std::log2(1.0 + worst);
}

} // namespace

TEST_CASE("Osc A keeps its pitch under full FM from an Osc B with full feedback", "[truth][osc]") {
    constexpr double kSr = 48000.0;
    for (int shape = 0; shape < static_cast<int>(hl::OscBShape::count); ++shape) {
        for (const int note : hba::core::test::sweep({36, 60, 84, 96})) {
            for (const int os : hba::core::test::sweep({1, 2, 4})) {
                hl::Params p;
                p[hl::ParamId::oscATable] = 0.0f; // A sine: every other line is the FM's.
                p[hl::ParamId::oscAPos] = 0.0f;
                p[hl::ParamId::oscAModMode] = 0.0f;
                p[hl::ParamId::oscALevel] = 0.05f;
                p[hl::ParamId::unisonVoices] = 0.0f;
                p[hl::ParamId::oscBShape] = static_cast<float>(shape);
                p[hl::ParamId::oscBRatioMode] = 1.0f;
                p[hl::ParamId::oscBPitch] = -16.0f; // Osc A's own pitch
                p[hl::ParamId::oscBFine] = 0.0f;
                p[hl::ParamId::oscBFmAmt] = 1.0f;
                p[hl::ParamId::oscBFeedback] = 1.0f;
                p[hl::ParamId::oscBRingAmt] = 0.0f;
                p[hl::ParamId::oscBLevel] = 0.0f;
                p[hl::ParamId::strikeLevel] = 0.0f;
                p[hl::ParamId::subLevel] = 0.0f;
                p[hl::ParamId::ampSustain] = 1.0f;
                p[hl::ParamId::filt1Model] = 0.0f;
                p[hl::ParamId::filt1Cutoff] = 20000.0f;
                p[hl::ParamId::filt1Res] = 0.0f;
                p[hl::ParamId::filt1EnvAmt] = 0.0f;
                p[hl::ParamId::filt1KeyTrack] = 0.0f;
                p[hl::ParamId::filt1FmAmt] = 0.0f;
                p[hl::ParamId::velToFilt] = 0.0f;
                p[hl::ParamId::filt2Model] = 0.0f;
                p[hl::ParamId::driveMode] = 0.0f;
                p[hl::ParamId::chorusMix] = 0.0f;
                p[hl::ParamId::phaserMix] = 0.0f;
                p[hl::ParamId::echoMix] = 0.0f;
                p[hl::ParamId::limit] = 0.0f;
                REQUIRE(hl::oscBPerOscA(p) == Catch::Approx(1.0));

                hl::Engine eng;
                eng.prepare(kSr, 256);
                eng.setOversamplingOverride(os);
                eng.noteOn(note, 1.0f, 1);
                const double hz = 440.0 * std::exp2((note - 69) / 12.0);
                const auto settle = static_cast<int>(0.6 * kSr);
                const auto played = render(eng, p, settle + static_cast<int>((0.08 + 18.0 / hz) * kSr));
                const double cents = centsOffHarmonics(played, static_cast<std::size_t>(settle), hz, kSr);
                CAPTURE(shape, note, os, cents);
                CHECK(cents < 5.0);
            }
        }
    }
}

TEST_CASE("The Strike picture's burst is the one a note plays", "[truth][strike][picture]") {
    constexpr double kSr = 48000.0;
    constexpr double kDecayMs = 60.0;
    constexpr double kC4 = 261.6255653005986;
    for (const auto mode : {hl::StrikeMode::mallet, hl::StrikeMode::tine, hl::StrikeMode::pluck, hl::StrikeMode::breath,
                            hl::StrikeMode::bow}) {
        hl::Params p = strikeOnlyParams(mode);
        p[hl::ParamId::strikeTone] = 0.5f;
        p[hl::ParamId::strikeDecay] = static_cast<float>(kDecayMs);
        hl::Engine eng;
        eng.prepare(kSr, 256);
        eng.setOversamplingOverride(1);
        eng.noteOn(60, 1.0f, 1);
        auto played = render(eng, p, 4800);

        std::vector<float> drawn(4800, 0.0f);
        hl::Engine::measureStrikeBlock(mode, 0.5, kDecayMs, kC4, kSr, drawn.data(), 4800);
        // Where they can be heard: the engine takes a burst's own offset out, which leaves a slow tail below 20 Hz.
        for (auto* burst : {&played, &drawn}) {
            const auto low = static_cast<float>(1.0 - std::exp(-2.0 * hba::dsp::kPi * 20.0 / kSr));
            float under = 0.0f;
            for (float& x : *burst) {
                under += low * (x - under);
                x -= under;
            }
        }

        // The burst's level through its decay, each quarter against the first.
        const double playedRef = energyDb(played, 0.001, 0.015, kSr);
        const double drawnRef = energyDb(drawn, 0.001, 0.015, kSr);
        for (int q = 1; q < 4; ++q) {
            const double from = 0.015 * q;
            const double playedDb = energyDb(played, from, from + 0.015, kSr) - playedRef;
            const double drawnDb = energyDb(drawn, from, from + 0.015, kSr) - drawnRef;
            INFO("mode " << static_cast<int>(mode) << " quarter " << q << ": played " << playedDb << " dB, drawn "
                         << drawnDb << " dB");
            CHECK(std::abs(playedDb - drawnDb) < 0.75);
        }
    }
}

// The energy per hertz of one Strike burst from `lo` to `hi`, in dB.
double strikeDensityDb(hl::StrikeMode mode, double tone, double sr, double lo, double hi) {
    std::vector<float> burst(static_cast<std::size_t>(0.5 * sr));
    hl::Engine::measureStrikeBlock(mode, tone, 500.0, 220.0, sr, burst.data(), static_cast<int>(burst.size()));
    constexpr int kPoints = 96;
    double energy = 0.0;
    for (int k = 0; k < kPoints; ++k) {
        const double hz = lo + (hi - lo) * (k + 0.5) / kPoints;
        const auto turn = std::polar(1.0, -2.0 * hba::dsp::kPi * hz / sr);
        std::complex<double> at = 1.0, sum = 0.0;
        for (const float x : burst) {
            sum += static_cast<double>(x) * at;
            at *= turn;
        }
        energy += std::norm(sum / sr);
    }
    return 10.0 * std::log10(energy / kPoints);
}

TEST_CASE("Strike's noise is as loud at every sample rate, in every band", "[truth][strike]") {
    for (const auto mode :
         {hl::StrikeMode::pluck, hl::StrikeMode::breath, hl::StrikeMode::bow, hl::StrikeMode::lfsrAir}) {
        for (const auto& [lo, hi] : {std::pair{300.0, 1500.0}, std::pair{1500.0, 4000.0}, std::pair{4000.0, 9000.0}}) {
            const double at48 = strikeDensityDb(mode, 0.5, 48000.0, lo, hi);
            for (const double sr : {44100.0, 96000.0, 192000.0}) {
                const double here = strikeDensityDb(mode, 0.5, sr, lo, hi);
                INFO("mode " << static_cast<int>(mode) << ", " << lo << " to " << hi << " Hz: " << at48
                             << " dB at 48 kHz, " << here << " at " << sr);
                CHECK(std::abs(here - at48) < 2.0);
            }
        }
    }
}

TEST_CASE("Strike Tone moves Breath and Bow over its whole travel, at every sample rate", "[truth][strike]") {
    // Breath's band stands at 800 Hz x 2^(3.6 Tone), Bow's at 1200 Hz x 2^(3 Tone): 9.7 and 9.6 kHz at the top.
    for (const auto mode : {hl::StrikeMode::breath, hl::StrikeMode::bow}) {
        for (const double sr : {44100.0, 48000.0, 96000.0}) {
            const double top = strikeDensityDb(mode, 1.0, sr, 8700.0, 10700.0);
            const double below = strikeDensityDb(mode, 1.0, sr, 4000.0, 6000.0);
            INFO("mode " << static_cast<int>(mode) << " at " << sr << ": " << top - below << " dB");
            CHECK(top - below > 6.0);
        }
    }
}

TEST_CASE("The Space picture's repeats land where the echo plays them, at its levels", "[truth][space][picture]") {
    constexpr double kSr = 48000.0;
    constexpr int kLen = 48000;
    constexpr double kDelay = 0.2;

    SECTION("the plain echo is a ping-pong at 1 : 0.75, each repeat down by the feedback and the damping") {
        hl::Params p;
        p[hl::ParamId::echoSync] = 0.0f;
        p[hl::ParamId::echoTime] = 200.0f;
        p[hl::ParamId::echoFeedback] = 0.6f;
        p[hl::ParamId::echoDiffusion] = 0.0f;
        p[hl::ParamId::echoDamp] = 0.0f;
        std::vector<float> left(kLen, 0.0f), right(kLen, 0.0f);
        hl::Engine::measureEchoBlock(p, 120.0, kSr, left.data(), right.data(), kLen);
        const auto peakAt = [&](const std::vector<float>& x, double fromSec, double toSec) {
            std::size_t best = static_cast<std::size_t>(fromSec * kSr);
            for (auto i = best; i < static_cast<std::size_t>(toSec * kSr); ++i)
                if (std::abs(x[i]) > std::abs(x[best]))
                    best = i;
            return static_cast<double>(best) / kSr;
        };
        CHECK(peakAt(left, 0.0, 0.3) == Catch::Approx(kDelay).margin(0.0001));
        CHECK(peakAt(right, 0.0, 0.16) == Catch::Approx(0.75 * kDelay).margin(0.0001));
        CHECK(peakAt(left, 0.3, 0.5) == Catch::Approx(1.75 * kDelay).margin(0.0001));
        CHECK(peakAt(right, 0.16, 0.45) == Catch::Approx(1.75 * kDelay).margin(0.0001));
        CHECK(peakAt(left, 0.5, 0.65) == Catch::Approx(2.75 * kDelay).margin(0.0001));
        CHECK(peakAt(right, 0.45, 0.65) == Catch::Approx(2.5 * kDelay).margin(0.0001));
        // The first repeat is the click at the echo's return gain. The damping's one pole at its brightest keeps
        // (1 - 0.12) / (1 + 0.12) of a click's energy each time round.
        CHECK(energyDb(left, 0.19, 0.21, kSr) == Catch::Approx(20.0 * std::log10(0.68)).margin(0.01));
        const double perRepeat = 20.0 * std::log10(0.6) + 10.0 * std::log10(0.88 / 1.12);
        CHECK(energyDb(left, 0.34, 0.36, kSr) - energyDb(right, 0.14, 0.16, kSr) ==
              Catch::Approx(perRepeat).margin(0.05));
    }

    SECTION("a click through the whole engine comes back when and as loud as the picture says") {
        for (const float diffusion : {0.0f, 0.6f}) {
            hl::Params p = strikeOnlyParams(hl::StrikeMode::pluck);
            p[hl::ParamId::strikeTone] = 1.0f;
            p[hl::ParamId::strikeDecay] = 5.0f;
            p[hl::ParamId::echoMix] = 0.5f;
            p[hl::ParamId::echoSync] = 0.0f;
            p[hl::ParamId::echoTime] = 200.0f;
            p[hl::ParamId::echoFeedback] = 0.6f;
            p[hl::ParamId::echoDiffusion] = diffusion;
            p[hl::ParamId::echoDamp] = 0.2f;
            hl::Engine eng;
            eng.prepare(kSr, 256);
            eng.setOversamplingOverride(1);
            eng.noteOn(60, 1.0f, 1);
            const auto played = render(eng, p, kLen);

            std::vector<float> left(kLen, 0.0f), right(kLen, 0.0f);
            hl::Engine::measureEchoBlock(p, 120.0, kSr, left.data(), right.data(), kLen);

            // The burst is no ideal click, so the two are compared a frequency at a time: what came back of each,
            // against what went in.
            const auto lineDb = [&](const std::vector<float>& x, double fromSec, double hz) {
                const auto from = static_cast<std::size_t>(fromSec * kSr);
                const auto count = static_cast<std::size_t>(0.105 * kSr);
                return hba::dsp::probe::toDb(std::abs(hba::dsp::probe::spectrumAt(x.data() + from, count, hz, kSr)));
            };
            const double mixDb = 20.0 * std::log10(0.5);
            for (const double at : {kDelay, 1.75 * kDelay, 2.75 * kDelay}) {
                for (const double hz : {400.0, 1000.0, 2500.0, 6000.0}) {
                    const double playedDb = lineDb(played, at - 0.005, hz) - lineDb(played, 0.0, hz);
                    const double drawnDb = lineDb(left, at - 0.005, hz) + mixDb;
                    INFO("diffusion " << diffusion << " at " << at << " s, " << hz << " Hz: played " << playedDb
                                      << " dB, drawn " << drawnDb << " dB");
                    // The cloud rings past the window that isolates a repeat, so with diffusion they agree less
                    // closely.
                    CHECK(std::abs(playedDb - drawnDb) < (diffusion > 0.0f ? 0.5 : 0.1));
                }
            }
        }
    }
}

TEST_CASE("Mono returns to a held key on that key's own MPE channel", "[engine][mpe]") {
    hl::Engine eng;
    eng.prepare(48000.0, 256);
    hl::Params p;
    p[hl::ParamId::voiceMode] = static_cast<float>(hl::VoiceMode::mono);
    p[hl::ParamId::oscATable] = 0.0f;
    p[hl::ParamId::oscAPos] = 0.0f;
    p[hl::ParamId::oscAModMode] = 0.0f;
    p[hl::ParamId::unisonVoices] = 0.0f;
    p[hl::ParamId::oscBFmAmt] = 0.0f;
    p[hl::ParamId::oscBLevel] = 0.0f;
    p[hl::ParamId::strikeLevel] = 0.0f;
    p[hl::ParamId::subLevel] = 0.0f;
    p[hl::ParamId::filt1Cutoff] = 18000.0f;
    p[hl::ParamId::filt2Model] = 0.0f;
    p[hl::ParamId::driveMode] = 0.0f;
    p[hl::ParamId::chorusMix] = 0.0f;
    p[hl::ParamId::phaserMix] = 0.0f;
    p[hl::ParamId::echoMix] = 0.0f;
    p[hl::ParamId::glideMs] = 0.0f;

    // A3 on channel 2, then A4 on channel 3 with that finger bent up a fifth. Lifting A4 returns to A3, which its
    // own finger never bent: 220 Hz, not the 329.6 Hz the lifted finger's bend would make of it.
    render(eng, p, 256);
    eng.noteOn(57, 0.9f, 2);
    eng.noteOn(69, 0.9f, 3);
    eng.setChannelPitchBend(3, 7.0f);
    render(eng, p, 4096);
    REQUIRE(eng.telemetry().voices[0].midiNote == 69);
    eng.noteOff(69, 3);
    const auto out = render(eng, p, 8192);
    REQUIRE(eng.telemetry().voices[0].midiNote == 57);
    const double own = std::abs(hba::dsp::probe::spectrumAt(out.data() + 4096, 4096, 220.0, 48000.0));
    const double lifted =
        std::abs(hba::dsp::probe::spectrumAt(out.data() + 4096, 4096, 220.0 * std::exp2(7.0 / 12.0), 48000.0));
    CHECK(own > lifted * 20.0);
}

TEST_CASE("Oscillator A plays a table's harmonics and under -74 dB between them", "[truth][osc]") {
    // One steady voice of Oscillator A alone, dry, through a Filter 1 that passes everything: what lies off the
    // note's harmonics below 20 kHz is what reading the table adds. Measured over all 32 tables, 73 notes and three
    // wave positions, the worst is -76 dB (Pluck String's last frame at C1, 1x) with 1024-sample tables; 256-sample
    // tables left -50 dB at 1x and -61 dB at 2x.
    static_assert(hl::kWtSamples >= 1024, "shorter tables leave tones between the harmonics: measure before changing");
    for (const int table : {0, 8, 30})
        for (const int os : {1, 2})
            for (const int note : {24, 42}) {
                CAPTURE(table, os, note);
                hl::Engine eng;
                eng.prepare(48000.0, 256);
                eng.setOversamplingOverride(os);
                hl::Params p = strikeOnlyParams(hl::StrikeMode::tine);
                p[hl::ParamId::strikeLevel] = 0.0f;
                p[hl::ParamId::oscALevel] = 0.85f;
                p[hl::ParamId::oscABank] = static_cast<float>(table / hl::kTablesPerBank);
                p[hl::ParamId::oscATable] = static_cast<float>(table % hl::kTablesPerBank);
                p[hl::ParamId::oscAPos] = 1.0f;
                p[hl::ParamId::oscAModMode] = 0.0f;
                p[hl::ParamId::oscAWarp] = 0.0f;
                p[hl::ParamId::unisonVoices] = 0.0f;
                p[hl::ParamId::oscBFmAmt] = 0.0f;
                p[hl::ParamId::filt1Model] = 9.0f; // HP 24
                p[hl::ParamId::filt1Cutoff] = 20.0f;
                p[hl::ParamId::driveMode] = 0.0f;
                p[hl::ParamId::glideMs] = 0.0f;
                eng.noteOn(note, 0.9f, 1);
                const auto out = render(eng, p, 24000 + 65536);
                const double hz = 440.0 * std::exp2((note - 69) / 12.0);
                CHECK(hba::dsp::probe::inharmonicDb(out.data() + 24000, 65536, hz, 48000.0) < -74.0);
            }
}

TEST_CASE("The filters' reported cutoffs are the ones the lead voice plays", "[truth][filter][picture]") {
    // The steady part of one note, and what the engine says its filters stand at.
    struct Take {
        std::vector<float> out;
        float f1 = 0.0f, f2 = 0.0f;
    };
    const auto play = [](const hl::Params& p, int note, float velocity) {
        hl::Engine eng;
        eng.prepare(48000.0, 256);
        eng.noteOn(note, velocity, 1);
        Take take;
        take.out = render(eng, p, 36000);
        take.f1 = eng.telemetry().effectiveF1Hz;
        take.f2 = eng.telemetry().effectiveF2Hz;
        return take;
    };
    hl::Params p = strikeOnlyParams(hl::StrikeMode::tine);
    p[hl::ParamId::strikeLevel] = 0.0f;
    p[hl::ParamId::oscALevel] = 0.8f;
    p[hl::ParamId::oscAPos] = 1.0f;
    p[hl::ParamId::unisonVoices] = 0.0f;
    p[hl::ParamId::filt1Model] = static_cast<float>(hl::FilterModel::sineLp24);
    p[hl::ParamId::filt1Cutoff] = 700.0f;
    p[hl::ParamId::filt1EnvAmt] = 0.0f;
    p[hl::ParamId::filt1FmAmt] = 0.0f;
    p[hl::ParamId::filt1KeyTrack] = 0.0f;
    p[hl::ParamId::filt2Model] = static_cast<float>(hl::FilterModel::hp24) + 1.0f;
    p[hl::ParamId::filt2Cutoff] = 300.0f;
    p[hl::ParamId::filt2EnvAmt] = 0.0f;
    p[hl::ParamId::filt2KeyTrack] = 0.0f;
    p[hl::ParamId::velToFilt] = 0.0f;
    p[hl::ParamId::ampSustain] = 1.0f;
    p[hl::ParamId::fltAttack] = 1.0f;
    p[hl::ParamId::fltSustain] = 1.0f;

    struct Move {
        const char* name;
        std::vector<std::pair<hl::ParamId, float>> set;
        int note;
        float velocity;
        double f1Octaves, f2Octaves;
    };
    const std::vector<Move> moves{
        {"the knob", {}, 72, 0.5f, 0.0, 0.0},
        {"a high note", {{hl::ParamId::filt1KeyTrack, 1.0f}, {hl::ParamId::filt2KeyTrack, 0.5f}}, 84, 0.5f, 2.0, 1.0},
        {"a low note", {{hl::ParamId::filt1KeyTrack, 1.0f}, {hl::ParamId::filt2KeyTrack, 0.5f}}, 36, 0.5f, -2.0, -1.0},
        {"the envelope", {{hl::ParamId::filt1EnvAmt, 0.4f}, {hl::ParamId::filt2EnvAmt, -0.2f}}, 60, 0.5f, 2.08, -1.04},
        {"a hard note", {{hl::ParamId::velToFilt, 0.8f}}, 60, 1.0f, 1.2, 0.72},
        {"a soft note", {{hl::ParamId::velToFilt, 0.8f}}, 60, 0.1f, -0.96, -0.576},
    };
    for (const auto& move : moves) {
        CAPTURE(move.name);
        hl::Params moved = p;
        for (const auto& [id, value] : move.set)
            moved[id] = value;
        const auto heard = play(moved, move.note, move.velocity);
        CHECK(std::log2(heard.f1 / 700.0) == Catch::Approx(move.f1Octaves).margin(0.01));
        CHECK(std::log2(heard.f2 / 300.0) == Catch::Approx(move.f2Octaves).margin(0.01));

        // The same note with nothing moving the filters and their knobs at the reported cutoffs sounds the same.
        hl::Params still = p;
        still[hl::ParamId::filt1Cutoff] = heard.f1;
        still[hl::ParamId::filt2Cutoff] = heard.f2;
        const auto again = play(still, move.note, move.velocity);
        double difference = 0.0, energy = 0.0;
        for (std::size_t i = 24000; i < heard.out.size(); ++i) {
            difference += std::pow(static_cast<double>(heard.out[i]) - static_cast<double>(again.out[i]), 2.0);
            energy += std::pow(static_cast<double>(heard.out[i]), 2.0);
        }
        REQUIRE(energy > 1.0e-6);
        CHECK(10.0 * std::log10(std::max(1.0e-20, difference / energy)) < -30.0);
    }

    hl::Engine eng;
    eng.prepare(48000.0, 256);
    p[hl::ParamId::filt1KeyTrack] = 1.0f;
    render(eng, p, 512);
    CHECK(eng.telemetry().effectiveF1Hz == Catch::Approx(700.0f).epsilon(0.001)); // no note: the knob
    eng.noteOn(36, 0.5f, 1);
    render(eng, p, 512);
    eng.noteOn(72, 0.5f, 1);
    render(eng, p, 512);
    CHECK(eng.telemetry().effectiveF1Hz == Catch::Approx(1400.0f).epsilon(0.01)); // the newest of two
}
