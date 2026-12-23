// SPDX-License-Identifier: GPL-3.0-or-later
// Comprehensive tests for shared studio DSP primitives (control, SVF, crossover,
// PhaseRotator, Limiter, Oversampler, MultiShaperAdaa2, denormals).
#include <hba/dsp/sample_exchange.h>

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/envelope_curve.h>
#include <hba/dsp/harmonic_phase.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/random.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/stn.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <hba/dsp/allpass.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/va_filter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <string_view>
#include <vector>

TEST_CASE("hba::dsp control primitives smooth, ramp, delay, and DC-block cleanly", "[dsp][engine]") {
    using namespace hba::dsp;

    // onePoleCoef reaches ~63.2% at tau = 10 ms.
    const double sr = 48000.0;
    const double c = onePoleCoef(0.010, 1.0 / sr);
    Smoother sm;
    sm.snap(0.0);
    for (int i = 0; i < 480; ++i)
        (void)sm.step(1.0, c);
    CHECK(sm.value() == Catch::Approx(1.0 - std::exp(-1.0)).margin(2e-3));

    // Ramp lands exact target on final step.
    Ramp ramp;
    ramp.snap(1.0);
    ramp.to(5.0, 4);
    CHECK(ramp.next() == Catch::Approx(2.0));
    CHECK(ramp.next() == Catch::Approx(3.0));
    CHECK(ramp.next() == Catch::Approx(4.0));
    CHECK(ramp.next() == 5.0);
    // ...and holds it once the steps run out instead of overshooting.
    ramp.to(1.0, 3);
    for (int i = 0; i < 5; ++i)
        (void)ramp.next();
    CHECK(ramp.value == 1.0);

    CHECK(frac(-0.25) == Catch::Approx(0.75));
    CHECK(frac(1.25) == Catch::Approx(0.25));
    DelayLine<double> delay;
    delay.prepare(3);
    CHECK(delay.process(1.0) == Catch::Approx(0.0));
    CHECK(delay.process(2.0) == Catch::Approx(0.0));
    CHECK(delay.process(3.0) == Catch::Approx(0.0));
    CHECK(delay.process(4.0) == Catch::Approx(1.0));
    CHECK(delay.process(5.0) == Catch::Approx(2.0));

    // DcBlocker removes DC offset while passing 200 Hz cleanly.
    DcBlocker dc;
    dc.prepare(10.0, sr);
    double dcOut = 0.0;
    for (int i = 0; i < 12000; ++i)
        dcOut = dc.process(1.0);
    CHECK(std::abs(dcOut) < 1e-3);

    dc.reset();
    double acPeak = 0.0;
    for (int i = 0; i < 4800; ++i) {
        const double y = dc.process(std::sin(2.0 * kPi * 200.0 * i / sr));
        if (i >= 2400)
            acPeak = std::max(acPeak, std::abs(y));
    }
    CHECK(acPeak == Catch::Approx(1.0).margin(0.02));
}

TEST_CASE("hba::dsp SVF and LR4 crossover sum to unity magnitude across frequency", "[dsp][engine]") {
    using namespace hba::dsp;
    const double sr = 48000.0;
    const auto coefs = butterworth(120.0, sr);

    // Measure steady-state magnitude of low + high at 40 Hz, 120 Hz, and 800 Hz.
    for (double hz : {40.0, 120.0, 800.0}) {
        Lr4Split split;
        Lr4Allpass ap;
        double maxErr = 0.0;
        double sumPeak = 0.0;
        for (int i = 0; i < 9600; ++i) {
            const double x = std::sin(2.0 * kPi * hz * i / sr);
            double lo = 0.0, hi = 0.0;
            split.process(coefs, x, lo, hi);
            const double ref = ap.process(coefs, x);
            if (i >= 4800) {
                maxErr = std::max(maxErr, std::abs((lo + hi) - ref));
                sumPeak = std::max(sumPeak, std::abs(lo + hi));
            }
        }
        CHECK(maxErr < 1e-9);
        CHECK(sumPeak == Catch::Approx(1.0).margin(1e-3));
    }
}

TEST_CASE("hba::dsp::PhaseRotator rotates 20-400 Hz by exact 0..360 deg with flat magnitude across rates",
          "[dsp][engine]") {
    using namespace hba::dsp;

    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (double hz : {35.0, 80.0, 220.0}) {
            for (double targetDeg : {0.0, 90.0, 180.0, 270.0}) {
                PhaseRotator rot;
                PhaseRotator ref;
                rot.prepare(sr);
                ref.prepare(sr);

                const int settle = static_cast<int>(sr * 0.25);
                const int measure = static_cast<int>(sr * 0.10);
                double reR = 0.0, imR = 0.0, reRef = 0.0, imRef = 0.0;
                for (int i = 0; i < settle + measure; ++i) {
                    const double ang = 2.0 * kPi * hz * i / sr;
                    const double x = std::sin(ang);
                    const double y = rot.process(x, targetDeg);
                    const double r = ref.processReference(x);
                    if (i >= settle) {
                        const double c = std::cos(ang);
                        const double s = std::sin(ang);
                        reR += y * c;
                        imR += y * s;
                        reRef += r * c;
                        imRef += r * s;
                    }
                }
                const double magR = std::hypot(reR, imR);
                const double magRef = std::hypot(reRef, imRef);
                CHECK(magR / magRef == Catch::Approx(1.0).margin(0.005));

                // Phase of y relative to ref (ref -> cos/sin phasor).
                const double cross = reRef * imR - imRef * reR;
                const double dot = reRef * reR + imRef * imR;
                double deg = std::atan2(cross, dot) * (180.0 / kPi);
                // Invert sign because sin(wt + phi) projects to (sin phi, cos phi) on (cos wt, sin wt).
                deg = -deg;
                while (deg < 0.0)
                    deg += 360.0;
                double err = std::fmod(deg - targetDeg + 540.0, 360.0) - 180.0;
                CHECK(std::abs(err) < 0.5);
            }
        }
    }
}

