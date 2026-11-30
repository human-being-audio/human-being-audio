// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

double computeRms(const std::vector<float>& buf, int start) {
    double sum = 0.0;
    int cnt = 0;
    for (int i = start; i < static_cast<int>(buf.size()); ++i) {
        const double v = buf[static_cast<std::size_t>(i)];
        sum += v * v;
        ++cnt;
    }
    return cnt > 0 ? std::sqrt(sum / static_cast<double>(cnt)) : 0.0;
}

// Hann-windowed single-bin DFT magnitude of buf[start, start + n) at `hz`.
double toneMagnitude(const std::vector<float>& buf, int start, int n, double hz, double sr) {
    double re = 0.0;
    double im = 0.0;
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(n));
        const double ph = hba::dsp::kTwoPi * hz * static_cast<double>(start + i) / sr;
        const double x = static_cast<double>(buf[static_cast<std::size_t>(start + i)]) * w;
        re += x * std::cos(ph);
        im -= x * std::sin(ph);
    }
    return std::hypot(re, im);
}

// Grit-only path: Live 0ms, Color 0, no Shield/Air/limiter/lanes, so the body is the dry high band.
pv::Params gritOnlyParams(int quality) {
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::quality, static_cast<float>(quality));
    p.set(pv::ParamId::latencyMode, static_cast<float>(pv::LatencyMode::live0ms));
    p.set(pv::ParamId::color, 0.0f);
    p.set(pv::ParamId::transientShield, 0.0f);
    p.set(pv::ParamId::grit, 1.0f);
    p.set(pv::ParamId::airDb, 0.0f);
    p.set(pv::ParamId::limitOn, 0.0f);
    p.set(pv::ParamId::subLockHz, 50.0f);
    for (int l = 0; l < pv::kLaneCount; ++l)
        p.set(pv::laneParam(l, pv::LaneField::on), 0.0f);
    return p;
}

} // namespace

TEST_CASE("Prism Vein Engine stays finite across all 4 engines, MIDI chords, sidechain, and latency modes",
          "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 16384;
    constexpr int block = 256;

    std::vector<float> inL(total), inR(total), scL(total), scR(total), outL(total), outR(total);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double saw = 2.0 * (t * 55.0 - std::floor(t * 55.0)) - 1.0;
        const double sub = std::sin(hba::dsp::kTwoPi * 55.0 * t);
        inL[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * saw + 0.35 * sub);
        inR[static_cast<std::size_t>(i)] = static_cast<float>(0.32 * saw + 0.35 * sub);
        scL[static_cast<std::size_t>(i)] = static_cast<float>(0.3 * std::sin(hba::dsp::kTwoPi * 349.23 * t) +
                                                              0.25 * std::sin(hba::dsp::kTwoPi * 523.25 * t));
        scR[static_cast<std::size_t>(i)] = static_cast<float>(0.3 * std::sin(hba::dsp::kTwoPi * 415.30 * t) +
                                                              0.25 * std::sin(hba::dsp::kTwoPi * 622.25 * t));
    }

    for (int latMode = 0; latMode <= 1; ++latMode) {
        for (int eng = 0; eng < 4; ++eng) {
            pv::Engine engine;
            auto p = pv::Params::defaults();
            p.set(pv::ParamId::engineMode, static_cast<float>(eng));
            p.set(pv::ParamId::latencyMode, static_cast<float>(latMode));
            p.set(pv::ParamId::color, 0.90f);
            p.set(pv::ParamId::decay, 0.55f);
            p.set(pv::ParamId::tame, 0.60f);
            p.set(pv::ParamId::grit, 0.35f);
            engine.setParams(p);
            engine.prepare(sr, block);

            CHECK(engine.latencySamples() ==
                  (latMode == 1 ? 0 : pv::Engine::kFftSize) + pv::Engine::gritLatencySamples(2));

            for (int off = 0; off < total; off += block) {
                if (off == 4096) {
                    engine.noteOn(53, 0.9f);
                    engine.noteOn(56, 0.85f);
                    engine.noteOn(60, 0.9f);
                    engine.noteOn(63, 0.8f);
                    engine.noteOn(67, 0.85f);
                }
                const int n = std::min(block, total - off);
                engine.process(inL.data() + off, inR.data() + off, scL.data() + off, scR.data() + off,
                               outL.data() + off, outR.data() + off, n);
            }

            for (int i = 0; i < total; ++i) {
                REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
                REQUIRE(std::abs(outL[static_cast<std::size_t>(i)]) <= 1.2f);
                REQUIRE(std::abs(outR[static_cast<std::size_t>(i)]) <= 1.2f);
            }
            CHECK(computeRms(outL, 4096) > 0.05);
            CHECK(computeRms(outR, 4096) > 0.05);
        }
    }
}

TEST_CASE("Prism Vein Sub-Safe LR4 bypass keeps 55 Hz sub mono and phase-intact even at 100% Color", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 12288;
    std::vector<float> inL(total), inR(total), outL(total), outR(total);
    for (int i = 0; i < total; ++i) {
        const double s = 0.5 * std::sin(hba::dsp::kTwoPi * 55.0 * static_cast<double>(i) / sr);
        inL[static_cast<std::size_t>(i)] = static_cast<float>(s * 1.1);
        inR[static_cast<std::size_t>(i)] = static_cast<float>(s * 0.7);
    }

    pv::Engine engine;
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::color, 1.0f);
    p.set(pv::ParamId::subLockHz, 120.0f);
    p.set(pv::ParamId::subMono, 1.0f);
    p.set(pv::ParamId::grit, 0.0f);
    p.set(pv::ParamId::airDb, 0.0f);
    engine.setParams(p);
    engine.prepare(sr, 256);

    for (int off = 0; off < total; off += 256)
        engine.process(inL.data() + off, inR.data() + off, nullptr, nullptr, outL.data() + off, outR.data() + off, 256);

    double maxSideErr = 0.0;
    for (int i = 4096; i < total; ++i)
        maxSideErr = std::max(maxSideErr, std::abs(static_cast<double>(outL[static_cast<std::size_t>(i)]) -
                                                   static_cast<double>(outR[static_cast<std::size_t>(i)])));

    const double rmsIn = 0.5 * (computeRms(inL, 4096) + computeRms(inR, 4096));
    const double rmsOut = computeRms(outL, 4096);
    CHECK(rmsOut == Catch::Approx(rmsIn).margin(0.06));
    CHECK(maxSideErr < 0.01);
}

TEST_CASE("Prism Vein Bark Auto-Tame actively and symmetrically attenuates harsh 3.4 kHz resonant spikes", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 16384;
    std::vector<float> inL(total), inR(total), outNoTameL(total), outNoTameR(total), outTamedL(total), outTamedR(total);

    hba::dsp::XorShift32 rng;
    rng.seed(12345u);
    for (int i = 0; i < total; ++i) {
        const double whistle = 0.48 * std::sin(hba::dsp::kTwoPi * 3492.3 * static_cast<double>(i) / sr);
        const double bed = 0.12 * rng.nextBipolar();
        inL[static_cast<std::size_t>(i)] = static_cast<float>(whistle + bed);
        inR[static_cast<std::size_t>(i)] = static_cast<float>(whistle + bed);
    }

    auto runWith = [&](float tameVal, std::vector<float>& oL, std::vector<float>& oR) -> float {
        pv::Engine eng;
        auto p = pv::Params::defaults();
        p.set(pv::ParamId::color, 1.0f);
        p.set(pv::ParamId::tame, tameVal);
        p.set(pv::ParamId::tameFocusHz, 3500.0f);
        p.set(pv::ParamId::tameSelect, 0.85f);
        p.set(pv::ParamId::grit, 0.0f);
        p.set(pv::ParamId::limitOn, 0.0f);
        p.set(pv::ParamId::airDb, 0.0f);
        eng.setParams(p);
        eng.prepare(sr, 256);
        for (int off = 0; off < total; off += 256)
            eng.process(inL.data() + off, inR.data() + off, nullptr, nullptr, oL.data() + off, oR.data() + off, 256);
        return eng.telemetry().tamePeakDb;
    };

    const float cutOff = runWith(0.0f, outNoTameL, outNoTameR);
    const float cutOn = runWith(1.0f, outTamedL, outTamedR);

    CHECK(cutOff < 0.1f);
    CHECK(cutOn > 2.5f);
    CHECK(computeRms(outTamedL, 4096) < computeRms(outNoTameL, 4096) * 0.92);
}