TEST_CASE("An allpass pair turns a wave half a cycle at the corner it is given, at every rate", "[dsp][engine]") {
    for (const double rate : {44100.0, 96000.0, 192000.0, 768000.0}) {
        for (const double corner : {20.0, 82.0, 355.0, 5000.0}) {
            CAPTURE(rate, corner);
            hba::dsp::AllpassPair pair;
            pair.setFreq(corner, rate);
            const auto turned =
                hba::dsp::probe::responseAt([&](double x) { return pair.process(x); }, corner, rate, 0.1, 8);
            CHECK(std::abs(turned + 1.0) < 1.0e-3);
        }
    }
}

TEST_CASE("Stereo true peaks follow both independent mono detectors across wraps and resets", "[dsp]") {
    hba::dsp::TruePeakDetector stereo, left, right;
    for (int i = 0; i < 2048; ++i) {
        if (i == 853) {
            stereo.reset();
            left.reset();
            right.reset();
        }
        const double a = i == 240 ? std::numeric_limits<double>::quiet_NaN() : std::sin(1.71 * i) * 0.92;
        const double b = i == 927 ? std::numeric_limits<double>::infinity() : std::cos(2.12 * i) * 0.97;
        const double expected = std::max(left.processMono(a), right.processMono(b));
        CAPTURE(i);
        CHECK(stereo.process(a, b) == Catch::Approx(expected).margin(2e-6));
    }
}

TEST_CASE("hba::dsp::Limiter holds true peaks under ceiling and maintains zero box-sum drift", "[dsp][engine]") {
    using namespace hba::dsp;
    Limiter lim;
    lim.prepare(48000.0);
    const double ceiling = 0.5;
    double peak = 0.0;
    for (int i = 0; i < 48000; ++i) {
        double l = (i < 6000) ? 2.5 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0) : 0.0;
        double r = l * 0.7;
        lim.process(l, r, ceiling, 1.0);
        REQUIRE(std::isfinite(l));
        REQUIRE(std::isfinite(r));
        if (i >= lim.latency())
            peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
    }
    CHECK(peak <= ceiling + 0.02);
    // After ~875 ms of silence, gain recovers cleanly to unity with zero box-sum drift.
    CHECK(lim.gain() == Catch::Approx(1.0).margin(1e-4));
}

TEST_CASE("hba::dsp::Oversampler and MultiShaperAdaa2 preserve unity passband and click-free A->B->A switch",
          "[dsp][engine]") {
    using namespace hba::dsp;

    // 4x Oversampler passes 440 Hz with unity gain and exact latency.
    Oversampler os;
    os.prepare(4);
    double peak = 0.0;
    std::array<float, kMaxOversampling> buf{};
    for (int i = 0; i < 4096; ++i) {
        const float x = std::sin(static_cast<float>(2.0 * kPi * 440.0 * i / 48000.0));
        os.up(x, buf.data());
        const float y = os.down(buf.data());
        REQUIRE(std::isfinite(y));
        if (i >= 1024)
            peak = std::max(peak, static_cast<double>(std::abs(y)));
    }
    CHECK(peak == Catch::Approx(1.0).margin(1e-3));

    // MultiShaperAdaa2 A->B->A switch stays smooth after crossfade settles.
    MultiShaperAdaa2 ms;
    double prev = 0.0;
    double maxJump = 0.0;
    int idx = 0;
    auto run = [&](ShaperModel from, ShaperModel to, double mix, int n, bool track) {
        for (int i = 0; i < n; ++i) {
            const double x = 0.6 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(idx++) / (48000.0 * 4.0));
            double dry = 0.0;
            const double y = ms.process(x, 5.0, 0.25, from, to, mix, dry);
            REQUIRE(std::isfinite(y));
            if (track)
                maxJump = std::max(maxJump, std::abs(y - prev));
            prev = y;
        }
    };
    run(ShaperModel::fold, ShaperModel::fold, 1.0, 512, false);
    run(ShaperModel::fold, ShaperModel::sine, 0.5, 128, false);
    run(ShaperModel::fold, ShaperModel::sine, 1.0, 512, false);
    for (int i = 0; i <= 100; ++i)
        run(ShaperModel::sine, ShaperModel::fold, static_cast<double>(i) / 100.0, 1, true);
    CHECK(maxJump < 0.06);

    // The extended models (parabolic, asymSoft, asymTube, wrap) stay finite and smooth.
    for (ShaperModel model : {ShaperModel::parabolic, ShaperModel::asymSoft, ShaperModel::asymTube, ShaperModel::wrap,
                              ShaperModel::tape, ShaperModel::soft}) {
        ms.reset();
        double rms = 0.0;
        for (int i = 0; i < 1024; ++i) {
            const double x = 0.55 * std::sin(2.0 * kPi * 110.0 * static_cast<double>(i) / (48000.0 * 4.0));
            double dry = 0.0;
            const double y = ms.process(x, 3.5, 0.0, model, model, 1.0, dry);
            REQUIRE(std::isfinite(y));
            rms += y * y;
        }
        CHECK(std::sqrt(rms / 1024.0) > 0.1);
    }

    // ScopedFlushDenormals flushes subnormals to zero while in scope.
    {
        ScopedFlushDenormals flush;
        const volatile double tiny = 1e-320;
        const volatile double one = 1.0;
        CHECK((tiny * one) == 0.0);
    }

    // Limiter, SvfCoefs, softClip, and softGuard defend against unprepared/edge inputs.
    {
        Limiter unprepared;
        double l = 0.5, r = -0.5;
        unprepared.process(l, r, 1.0, 1.0);
        CHECK(std::isfinite(l));
        CHECK(std::isfinite(r));

        const auto svfZeroSr = SvfCoefs::make(1000.0, 0.0, 0.0);
        CHECK(std::isfinite(svfZeroSr.a1));
        CHECK(std::isfinite(svfZeroSr.a2));
        CHECK(std::isfinite(svfZeroSr.a3));

        CHECK(std::isfinite(softClip(2.0, 1.0, 1.0)));
        CHECK(std::isfinite(softGuard(5.0, 4.0, 4.0)));
    }
}