TEST_CASE("Prism Vein MIDI-only mode gates wet cleanly, sustains on CC64, and tracks Pitch Bend", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    pv::Engine engine;
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::pitchSource, static_cast<float>(pv::PitchSource::midi));
    p.set(pv::ParamId::color, 1.0f);
    p.set(pv::ParamId::grit, 0.0f);
    p.set(pv::ParamId::airDb, 0.0f);
    engine.setParams(p);
    engine.prepare(sr, block);

    std::vector<float> inL(block), inR(block), outL(block), outR(block);
    auto fillSaw = [&](int offset) {
        for (int i = 0; i < block; ++i) {
            const double t = static_cast<double>(offset + i) / sr;
            const float s = static_cast<float>(0.35 * (2.0 * (t * 220.0 - std::floor(t * 220.0)) - 1.0));
            inL[static_cast<std::size_t>(i)] = s;
            inR[static_cast<std::size_t>(i)] = s;
        }
    };

    // 1. No MIDI notes held -> midiWaiting == true.
    for (int blk = 0; blk < 16; ++blk) {
        fillSaw(blk * block);
        engine.process(inL.data(), inR.data(), nullptr, nullptr, outL.data(), outR.data(), block);
    }
    CHECK(engine.telemetry().midiWaiting);
    CHECK_FALSE(engine.telemetry().midiActive);

    // 2. Press MIDI chord + engage Sustain Pedal -> midiActive == true even after noteOff.
    engine.noteOn(53, 0.9f);
    engine.noteOn(60, 0.9f);
    engine.setSustainPedal(true);
    engine.setPitchBend(5.0f);
    for (int blk = 0; blk < 16; ++blk) {
        fillSaw((16 + blk) * block);
        engine.process(inL.data(), inR.data(), nullptr, nullptr, outL.data(), outR.data(), block);
    }
    CHECK(engine.telemetry().midiActive);
    CHECK_FALSE(engine.telemetry().midiWaiting);
    CHECK(engine.telemetry().pitchBendSt == Catch::Approx(5.0f).margin(0.25f));

    // Release keys while sustain pedal stays down -> chord stays latched!
    engine.noteOff(53);
    engine.noteOff(60);
    for (int blk = 0; blk < 8; ++blk) {
        fillSaw((32 + blk) * block);
        engine.process(inL.data(), inR.data(), nullptr, nullptr, outL.data(), outR.data(), block);
    }
    CHECK(engine.telemetry().midiActive);

    // Lift sustain pedal -> returns cleanly to midiWaiting!
    engine.setSustainPedal(false);
    for (int blk = 0; blk < 8; ++blk) {
        fillSaw((40 + blk) * block);
        engine.process(inL.data(), inR.data(), nullptr, nullptr, outL.data(), outR.data(), block);
    }
    CHECK(engine.telemetry().midiWaiting);
    CHECK_FALSE(engine.telemetry().midiActive);
}

TEST_CASE("Prism Vein Carrier Morph scales linearly with input level (no quadratic distortion)", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 12288;
    auto runGain = [&](double gain) {
        pv::Engine eng;
        auto p = pv::Params::defaults();
        p.set(pv::ParamId::engineMode, static_cast<float>(pv::EngineMode::carrierMorph));
        p.set(pv::ParamId::color, 1.0f);
        p.set(pv::ParamId::tame, 0.0f);
        p.set(pv::ParamId::grit, 0.0f);
        p.set(pv::ParamId::limitOn, 0.0f);
        p.set(pv::ParamId::airDb, 0.0f);
        eng.setParams(p);
        eng.prepare(sr, 256);

        std::vector<float> inL(total), inR(total), outL(total), outR(total);
        for (int i = 0; i < total; ++i) {
            const double t = static_cast<double>(i) / sr;
            const float x = static_cast<float>(gain * (2.0 * (t * 220.0 - std::floor(t * 220.0)) - 1.0));
            inL[static_cast<std::size_t>(i)] = x;
            inR[static_cast<std::size_t>(i)] = x;
        }
        for (int off = 0; off < total; off += 256)
            eng.process(inL.data() + off, inR.data() + off, nullptr, nullptr, outL.data() + off, outR.data() + off,
                        256);
        return computeRms(outL, 4096);
    };

    const double rmsFull = runGain(0.40);
    const double rmsQuarter = runGain(0.10);
    REQUIRE(rmsFull > 0.05);
    REQUIRE(rmsQuarter > 0.01);
    // Linear scaling means ratio should stay tightly around 4.0 (not 16.0!).
    const double ratio = rmsFull / rmsQuarter;
    CHECK(ratio == Catch::Approx(4.0).margin(0.45));
}

static_assert(sizeof(pv::Engine) < 16384, "pv::Engine must remain stack-safe on 1 MB Windows stacks");

TEST_CASE("Prism Vein Engine switching, Freeze capture, Grit zero-crossing, and multi-rate blocks stay click-free",
          "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int block = 137; // prime odd block size
    pv::Engine engine;
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::demoAudition, 1.0f);
    p.set(pv::ParamId::color, 0.85f);
    engine.setParams(p);
    engine.prepare(sr, block);

    std::vector<float> zero(block, 0.0f), outL(block), outR(block);
    float prevL = 0.0f;
    float maxJump = 0.0f;

    for (int blk = 0; blk < 120; ++blk) {
        if (blk == 30)
            p.set(pv::ParamId::engineMode, static_cast<float>(pv::EngineMode::harmonicComb));
        if (blk == 60)
            p.set(pv::ParamId::engineMode, static_cast<float>(pv::EngineMode::chordLattice));
        if (blk == 80)
            p.set(pv::ParamId::freeze, 1.0f);
        if (blk == 95) {
            p.set(pv::ParamId::freeze, 0.0f);
            p.set(pv::ParamId::grit, 0.0f);
        }
        if (blk == 105)
            p.set(pv::ParamId::grit, 0.45f);
        engine.setParams(p);
        engine.process(zero.data(), zero.data(), nullptr, nullptr, outL.data(), outR.data(), block);
        for (int i = 0; i < block; ++i) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(outR[static_cast<std::size_t>(i)]));
            if (blk >= 10)
                maxJump = std::max(maxJump, std::abs(outL[static_cast<std::size_t>(i)] - prevL));
            prevL = outL[static_cast<std::size_t>(i)];
        }
    }
    // No harsh sample-to-sample discontinuities across mode switch, freeze toggle, or grit 0% sweep
    // (the demo loop's own steepest edge is ~0.055 per sample).
    CHECK(maxJump < 0.08f);

    // Multi-rate stability check (44.1 kHz, 96 kHz, 192 kHz) + Live 0ms real spectrum check.
    for (double testSr : {44100.0, 96000.0, 192000.0}) {
        pv::Engine srEng;
        auto sp = pv::Params::defaults();
        sp.set(pv::ParamId::latencyMode, static_cast<float>(pv::LatencyMode::live0ms));
        srEng.setParams(sp);
        srEng.prepare(testSr, 256);
        std::vector<float> sIn(256), sOutL(256), sOutR(256);
        for (int blk = 0; blk < 24; ++blk) {
            for (int i = 0; i < 256; ++i)
                sIn[static_cast<std::size_t>(i)] =
                    static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 1000.0 * (blk * 256 + i) / testSr));
            srEng.process(sIn.data(), sIn.data(), nullptr, nullptr, sOutL.data(), sOutR.data(), 256);
            for (int i = 0; i < 256; ++i) {
                REQUIRE(std::isfinite(sOutL[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(sOutR[static_cast<std::size_t>(i)]));
            }
        }
        // In Live 0ms, real FFT telemetry must show strong energy around 1 kHz (col ~52) vs 14 kHz (col ~90).
        const auto& tel = srEng.telemetry();
        float midPeak = 0.0f;
        for (int c = 46; c <= 58; ++c)
            midPeak = std::max(midPeak, tel.inSpectrum[static_cast<std::size_t>(c)]);
        CHECK(midPeak > tel.inSpectrum[90] + 0.25f);
    }
}

TEST_CASE("Prism Vein Demo Audition generates stereo audio without external input", "[engine]") {
    pv::Engine engine;
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::demoAudition, 1.0f);
    engine.setParams(p);
    engine.prepare(48000.0, 256);

    std::vector<float> zero(256, 0.0f), outL(8192, 0.0f), outR(8192, 0.0f);
    for (int off = 0; off < 8192; off += 256)
        engine.process(zero.data(), zero.data(), nullptr, nullptr, outL.data() + off, outR.data() + off, 256);

    CHECK(computeRms(outL, 2048) > 0.04);
    CHECK(computeRms(outR, 2048) > 0.04);
}