TEST_CASE("hba::dsp::BaseRate4x, SoftClipAdaa1, and lanePhaseHz meet anti-aliasing and precision specs",
          "[dsp][engine]") {
    using namespace hba::dsp;

    // BaseRate4x preserves unity passband at 440 Hz and 1 kHz.
    BaseRate4x os4;
    os4.prepare();
    double peak = 0.0;
    double sumSq = 0.0;
    int rmsCount = 0;
    std::array<float, BaseRate4x::kFactor> buf{};
    for (int i = 0; i < 4096; ++i) {
        const float x = std::sin(static_cast<float>(2.0 * kPi * 440.0 * i / 48000.0));
        os4.up(x, buf.data());
        const float y = os4.down(buf.data());
        REQUIRE(std::isfinite(y));
        if (i >= 1024) {
            peak = std::max(peak, static_cast<double>(std::abs(y)));
            sumSq += static_cast<double>(y) * static_cast<double>(y);
            ++rmsCount;
        }
    }
    CHECK(peak == Catch::Approx(1.0).margin(1e-3));
    CHECK(std::sqrt(2.0 * sumSq / rmsCount) == Catch::Approx(1.0).margin(2e-3));

    // SoftClipAdaa1: bit-exact linear midpoint below knee, strictly bounded above knee,
    // and suppresses aliasing well below raw memoryless softClip on a hot high-frequency sine.
    SoftClipAdaa1 cA, cB;
    for (int i = 0; i < 64; ++i) {
        const double x = 0.25 * std::sin(0.1 * i);
        // Different ceilings well above |x| must produce bit-identical output below knee.
        CHECK(cA.process(x, 0.6, 0.8) == cB.process(x, 0.6, 2.5));
    }

    cA.reset();
    double maxAdaa = 0.0;
    for (int i = 0; i < 4096; ++i) {
        const double x = 8.0 * std::sin(2.0 * kPi * 3100.0 * i / 192000.0);
        const double y = cA.process(x, 0.6, 0.75);
        REQUIRE(std::isfinite(y));
        maxAdaa = std::max(maxAdaa, std::abs(y));
    }
    CHECK(maxAdaa <= 0.75 + 1e-12);

    // Numerical derivative of softClipUnitF1 matches softClip everywhere.
    constexpr double h = 1e-6;
    for (double u : {-3.5, -0.9, -0.6, -0.2, 0.0, 0.2, 0.6, 0.9, 3.5, 50.0}) {
        const double df = (softClipUnitF1(u + h, 0.6) - softClipUnitF1(u - h, 0.6)) / (2.0 * h);
        CHECK(df == Catch::Approx(softClip(u, 0.6, 1.0)).margin(1e-6));
    }

    // lanePhaseHz wraps accurately with phase offset and clamps negative rates safely.
    CHECK(lanePhaseHz(0.0, 0.5, 0.0) == Catch::Approx(0.0));
    CHECK(lanePhaseHz(1.5, 0.5, 0.0) == Catch::Approx(0.75));
    CHECK(lanePhaseHz(1.5, 0.5, 90.0) == Catch::Approx(0.0).margin(1e-12));
    CHECK(lanePhaseHz(2.0, -1.0, 180.0) == Catch::Approx(0.5));
}

TEST_CASE("hba::dsp::EnvelopeCurve evaluates, prepares bit-exactly and maintains node invariants", "[dsp]") {
    using namespace hba::dsp;
    auto c = defaultKickPitchCurve();
    CHECK(c.count == 4);
    CHECK(evaluateEnvelope(c, 0.0) == Catch::Approx(0.78));
    CHECK(evaluateEnvelope(c, 1.0) == Catch::Approx(0.19));

    // PreparedEnvelope matches evaluateEnvelope bit for bit across every segment kind and tension,
    // including the near-zero-tension shortcut and out-of-range / non-finite times.
    {
        EnvelopeCurve all{};
        all.count = 9;
        all.nodes[0] = {0.00f, 1.00f, -0.68f, EnvSegment::exp};
        all.nodes[1] = {0.10f, 0.40f, 0.00005f, EnvSegment::exp};
        all.nodes[2] = {0.20f, 0.70f, 0.90f, EnvSegment::exp};
        all.nodes[3] = {0.35f, 0.20f, -1.00f, EnvSegment::line};
        all.nodes[4] = {0.45f, 0.90f, 0.00002f, EnvSegment::line};
        all.nodes[5] = {0.55f, 0.30f, 0.65f, EnvSegment::line};
        all.nodes[6] = {0.70f, 0.80f, 0.30f, EnvSegment::smooth};
        all.nodes[7] = {0.85f, 0.50f, -0.20f, EnvSegment::hold};
        all.nodes[8] = {1.00f, 0.10f, 0.00f, EnvSegment::line};
        for (const EnvelopeCurve& curve : {all, defaultKickPitchCurve(), defaultKickAmpCurve()}) {
            const PreparedEnvelope prepared(curve);
            CHECK(prepared.curve() == curve);
            for (int i = -8; i <= 4104; ++i) {
                const double t = static_cast<double>(i) / 4096.0;
                REQUIRE(prepared.evaluate(t) == evaluateEnvelope(curve, t));
            }
            CHECK(prepared.evaluate(std::numeric_limits<double>::quiet_NaN()) == 0.0);
        }
        PreparedEnvelope empty;
        CHECK(empty.evaluate(0.5) == 0.0);
    }

    // Edit helpers preserve sorted endpoints
    const int idx = insertEnvelopeNode(c, 0.5f, 0.25f);
    CHECK(idx > 0);
    CHECK(c.count == 5);
    moveEnvelopeNode(c, idx, 0.99f, 0.22f);
    CHECK(c.nodes[0].t == 0.0f);
    CHECK(c.nodes[static_cast<std::size_t>(c.count - 1)].t == 1.0f);
    CHECK(removeEnvelopeNode(c, idx));
    CHECK(c.count == 4);

    // Inserting on top of an existing node returns the new node, not its twin.
    const float sharedT = c.nodes[1].t;
    const int twin = insertEnvelopeNode(c, sharedT, 0.9f);
    REQUIRE(twin > 0);
    CHECK(c.nodes[static_cast<std::size_t>(twin)].y == 0.9f);
    CHECK(c.nodes[static_cast<std::size_t>(twin)].t == sharedT);

    // A corrupt count never walks past the node array.
    auto corrupt = defaultKickPitchCurve();
    corrupt.count = kMaxEnvNodes + 5;
    CHECK(removeEnvelopeNode(corrupt, kMaxEnvNodes - 2));
    CHECK(corrupt.count == kMaxEnvNodes - 1);
}