TEST_CASE("Prism Vein 1x Quality shapes Grit at the base rate with full-strength harmonics", "[engine]") {
    // 375 Hz = 128-sample period at 48 kHz; harmonics 2..12 stay well below Nyquist.
    constexpr double sr = 48000.0;
    constexpr double f0 = 375.0;
    constexpr int total = 32768;
    constexpr int start = 16384;
    constexpr int window = 16384;

    const auto thdDb = [&](int quality) {
        pv::Engine engine;
        const auto params = gritOnlyParams(quality);
        engine.setParams(params);
        engine.prepare(sr, 256, pv::qualityFactor(params));
        std::vector<float> in(total), outL(total), outR(total);
        for (int i = 0; i < total; ++i)
            in[static_cast<std::size_t>(i)] =
                static_cast<float>(0.3 * std::sin(hba::dsp::kTwoPi * f0 * static_cast<double>(i) / sr));
        for (int off = 0; off < total; off += 256)
            engine.process(in.data() + off, in.data() + off, nullptr, nullptr, outL.data() + off, outR.data() + off,
                           256);
        double harmonicPower = 0.0;
        for (int h = 2; h <= 12; ++h) {
            const double m = toneMagnitude(outL, start, window, f0 * h, sr);
            harmonicPower += m * m;
        }
        return 20.0 * std::log10(std::sqrt(harmonicPower) / toneMagnitude(outL, start, window, f0, sr));
    };

    const double thd1x = thdDb(0);
    const double thd2x = thdDb(1);
    const double thd4x = thdDb(2);
    CAPTURE(thd1x, thd2x, thd4x);
    // 1x shapes every base-rate sample: shaping only one of four oversampled sub-samples would read ~9 dB weaker.
    CHECK(std::abs(thd1x - thd4x) < 1.5);
    CHECK(std::abs(thd2x - thd4x) < 1.5);
}

TEST_CASE("Prism Vein spectral engines restart clean after leaving Harmonic Comb", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    for (const auto mode : {pv::EngineMode::chordLattice, pv::EngineMode::carrierMorph, pv::EngineMode::glassFreeze}) {
        pv::Engine engine;
        auto p = pv::Params::defaults();
        p.set(pv::ParamId::engineMode, static_cast<float>(mode));
        p.set(pv::ParamId::decay, 0.0f);
        p.set(pv::ParamId::grit, 0.0f);
        p.set(pv::ParamId::limitOn, 0.0f);
        engine.setParams(p);
        engine.prepare(sr, block);

        hba::dsp::XorShift32 rng;
        rng.seed(0x5eedu);
        std::vector<float> noise(block), zero(block, 0.0f), outL(block), outR(block);
        const auto run = [&](int blocks, bool loud) {
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b) {
                for (auto& v : noise)
                    v = static_cast<float>(0.5 * rng.nextBipolar());
                const float* in = loud ? noise.data() : zero.data();
                engine.process(in, in, nullptr, nullptr, outL.data(), outR.data(), block);
                for (int i = 0; i < block; ++i)
                    peak = std::max(peak, std::max(std::abs(outL[static_cast<std::size_t>(i)]),
                                                   std::abs(outR[static_cast<std::size_t>(i)])));
            }
            return peak;
        };

        run(94, true); // 0.5 s spectral engine on loud noise
        p.set(pv::ParamId::engineMode, static_cast<float>(pv::EngineMode::harmonicComb));
        engine.setParams(p);
        run(47, true);   // STFT stops mid-signal once the comb crossfade completes
        run(375, false); // 2 s of silence lets the comb ring out
        CHECK(run(1, false) < 1.0e-5f);

        p.set(pv::ParamId::engineMode, static_cast<float>(mode));
        engine.setParams(p);
        CAPTURE(static_cast<int>(mode));
        // Silent input must stay silent: no 2-second-old STFT accumulators or spectral tails.
        CHECK(run(19, false) < 1.0e-5f);
    }
}

TEST_CASE("Prism Vein Harmonic Comb reaches its lowest -2 Oct pitch at 192 kHz without clamping", "[engine]") {
    constexpr double sr = 192000.0;
    constexpr int block = 512;
    constexpr int total = 288000; // 1.5 s
    pv::Engine engine;
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::latencyMode, static_cast<float>(pv::LatencyMode::live0ms));
    p.set(pv::ParamId::engineMode, static_cast<float>(pv::EngineMode::harmonicComb));
    p.set(pv::ParamId::octaveShift, 0.0f); // -2 Oct
    p.set(pv::ParamId::color, 1.0f);
    p.set(pv::ParamId::velToColor, 0.0f);
    p.set(pv::ParamId::inHarmMix, 0.0f);
    p.set(pv::ParamId::transientShield, 0.0f);
    p.set(pv::ParamId::grit, 0.0f);
    p.set(pv::ParamId::airDb, 0.0f);
    p.set(pv::ParamId::tame, 0.0f);
    p.set(pv::ParamId::stereoFan, 0.0f);
    p.set(pv::ParamId::decay, 1.0f);
    p.set(pv::ParamId::limitOn, 0.0f);
    p.set(pv::ParamId::subLevelDb, -12.0f);
    p.set(pv::ParamId::subLockHz, 50.0f);
    for (int l = 0; l < pv::kLaneCount; ++l)
        p.set(pv::laneParam(l, pv::LaneField::on), 0.0f);
    engine.setParams(p);
    engine.setChordMask(0x0001u); // C only -> MIDI 24 (32.70 Hz) at -2 Oct
    engine.prepare(sr, block);

    hba::dsp::XorShift32 rng;
    rng.seed(7u);
    std::vector<float> in(total), outL(total), outR(total);
    for (auto& v : in)
        v = static_cast<float>(0.2 * rng.nextBipolar());
    for (int off = 0; off < total; off += block)
        engine.process(in.data() + off, in.data() + off, nullptr, nullptr, outL.data() + off, outR.data() + off,
                       std::min(block, total - off));

    const auto autocorr = [&](int lag) {
        double num = 0.0;
        double den = 0.0;
        for (int i = total / 3; i < total - lag; ++i) {
            const auto a = static_cast<double>(outL[static_cast<std::size_t>(i)]);
            num += a * static_cast<double>(outL[static_cast<std::size_t>(i + lag)]);
            den += a * a;
        }
        return num / den;
    };
    const double atPitch = autocorr(5871);    // 192000 / 32.703 Hz
    const double atOldClamp = autocorr(4088); // the period a 4096-sample ring would clamp to (47 Hz)
    CAPTURE(atPitch, atOldClamp);
    CHECK(atPitch > 0.4);
    CHECK(atOldClamp < 0.2);
}

namespace {

// Live 0ms or STFT path with Color 0 (dry body), no Air/limiter/lanes; Shield and the Sub split stay on so
// the Sub + Transient bypass and the mid/high Grit path must stay aligned.
pv::Params alignmentParams(int quality, bool live, float grit) {
    auto p = pv::Params::defaults();
    p.set(pv::ParamId::quality, static_cast<float>(quality));
    p.set(pv::ParamId::latencyMode, live ? 1.0f : 0.0f);
    p.set(pv::ParamId::color, 0.0f);
    p.set(pv::ParamId::grit, grit);
    p.set(pv::ParamId::airDb, 0.0f);
    p.set(pv::ParamId::limitOn, 0.0f);
    for (int l = 0; l < pv::kLaneCount; ++l)
        p.set(pv::laneParam(l, pv::LaneField::on), 0.0f);
    return p;
}

std::vector<float> renderLeft(const pv::Params& p, const std::vector<float>& in, int block,
                              const pv::Params* switchTo = nullptr, int switchAt = -1) {
    pv::Engine engine;
    engine.setParams(p);
    engine.prepare(48000.0, block, pv::qualityFactor(p));
    const int n = static_cast<int>(in.size());
    std::vector<float> outL(in.size()), outR(in.size());
    for (int off = 0; off < n; off += block) {
        if (switchTo != nullptr && off == switchAt)
            engine.setParams(*switchTo);
        const int count = std::min(block, n - off);
        engine.process(in.data() + off, in.data() + off, nullptr, nullptr, outL.data() + off, outR.data() + off, count);
    }
    return outL;
}

} // namespace