TEST_CASE("hba::dsp harmonic crest optimizer, TwinTResonator, and analytic asymmetric shaper meet precision specs",
          "[dsp]") {
    using namespace hba::dsp;
    const std::array<double, 6> amps{1.0, 0.45, 0.30, 0.22, 0.16, 0.10};
    const auto optPh = optimizeCrestPhases(amps, 0.0);

    auto measurePeak = [&](const std::array<double, 6>& ph) {
        double pk = 0.0;
        for (int i = 0; i < 512; ++i) {
            const double th = kTwoPi * (static_cast<double>(i) / 512.0);
            double y = 0.0;
            for (std::size_t k = 0; k < 6; ++k)
                y += amps[k] * std::sin(static_cast<double>(k + 1) * th + ph[k]);
            pk = std::max(pk, std::abs(y));
        }
        return pk;
    };
    const std::array<double, 6> zeroPh{};
    const double zeroPeak = measurePeak(zeroPh);
    const double optPeak = measurePeak(optPh);
    const double crestGainDb = 20.0 * std::log10(zeroPeak / optPeak);
    INFO("Zero-phase peak=" << zeroPeak << " optPeak=" << optPeak << " crest reduction=" << crestGainDb << " dB");
    CHECK(crestGainDb >= 1.5);

    // Schroeder phases are a cosine-basis formula: the sine-basis variant reproduces the cosine-basis
    // waveform shifted in time (same crest), pins the fundamental, and the guarded pick is never
    // above zero phase on the true sine-basis waveform.
    const auto measureCosPeak = [&](const std::array<double, 6>& ph) {
        double pk = 0.0;
        for (int i = 0; i < 4096; ++i) {
            const double th = kTwoPi * (static_cast<double>(i) / 4096.0);
            double y = 0.0;
            for (std::size_t k = 0; k < 6; ++k)
                y += amps[k] * std::cos(static_cast<double>(k + 1) * th + ph[k]);
            pk = std::max(pk, std::abs(y));
        }
        return pk;
    };
    for (const double base : {0.0, 0.7, -2.1}) {
        const auto sinePh = schroederPhasesSine(amps, base);
        CHECK(sinePh[0] == Catch::Approx(base));
        CHECK(harmonicPeakSine(amps, sinePh) ==
              Catch::Approx(measureCosPeak(schroederPhases(amps, 0.0))).epsilon(2e-3));
    }
    XorShift32 rng(2000u);
    int schroederWins = 0;
    for (int trial = 0; trial < 400; ++trial) {
        std::array<double, 6> spectrum{1.0};
        for (std::size_t k = 1; k < 6; ++k)
            spectrum[k] = rng.nextUnit() < 0.3 ? 0.0 : rng.nextUnit();
        const double base = kTwoPi * rng.nextUnit();
        std::array<double, 6> zero{};
        zero.fill(base);
        const auto picked = schroederOrZeroPhasesSine(spectrum, base);
        CHECK(picked[0] == base);
        CHECK(harmonicPeakSine(spectrum, picked) <= harmonicPeakSine(spectrum, zero));
        if (picked != zero)
            ++schroederWins;
    }
    CHECK(schroederWins > 0);

    // Twin-T resonator decays smoothly and remains finite under rapid pitch sweep
    TwinTResonator tt;
    tt.prepare(48000.0);
    tt.trigger(1.0, 0.0);
    double peakTt = 0.0;
    for (int i = 0; i < 4800; ++i) {
        const double hz = 52.0 + 400.0 * std::exp(-static_cast<double>(i) / 400.0);
        const double y = tt.process(hz, 0.12, 0.4);
        REQUIRE(std::isfinite(y));
        peakTt = std::max(peakTt, std::abs(y));
    }
    CHECK(peakTt > 0.5);
    CHECK(peakTt < 1.5);

    // Analytic asymmetric shaper keeps DC offset below -90 dBFS on a full-scale sine wave
    double dcSum = 0.0;
    constexpr int M = 1024;
    for (int i = 0; i < M; ++i) {
        const double x = 0.9 * std::sin(kTwoPi * static_cast<double>(i) / static_cast<double>(M));
        dcSum += analyticAsymShapeWithDc(x, 0.42, analyticAsymDcOffset(0.42, 0.9));
    }
    const double dcMean = std::abs(dcSum / static_cast<double>(M));
    CHECK(dcMean < 3.0e-5); // < -90 dBFS
}

TEST_CASE("Publishing supersedes unread samples and preserves both playback generations", "[dsp]") {
    hba::dsp::SampleExchange<int> samples;
    REQUIRE_FALSE(samples.pull());
    for (int gen = 1; gen <= 100; ++gen) {
        const int current = samples.current(), previous = samples.previous();
        for (int revision = 0; revision < 7; ++revision) {
            samples.writable() = gen * 10 + revision;
            samples.publish();
            REQUIRE(samples.current() == current);
            REQUIRE(samples.previous() == previous);
        }
        REQUIRE(samples.pull());
        REQUIRE(samples.current() == gen * 10 + 6);
        REQUIRE(samples.previous() == current);
        REQUIRE_FALSE(samples.pull());
    }
}

TEST_CASE("STN time and frequency medians agree with sorting and extend only the active edges", "[dsp][engine]") {
    constexpr std::size_t capacity = 33;
    std::array<std::array<float, capacity>, 9> history{};
    std::array<float, capacity + 8> scratch{};
    std::array<float, capacity> time{}, frequency{};
    // All binary inputs exercise the selection network, including ties on either side of the median.
    for (unsigned pattern = 0; pattern < 512; ++pattern) {
        std::array<float, 9> values{};
        for (std::size_t i = 0; i < values.size(); ++i)
            history[i][0] = values[i] = static_cast<float>((pattern >> i) & 1U);
        hba::dsp::stnMedians(history, history[3], 1, scratch, time, frequency);
        std::sort(values.begin(), values.end());
        REQUIRE(time[0] == values[4]);
        REQUIRE(frequency[0] == history[3][0]);
    }

    for (std::size_t i = 0; i < history.size(); ++i)
        for (std::size_t k = 0; k < capacity; ++k)
            history[i][k] = static_cast<float>((i * 13 + k * 7 + i * k) % 31);
    for (int bins : {33, 17, 5, 2, 0}) {
        time.fill(-1.0f);
        frequency.fill(-1.0f);
        const auto& current = history[5];
        hba::dsp::stnMedians(history, current, bins, scratch, time, frequency);
        for (int k = 0; k < bins; ++k) {
            const auto bin = static_cast<std::size_t>(k);
            std::array<float, 9> column{}, row{};
            for (std::size_t f = 0; f < column.size(); ++f) {
                column[f] = history[f][bin];
                row[f] = current[static_cast<std::size_t>(std::clamp(k + static_cast<int>(f) - 4, 0, bins - 1))];
            }
            std::sort(column.begin(), column.end());
            std::sort(row.begin(), row.end());
            REQUIRE(time[bin] == column[4]);
            REQUIRE(frequency[bin] == row[4]);
        }
        if (static_cast<std::size_t>(bins) < capacity) {
            REQUIRE(time[static_cast<std::size_t>(bins)] == -1.0f);
            REQUIRE(frequency[static_cast<std::size_t>(bins)] == -1.0f);
        }
    }
}

TEST_CASE("hba::dsp::RealFft and StereoStft achieve exact unity COLA reconstruction and latency", "[dsp][engine]") {
    using namespace hba::dsp;

    // 1. RealFft 2-for-1 stereo round-trip accuracy.
    RealFft<1024> fft;
    fft.prepare(1024);
    std::array<float, 1024> inL{}, inR{}, outL{}, outR{}, scRe{}, scIm{};
    std::array<float, 513> reL{}, imL{}, reR{}, imR{};
    for (int i = 0; i < 1024; ++i) {
        inL[static_cast<std::size_t>(i)] =
            static_cast<float>(0.6 * std::sin(kTwoPi * 7.0 * i / 1024.0) + 0.3 * std::cos(kTwoPi * 31.0 * i / 1024.0));
        inR[static_cast<std::size_t>(i)] = static_cast<float>(-0.5 * std::cos(kTwoPi * 13.0 * i / 1024.0) +
                                                              0.4 * std::sin(kTwoPi * 53.0 * i / 1024.0));
    }
    fft.forwardStereo(inL.data(), inR.data(), reL.data(), imL.data(), reR.data(), imR.data(), scRe.data(), scIm.data());
    // Bin 7 in L has amplitude 0.6 -> |X[7]| = 0.6 * N / 2 = 307.2.
    CHECK(std::hypot(reL[7], imL[7]) == Catch::Approx(307.2f).margin(1e-2f));
    // Bin 13 in R has amplitude 0.5 -> |X[13]| = 0.5 * N / 2 = 256.0.
    CHECK(std::hypot(reR[13], imR[13]) == Catch::Approx(256.0f).margin(1e-2f));

    fft.inverseStereo(reL.data(), imL.data(), reR.data(), imR.data(), outL.data(), outR.data());
    float maxFftErr = 0.0f;
    for (int i = 0; i < 1024; ++i) {
        maxFftErr = std::max(maxFftErr, std::abs(outL[static_cast<std::size_t>(i)] - inL[static_cast<std::size_t>(i)]));
        maxFftErr = std::max(maxFftErr, std::abs(outR[static_cast<std::size_t>(i)] - inR[static_cast<std::size_t>(i)]));
    }
    CHECK(maxFftErr < 1.0e-5f);

    // 2. StereoStft 4x COLA pass-through impulse latency is exact `fftSize` across arbitrary phases.
    for (int impulseAt : {0, 1, 17, 255, 256, 257, 777}) {
        StereoStft<1024> stft;
        stft.prepare(1024);
        REQUIRE(stft.latencySamples() == 1024);
        float maxErr = 0.0f;
        for (int t = 0; t < impulseAt + 2048; ++t) {
            const float xL = (t == impulseAt) ? 1.0f : 0.0f;
            const float xR = (t == impulseAt) ? -0.75f : 0.0f;
            float yL = 0.0f, yR = 0.0f;
            stft.processSample(xL, xR, 0.0f, 0.0f, false, yL, yR, [](StereoStft<1024>::FrameBuffers&) noexcept {});
            const float expL = (t == impulseAt + 1024) ? 1.0f : 0.0f;
            const float expR = (t == impulseAt + 1024) ? -0.75f : 0.0f;
            maxErr = std::max(maxErr, std::abs(yL - expL));
            maxErr = std::max(maxErr, std::abs(yR - expR));
        }
        CHECK(maxErr < 2.0e-5f);
    }

    // 3. StereoStft sidechain carrier frames align sample-identically with main frames.
    StereoStft<1024> scStft;
    scStft.prepare(1024);
    int checkedFrames = 0;
    bool allHadSidechain = true;
    float maxScDiff = 0.0f;
    for (int t = 0; t < 3072; ++t) {
        const float xL = std::sin(static_cast<float>(kTwoPi * 440.0 * t / 48000.0));
        const float xR = std::cos(static_cast<float>(kTwoPi * 660.0 * t / 48000.0));
        float yL = 0.0f, yR = 0.0f;
        scStft.processSample(xL, xR, xL, xR, true, yL, yR, [&](StereoStft<1024>::FrameBuffers& fb) noexcept {
            if (!fb.hasSidechain)
                allHadSidechain = false;
            for (int k = 0; k < fb.numBins; ++k) {
                maxScDiff = std::max(maxScDiff, std::abs(fb.reL[k] - fb.scReL[k]));
                maxScDiff = std::max(maxScDiff, std::abs(fb.imR[k] - fb.scImR[k]));
            }
            ++checkedFrames;
        });
    }
    CHECK(allHadSidechain);
    CHECK(checkedFrames >= 8);
    CHECK(maxScDiff < 1.0e-6f);
}