TEST_CASE("Prism Vein Grit keeps latency and phase constant as it crosses 0%", "[engine]") {
    constexpr int total = 32768;
    constexpr int settle = 4096;
    hba::dsp::XorShift32 rng;
    rng.seed(99u);
    std::vector<float> noise(total);
    for (auto& v : noise)
        v = static_cast<float>(0.25 * rng.nextBipolar());
    std::vector<float> impulse(4096, 0.0f);
    impulse[100] = 1.0f;

    for (int quality = 0; quality < 3; ++quality) {
        for (const bool live : {true, false}) {
            const auto off = alignmentParams(quality, live, 0.0f);
            const auto on = alignmentParams(quality, live, 0.0005f);
            CAPTURE(quality, live);

            pv::Engine engine;
            engine.setParams(off);
            engine.prepare(48000.0, 256, pv::qualityFactor(off));
            const int expected =
                (live ? 0 : pv::Engine::kFftSize) + pv::Engine::gritLatencySamples(pv::qualityFactor(off));
            CHECK(engine.latencySamples() == expected);

            // The impulse lands on the reported latency with Grit off and just on.
            for (const auto* params : {&off, &on}) {
                const auto ir = renderLeft(*params, impulse, 256);
                const auto peak =
                    std::max_element(ir.begin(), ir.end(), [](float a, float b) { return std::abs(a) < std::abs(b); });
                CHECK(static_cast<int>(peak - ir.begin()) - 100 == expected);
            }

            // 0.05% Grit is a near-null against 0%: the paths line up (a 5-sample lag would leave a +3 dB residual).
            const auto outOff = renderLeft(off, noise, 256);
            const auto outOn = renderLeft(on, noise, 256);
            double diff = 0.0;
            double ref = 0.0;
            for (int i = settle; i < total; ++i) {
                const double d = static_cast<double>(outOn[static_cast<std::size_t>(i)]) -
                                 static_cast<double>(outOff[static_cast<std::size_t>(i)]);
                diff += d * d;
                ref += static_cast<double>(outOff[static_cast<std::size_t>(i)]) *
                       static_cast<double>(outOff[static_cast<std::size_t>(i)]);
            }
            const double nullDb = 10.0 * std::log10(diff / ref);
            CAPTURE(nullDb);
            CHECK(nullDb < -60.0);

            // Switching 0% -> 0.05% mid-stream never steps away from the 0% render.
            const auto outSwitch = renderLeft(off, noise, 256, &on, 16384);
            double maxDev = 0.0;
            for (int i = 16000; i < 20000; ++i)
                maxDev = std::max(maxDev, std::abs(static_cast<double>(outSwitch[static_cast<std::size_t>(i)]) -
                                                   static_cast<double>(outOff[static_cast<std::size_t>(i)])));
            CAPTURE(maxDev);
            CHECK(maxDev < 1.0e-3);
        }
    }
}

TEST_CASE("Prism Vein output is independent of the host block size with fast lanes", "[engine]") {
    constexpr int total = 24000;
    hba::dsp::XorShift32 rng;
    rng.seed(7u);
    std::vector<float> noise(total);
    for (auto& v : noise)
        v = static_cast<float>(0.3 * rng.nextBipolar());

    for (const auto mode : {pv::EngineMode::harmonicComb, pv::EngineMode::chordLattice}) {
        for (const bool live : {true, false}) {
            auto p = pv::Params::defaults();
            p.set(pv::ParamId::engineMode, static_cast<float>(mode));
            p.set(pv::ParamId::latencyMode, live ? 1.0f : 0.0f);
            p.set(pv::ParamId::color, 1.0f);
            constexpr std::array targets{pv::LaneTarget::decay, pv::LaneTarget::tilt, pv::LaneTarget::fan,
                                         pv::LaneTarget::shift};
            for (int l = 0; l < pv::kLaneCount; ++l) {
                p.set(pv::laneParam(l, pv::LaneField::on), 1.0f);
                p.set(pv::laneParam(l, pv::LaneField::mode), static_cast<float>(pv::LaneMode::freeRun));
                p.set(pv::laneParam(l, pv::LaneField::hz), 3.0f + 2.0f * static_cast<float>(l));
                p.set(pv::laneParam(l, pv::LaneField::depth), 0.8f);
                p.set(pv::laneParam(l, pv::LaneField::target),
                      static_cast<float>(targets[static_cast<std::size_t>(l)]));
            }
            const auto reference = renderLeft(p, noise, 64);
            for (const int block : {137, 512, 2048}) {
                CAPTURE(static_cast<int>(mode), live, block);
                // Lanes run on the control stride, not once per call (which made 512 vs 64 differ by 2.5 dB RMS).
                CHECK(renderLeft(p, noise, block) == reference);
            }
        }
    }
}