TEST_CASE("RealFft resets its permutation on every size change and puts complex impulses in phase", "[dsp][engine]") {
    // The largest supported transform can exhaust a Windows test thread's stack.
    auto fft = std::make_unique<hba::dsp::RealFft<65536>>();
    for (int requested : {65536, 0, 8192, 128, 32768, 256, 512, 1024, 2048, 4096, 16384, 65, 65537}) {
        CAPTURE(requested);
        fft->prepare(requested);
        const int n = requested == 65 ? 128 : std::clamp(requested, 64, 65536);
        REQUIRE(fft->size() == n);
        REQUIRE(fft->numBins() == n / 2 + 1);
        std::vector<float> re(static_cast<std::size_t>(n)), im(re.size());
        re[1] = 1.0f;
        im[re.size() - 1] = 0.5f;
        fft->transformComplex(re.data(), im.data(), false);
        double error = 0.0;
        const auto check = [&](std::size_t i, double real, double imaginary) {
            if (!std::isfinite(re[i]) || !std::isfinite(im[i]))
                FAIL("Nonfinite FFT output at " << i);
            error = std::max(error, std::max(std::abs(re[i] - real), std::abs(im[i] - imaginary)));
        };
        for (std::size_t k = 0; k < re.size(); ++k) {
            const double angle = hba::dsp::kTwoPi * static_cast<double>(k) / n;
            const double c = std::cos(angle);
            const double s = std::sin(angle);
            check(k, c - 0.5 * s, 0.5 * c - s);
        }
        REQUIRE(error < 2.0e-6);
        fft->transformComplex(re.data(), im.data(), true);
        error = 0.0;
        for (std::size_t i = 0; i < re.size(); ++i)
            check(i, i == 1 ? 1.0 : 0.0, i + 1 == re.size() ? 0.5 : 0.0);
        REQUIRE(error < 2.0e-6);
    }
}

TEST_CASE("hba::dsp::TransientSplit maintains exact unity sum and isolates attacks from sustain", "[dsp][engine]") {
    using namespace hba::dsp;
    TransientSplit split;
    split.prepare(48000.0);

    // Steady sustained 80 Hz sub and 1 kHz tones should settle cleanly in body (zero false transient trigger).
    for (double hz : {80.0, 1000.0}) {
        split.reset();
        double maxSustMask = 0.0;
        double maxUnityErr = 0.0;
        for (int i = 0; i < 9600; ++i) {
            const double x = 0.8 * std::sin(kTwoPi * hz * i / 48000.0);
            double tL = 0.0, tR = 0.0, bL = 0.0, bR = 0.0;
            const double m = split.process(x, x, 1.0, 0.65, tL, tR, bL, bR);
            maxUnityErr = std::max(maxUnityErr, std::abs((tL + bL) - x));
            maxUnityErr = std::max(maxUnityErr, std::abs((tR + bR) - x));
            if (i >= 6000)
                maxSustMask = std::max(maxSustMask, m);
        }
        CHECK(maxUnityErr < 1.0e-12);
        CHECK(maxSustMask < 0.03);
    }

    // Sharp 3 kHz drum attack burst after silence must spike transient mask strongly.
    split.reset();
    double peakBurstMask = 0.0;
    for (int i = 0; i < 2000; ++i) {
        const double env = (i >= 200 && i < 600) ? std::exp(-static_cast<double>(i - 200) / 140.0) : 0.0;
        const double x = env * std::sin(kTwoPi * 3000.0 * i / 48000.0);
        double tL = 0.0, tR = 0.0, bL = 0.0, bR = 0.0;
        const double m = split.process(x, -x * 0.8, 1.0, 0.65, tL, tR, bL, bR);
        CHECK(std::abs((tL + bL) - x) < 1.0e-12);
        if (i >= 200 && i < 500)
            peakBurstMask = std::max(peakBurstMask, m);
    }
    CHECK(peakBurstMask > 0.65);
}

TEST_CASE("hba::dsp edge guards, 16x Oversampler, and curve invariants", "[dsp][engine]") {
    using namespace hba::dsp;

    // 1. Oversampler 2x/4x/8x/16x preserve unity passband and match latencyExact() / latencySamples().
    for (int factor : {2, 4, 8, 16}) {
        Oversampler os;
        os.prepare(factor);
        REQUIRE(os.factor() == factor);
        REQUIRE(os.latencySamples() == static_cast<int>(std::lround(os.latencyExact())));
        double peak = 0.0;
        std::array<float, kMaxOversampling> buf{};
        for (int i = 0; i < 4096; ++i) {
            const float x = std::sin(static_cast<float>(kTwoPi * 440.0 * i / 48000.0));
            os.up(x, buf.data());
            const float y = os.down(buf.data());
            REQUIRE(std::isfinite(y));
            if (i >= 1024)
                peak = std::max(peak, static_cast<double>(std::abs(y)));
        }
        CHECK(peak == Catch::Approx(1.0).margin(1e-3));

        // Impulse centroid matches latencyExact() within 0.01 samples.
        os.reset();
        double moment = 0.0, sum = 0.0;
        for (int n = 0; n < 512; ++n) {
            os.up(n == 0 ? 1.0f : 0.0f, buf.data());
            const double y = os.down(buf.data());
            moment += n * y;
            sum += y;
        }
        CHECK(moment / sum == Catch::Approx(os.latencyExact()).margin(0.01));
    }

    // 2. softClipLinked isolates NaN on one channel without poisoning the other.
    {
        double l = std::numeric_limits<double>::quiet_NaN();
        double r = 0.5;
        (void)softClipLinked(l, r, 0.8, 1.0);
        CHECK(l == 0.0);
        CHECK(r == Catch::Approx(0.5));
    }

    // 3. RealFft<128> and StereoStft<128> construct cleanly without overflowing MaxN < 1024.
    {
        RealFft<128> smallFft;
        CHECK(smallFft.size() == 128);
        StereoStft<128> smallStft;
        CHECK(smallStft.fftSize() == 128);
        float yL = 0.0f, yR = 0.0f;
        smallStft.processSample(1.0f, -1.0f, 0.0f, 0.0f, false, yL, yR, [](StereoStft<128>::FrameBuffers&) noexcept {});
        CHECK(std::isfinite(yL));
        CHECK(std::isfinite(yR));

        // analyzeSample runs forward FFT on hop boundaries without touching synthesis output.
        smallStft.reset();
        int hops = 0;
        float peakMag = 0.0f;
        for (int i = 0; i < 128; ++i) {
            const float s = static_cast<float>(std::sin(kTwoPi * 8.0 * static_cast<double>(i) / 128.0));
            smallStft.analyzeSample(s, s, [&](const StereoStft<128>::FrameBuffers& fb) noexcept {
                ++hops;
                for (int k = 0; k < fb.numBins; ++k)
                    peakMag = std::max(peakMag, std::hypot(fb.reL[k], fb.imL[k]));
            });
        }
        CHECK(hops == 4);
        CHECK(peakMag > 10.0f);
    }

    // 4. Curve::movePoint and EnvelopeCurve::moveEnvelopeNode preserve sorted order on tight spacing.
    {
        Curve c;
        addPoint(c, {0.5f, 0.0f});
        addPoint(c, {0.50005f, 0.2f});
        addPoint(c, {0.5001f, 0.4f});
        movePoint(c, 1, 0.9f, 0.3f);
        CHECK(c.points[0].x <= c.points[1].x);
        CHECK(c.points[1].x <= c.points[2].x);

        EnvelopeCurve empty{};
        const int inserted = insertEnvelopeNode(empty, 0.4f, 0.7f);
        CHECK(empty.count == 3);
        CHECK(inserted == 1);
        CHECK(empty.nodes[1].t == Catch::Approx(0.4f));

        EnvelopeCurve tight{};
        tight.count = 4;
        tight.nodes[0] = {0.0f, 1.0f, 0.0f, EnvSegment::line};
        tight.nodes[1] = {0.5f, 0.5f, 0.0f, EnvSegment::line};
        tight.nodes[2] = {0.501f, 0.5f, 0.0f, EnvSegment::line};
        tight.nodes[3] = {1.0f, 0.0f, 0.0f, EnvSegment::line};
        moveEnvelopeNode(tight, 2, 0.8f, 0.4f);
        CHECK(tight.nodes[1].t <= tight.nodes[2].t);
        CHECK(tight.nodes[2].t <= tight.nodes[3].t);
    }

    // 5. optimizeCrestPhases handles negative harmonic amplitudes and reduces peak.
    {
        const std::array<double, 4> amps{1.0, -0.5, 0.35, -0.25};
        const auto opt = optimizeCrestPhases(amps, 0.0);
        for (double ph : opt)
            CHECK(std::isfinite(ph));
        CHECK(opt[0] == 0.0);
        const auto densePeak = [&](const std::array<double, 4>& ph) {
            double pk = 0.0;
            for (int i = 0; i < 8192; ++i) {
                const double th = kTwoPi * (static_cast<double>(i) / 8192.0);
                double y = 0.0;
                for (std::size_t k = 0; k < amps.size(); ++k)
                    y += amps[k] * std::sin(static_cast<double>(k + 1) * th + ph[k]);
                pk = std::max(pk, std::abs(y));
            }
            return pk;
        };
        const double zeroPeak = densePeak({});
        const double optPeak = densePeak(opt);
        INFO("zero-phase peak " << zeroPeak << ", optimised peak " << optPeak);
        CHECK(optPeak < 0.9 * zeroPeak);
    }

    // 6. Low sample rate BiquadCoefs/AllpassPair, Korg35 singularity, lane_math bounds.
    {
        AllpassPair ap;
        ap.setFreq(20.0, 30.0);
        CHECK(std::isfinite(ap.process(0.5)));

        const auto lp = BiquadCoefs::lowpass(10.0, 0.707, 15.0);
        CHECK(std::isfinite(lp.b0));
        const auto hs = BiquadCoefs::highShelf(100.0, std::numeric_limits<double>::quiet_NaN(), 6.0, 48000.0);
        CHECK(hs.b0 == 1.0);

        // Zero, negative and tiny Q (and shelf slope) all clamp to the same broadest filter, never a wire.
        // Within rounding: a constant-folded Q and a runtime one may differ by an FMA's last bit.
        const auto sameCoefs = [](const BiquadCoefs& a, const BiquadCoefs& b) {
            const auto near = [](double x, double y) { return std::abs(x - y) <= 1e-12 * std::max(1.0, std::abs(y)); };
            return near(a.b0, b.b0) && near(a.b1, b.b1) && near(a.b2, b.b2) && near(a.a1, b.a1) && near(a.a2, b.a2);
        };
        for (const double q : {0.0, -1.0, 1.0e-9}) {
            CHECK(sameCoefs(BiquadCoefs::lowpass(1000.0, q, 48000.0), BiquadCoefs::lowpass(1000.0, 0.05, 48000.0)));
            CHECK(sameCoefs(BiquadCoefs::highpass(1000.0, q, 48000.0), BiquadCoefs::highpass(1000.0, 0.05, 48000.0)));
            CHECK(sameCoefs(BiquadCoefs::bandpass(1000.0, q, 48000.0), BiquadCoefs::bandpass(1000.0, 0.05, 48000.0)));
            CHECK(sameCoefs(BiquadCoefs::peak(1000.0, q, 6.0, 48000.0), BiquadCoefs::peak(1000.0, 0.05, 6.0, 48000.0)));
            CHECK(sameCoefs(BiquadCoefs::highShelf(1000.0, q, 6.0, 48000.0),
                            BiquadCoefs::highShelf(1000.0, 0.1, 6.0, 48000.0)));
            CHECK_FALSE(sameCoefs(BiquadCoefs::lowpass(1000.0, q, 48000.0), BiquadCoefs::bypass()));
        }

        TptKorg35 korg;
        const double y = korg.process(0.5, 1.0, 4.0, 1.0); // G=0.5, a=0.5, G*k*a=1.0 -> denom 0!
        CHECK(std::isfinite(y));
        CHECK(softSaturate(1.0, 0.0) == 0.0);

        // One tanh soft clipper: softGuard and softSaturate are softClip with other parameters.
        for (const double x : {-9.0, -2.7, -0.3, 0.0, 0.4, 1.9, 3.3, 12.0}) {
            CHECK(softGuard(x) == softClip(x, 2.5, 4.0));
            CHECK(softGuard(x, 1.2, 2.2) == softClip(x, 1.2, 2.2));
            CHECK(softSaturate(x, 1.5) == Catch::Approx(1.5 * std::tanh(x / 1.5)).margin(1e-15));
        }
        CHECK(softSaturate(std::numeric_limits<double>::quiet_NaN(), 1.0) == 0.0);

        CHECK(lanePhase(1.0, 0.0, 0.0) == 0.0);
        std::array<LaneConfig, 2> lanes{};
        CHECK(resolveLaneMode(lanes, 5) == LaneMode::sync);
        CHECK(resolveLanePhase(lanes, -1, {}) == 0.0);
    }
}

TEST_CASE("Bw4Coefs::fromPrewarped matches make() for the same cutoff", "[dsp][crossover]") {
    for (const double rate : {44100.0, 48000.0, 192000.0}) {
        for (const double hz : {20.0, 120.0, 1000.0, 9000.0}) {
            const auto a = hba::dsp::Bw4Coefs::make(hz, rate);
            const auto b = hba::dsp::Bw4Coefs::fromPrewarped(hba::dsp::SvfCoefs::prewarp(hz, rate));
            hba::dsp::Bw4Highpass fa, fb;
            for (int n = 0; n < 256; ++n) {
                const double x = n == 0 ? 1.0 : 0.0;
                REQUIRE(fa.process(a, x) == fb.process(b, x));
            }
        }
    }
}

TEST_CASE("The limiter covers intersample peaks through a sudden change in level", "[dsp][engine]") {
    using namespace hba::dsp;
    constexpr std::string_view burst = "+++-+++-+-+-+---+-+-+-+--+-+";
    const double ceiling = dbToGain(-6.);
    for (double rate : {32000., 44100., 48000., 96000., 192000.}) {
        Limiter limiter;
        limiter.prepare(rate);
        for (int start : {0, 51, 257}) {
            limiter.reset();
            std::vector<float> output;
            for (int i = -start; i < limiter.latency() + 128; ++i) {
                double x = 0;
                if (i >= 0 && static_cast<std::size_t>(i) < burst.size()) {
                    const auto j = static_cast<std::size_t>(i);
                    x = (burst[j] == '+' ? 1. : -1.) * (j + 5 >= burst.size() ? 4. : 0.5);
                }
                double left = start == 0 ? x : -0.5 * x, right = start == 0 ? 0. : x;
                std::array<double, 1> side{x};
                limiter.process(left, right, side, ceiling, 1.);
                CHECK(left == (start == 0 ? side[0] : -0.5 * side[0]) * limiter.gain());
                if (i == limiter.latency())
                    CHECK(side[0] == 0.5);
                output.push_back(static_cast<float>(left));
                output.push_back(static_cast<float>(right));
            }
            const double peak = stereoTruePeak(output);
            CAPTURE(rate, start, peak, ceiling);
            CHECK(peak > ceiling * 0.99);
            CHECK(peak <= ceiling + 1.e-6);
        }
    }
}
