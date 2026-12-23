// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/adaa.h>
#include <hba/dsp/character.h>
#include <hba/dsp/freq_shift.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/spice_drive.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/triangular_shaper.h>
#include <hba/dsp/unison.h>
#include <hba/dsp/va_filter.h>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

// Measures inharmonic aliasing power relative to harmonic signal power (dB)
// for a sine wave whose fundamental is an exact bin of an N-point DFT.
// Since the input is odd-symmetric around 0 and all shapers are odd, true
// harmonics lie on odd multiples of k0; all other bins (excluding DC and
// exact harmonic folds that coincide with harmonics) measure aliasing energy.
// Choosing k0 coprime to N/2 keeps aliased harmonics off the fundamental/low
// odd harmonic bins so the measurement cleanly separates aliasing from tone.
template <typename Fn>
double measureAliasingRatioDb(Fn&& fn, double drive) {
    constexpr int kN = 2048;
    constexpr int kFundBin = 171;  // ~4008 Hz at 48 kHz, odd & coprime to 2048
    constexpr int kWarmup = 64;

    for (int i = -kWarmup; i < 0; ++i) {
        const double x = drive * std::sin(2.0 * kPi * kFundBin * i / kN);
        (void)fn(x);
    }

    std::vector<double> y(kN, 0.0);
    for (int i = 0; i < kN; ++i) {
        const double x = drive * std::sin(2.0 * kPi * kFundBin * i / kN);
        y[static_cast<std::size_t>(i)] = fn(x);
    }

    // Identify true unaliased odd harmonic bins below Nyquist (f < fs/2 => bin < kN/2).
    std::vector<bool> isHarmonic(kN / 2 + 1, false);
    for (int h = 1; h * kFundBin < kN / 2; h += 2) isHarmonic[static_cast<std::size_t>(h * kFundBin)] = true;

    double harmPower = 0.0;
    double aliasPower = 0.0;
    for (int k = 1; k < kN / 2; ++k) {
        double re = 0.0, im = 0.0;
        const double w = 2.0 * kPi * k / kN;
        for (int n = 0; n < kN; ++n) {
            const double ang = w * n;
            re += y[static_cast<std::size_t>(n)] * std::cos(ang);
            im -= y[static_cast<std::size_t>(n)] * std::sin(ang);
        }
        const double p = re * re + im * im;
        if (isHarmonic[static_cast<std::size_t>(k)]) harmPower += p;
        else aliasPower += p;
    }
    return 10.0 * std::log10((aliasPower + 1e-30) / (harmPower + 1e-30));
}

}  // namespace

TEMPLATE_TEST_CASE("ADAA2 shapers satisfy exact antiderivative identities", "[dsp][adaa]", hba::dsp::TanhShaper,
                   hba::dsp::HardClipShaper, hba::dsp::TriangleFoldShaper, hba::dsp::Buchla259Shaper,
                   hba::dsp::SineFoldShaper, hba::dsp::ParabolicClipShaper, hba::dsp::ModuloWrapShaper,
                   hba::dsp::SoftBounceShaper, hba::dsp::TapeShaper, hba::dsp::SoftShaper) {
    using S = TestType;

    // Odd symmetry of f and F2, even symmetry of F1, bounded output.
    for (double u : { 0.0, 1e-6, 0.25, 0.5, 0.75, 1.5, 3.7, 8.2, 16.0, 40.0 }) {
        CHECK_THAT(S::eval(-u), Catch::Matchers::WithinAbs(-S::eval(u), 1e-13));
        CHECK_THAT(S::ad1(-u), Catch::Matchers::WithinAbs(S::ad1(u), 1e-13));
        CHECK_THAT(S::ad2(-u), Catch::Matchers::WithinAbs(-S::ad2(u), 1e-12));
        CHECK(std::abs(S::eval(u)) <= 1.2);
    }

    // Exact unity small-signal slope around 0 for every shaper listed above.
    CHECK(S::eval(0.0) == 0.0);
    CHECK_THAT((S::eval(1e-6) - S::eval(-1e-6)) / 2e-6, Catch::Matchers::WithinAbs(1.0, 1e-5));

    // Central finite-difference check of F1' == f and F2' == F1 away from C^0 corners.
    const double h = 1e-6;
    for (double u : { -18.5, -7.25, -2.3, -0.73, -0.5, -0.18, 0.0, 0.18, 0.5, 0.73, 2.3, 7.25, 18.5 }) {
        const double d1 = (S::ad1(u + h) - S::ad1(u - h)) / (2.0 * h);
        const double d2 = (S::ad2(u + h) - S::ad2(u - h)) / (2.0 * h);
        CHECK_THAT(d1, Catch::Matchers::WithinAbs(S::eval(u), 1e-5));
        CHECK_THAT(d2, Catch::Matchers::WithinAbs(S::ad1(u), 1e-4));
    }
}

TEMPLATE_TEST_CASE("ADAA2 handles turning points, plateaus, and extreme sweeps cleanly", "[dsp][adaa]",
                   hba::dsp::TanhShaper, hba::dsp::HardClipShaper, hba::dsp::TriangleFoldShaper,
                   hba::dsp::Buchla259Shaper, hba::dsp::SineFoldShaper, hba::dsp::ParabolicClipShaper,
                   hba::dsp::ModuloWrapShaper, hba::dsp::SoftBounceShaper, hba::dsp::TapeShaper, hba::dsp::SoftShaper) {
    using S = TestType;
    hba::dsp::Adaa2<S> proc;

    // Startup from reset on silence produces exact zero (no F1(0)/F2(0) spike).
    for (int i = 0; i < 8; ++i) CHECK_THAT(proc.process(0.0), Catch::Matchers::WithinAbs(0.0, 1e-12));

    // Exact turning point: x2 = a, x1 = b, x0 = a + eps across threshold boundary.
    // Must be continuous as eps crosses kEps2 without jumping to f(a).
    const double a = 0.2;
    const double b = 3.4;
    auto evalAt = [&](double eps) {
        hba::dsp::Adaa2<S> p;
        p.prime(b, a);
        return p.process(a + eps);
    };
    const double yExact = evalAt(0.0);
    const double yAbove = evalAt(2.0e-4);
    const double yBelow = evalAt(0.5e-4);
    CHECK(std::isfinite(yExact));
    CHECK_THAT(yBelow, Catch::Matchers::WithinAbs(yExact, 1e-4));
    CHECK_THAT(yAbove, Catch::Matchers::WithinAbs(yExact, 1e-3));

    // Constant plateau converges to exact static value.
    proc.prime(1.75, 1.75);
    CHECK_THAT(proc.process(1.75), Catch::Matchers::WithinAbs(S::eval(1.75), 1e-12));
}

TEMPLATE_TEST_CASE("ADAA2 materially beats naive shaping and ADAA1 on high-drive aliasing", "[dsp][adaa]",
                   hba::dsp::TanhShaper, hba::dsp::HardClipShaper, hba::dsp::TriangleFoldShaper,
                   hba::dsp::Buchla259Shaper, hba::dsp::SineFoldShaper, hba::dsp::ParabolicClipShaper,
                   hba::dsp::SoftBounceShaper, hba::dsp::TapeShaper, hba::dsp::SoftShaper) {
    using S = TestType;
    const double drive = 6.0;

    const double naiveDb = measureAliasingRatioDb([](double x) { return S::eval(x); }, drive);

    hba::dsp::Adaa1<S> adaa1;
    const double adaa1Db = measureAliasingRatioDb([&](double x) { return adaa1.process(x); }, drive);

    hba::dsp::Adaa2<S> adaa2;
    const double adaa2Db = measureAliasingRatioDb([&](double x) { return adaa2.process(x); }, drive);

    INFO("naive=" << naiveDb << " dB, ADAA1=" << adaa1Db << " dB, ADAA2=" << adaa2Db << " dB");
    CHECK(adaa1Db < naiveDb - 5.0);
    CHECK(adaa2Db < adaa1Db - 4.0);
    CHECK(adaa2Db < naiveDb - 14.0);
}

TEST_CASE("The soft-knee shapers are the studio soft clipper, with exact antiderivatives across the knee",
          "[dsp][adaa]") {
    using hba::dsp::SoftKneeShaper;
    const auto check = []<typename S>(S, double knee) {
        // The transfer is softClip(u, knee, 1): the identity to the knee, bounded by 1.
        for (double u : {-40.0, -2.0, -1.0, -0.8, -0.3, 0.0, 0.1, 0.5, 0.7, 0.9, 1.3, 7.0, 40.0}) {
            CHECK(S::eval(u) == hba::dsp::softClip(u, knee, 1.0));
            CHECK(std::abs(S::eval(u)) <= 1.0);
        }
        CHECK(S::eval(0.5 * knee) == 0.5 * knee);
        // F1 is the limiter's own soft-clip antiderivative.
        for (double u : {-9.0, -1.0, -0.6, 0.0, 0.3, 0.6, 0.95, 2.5, 12.0})
            CHECK_THAT(S::ad1(u), Catch::Matchers::WithinAbs(hba::dsp::softClipUnitF1(u, knee), 1e-12));
        // Both antiderivatives are continuous at the knee (the step across 2e-9 is the slope's), with matching
        // slopes from either side.
        const double e = 1e-9;
        CHECK_THAT(S::ad2(knee + e) - S::ad2(knee - e), Catch::Matchers::WithinAbs(2.0 * e * S::ad1(knee), 1e-14));
        CHECK_THAT(S::ad1(knee + e) - S::ad1(knee - e), Catch::Matchers::WithinAbs(2.0 * e * knee, 1e-14));
        const double h = 1e-6;
        for (double u : {knee - 0.01, knee + 0.01, -knee - 0.01, -knee + 0.01}) {
            CHECK_THAT((S::ad2(u + h) - S::ad2(u - h)) / (2.0 * h), Catch::Matchers::WithinAbs(S::ad1(u), 1e-8));
            CHECK_THAT((S::ad1(u + h) - S::ad1(u - h)) / (2.0 * h), Catch::Matchers::WithinAbs(S::eval(u), 1e-8));
        }
    };
    check(hba::dsp::TapeShaper{}, 0.55);
    check(hba::dsp::SoftShaper{}, 0.72);
    CHECK(hba::dsp::evalShaper(hba::dsp::ShaperModel::tape, 0.9) == hba::dsp::TapeShaper::eval(0.9));
    CHECK(hba::dsp::evalShaper(hba::dsp::ShaperModel::soft, -0.9) == hba::dsp::SoftShaper::eval(-0.9));
    CHECK(hba::dsp::ad1Shaper(hba::dsp::ShaperModel::tape, 1.7) == hba::dsp::TapeShaper::ad1(1.7));

    // Below the knee ADAA2 is the exact three-point mean: a linear signal passes with one sample of delay.
    hba::dsp::Adaa2<hba::dsp::TapeShaper> adaa;
    std::array<double, 4> x{0.1, -0.2, 0.3, 0.05};
    std::array<double, 4> y{};
    for (std::size_t i = 0; i < x.size(); ++i)
        y[i] = adaa.process(x[i]);
    CHECK_THAT(y[3], Catch::Matchers::WithinAbs((x[3] + x[2] + x[1]) / 3.0, 1e-12));
    (void)SoftKneeShaper<500>::eval(0.0);
}

TEST_CASE("softGuard is C^2 continuous across knee and strictly bounded", "[dsp][adaa]") {
    using hba::dsp::softGuard;

    CHECK(softGuard(0.0) == 0.0);
    CHECK(softGuard(2.5) == 2.5);
    CHECK(softGuard(-2.5) == -2.5);
    CHECK(std::abs(softGuard(1.0e6)) <= 4.0);
    CHECK(std::abs(softGuard(-1.0e6)) <= 4.0);

    // Value and derivative continuity across knee = 2.5.
    const double h = 1e-5;
    const double slopeBelow = (softGuard(2.5) - softGuard(2.5 - h)) / h;
    const double slopeAbove = (softGuard(2.5 + h) - softGuard(2.5)) / h;
    CHECK_THAT(slopeBelow, Catch::Matchers::WithinAbs(1.0, 1e-9));
    CHECK_THAT(slopeAbove, Catch::Matchers::WithinAbs(1.0, 1e-6));

    // Zero curvature at knee (C^2 smoothness).
    const double curvAbove = (softGuard(2.5 + 2.0 * h) - 2.0 * softGuard(2.5 + h) + softGuard(2.5)) / (h * h);
    CHECK(std::abs(curvAbove) < 1e-3);
}

TEST_CASE("ParabolicClipShaper is exact identity below -6 dBFS (0% THD)", "[dsp][adaa]") {
    for (double u : {-0.5, -0.37, -0.1, 0.0, 0.1, 0.37, 0.5})
        CHECK_THAT(hba::dsp::ParabolicClipShaper::eval(u), Catch::Matchers::WithinAbs(u, 1e-15));
    CHECK_THAT(hba::dsp::ParabolicClipShaper::eval(1.5), Catch::Matchers::WithinAbs(1.0, 1e-15));
    CHECK_THAT(hba::dsp::ParabolicClipShaper::eval(-3.0), Catch::Matchers::WithinAbs(-1.0, 1e-15));
}

TEMPLATE_TEST_CASE(
    "Dual-ceiling asymmetric ADAA2 shapers satisfy C^2 antiderivative identities and generate 2nd harmonics",
    "[dsp][adaa][asym]", hba::dsp::AsymLightShaper, hba::dsp::AsymMiddleShaper, hba::dsp::AsymSoftShaper) {
    using S = TestType;

    // Exact zero & C^1 unity slope across zero.
    CHECK(S::eval(0.0) == 0.0);
    CHECK(S::ad1(0.0) == 0.0);
    CHECK(S::ad2(0.0) == 0.0);
    CHECK_THAT((S::eval(1e-6) - S::eval(-1e-6)) / 2e-6, Catch::Matchers::WithinAbs(1.0, 1e-5));

    // Exact asymmetric ceilings at large magnitudes.
    CHECK_THAT(S::eval(40.0), Catch::Matchers::WithinAbs(S::kPos, 1e-10));
    CHECK_THAT(S::eval(-40.0), Catch::Matchers::WithinAbs(-S::kNeg, 1e-10));

    // Antiderivative finite-difference proof across both positive and negative regions.
    const double h = 1e-6;
    for (double u : {-12.0, -3.5, -0.75, -0.12, 0.0, 0.06, 0.25, 1.2, 4.5, 12.0}) {
        const double d1 = (S::ad1(u + h) - S::ad1(u - h)) / (2.0 * h);
        const double d2 = (S::ad2(u + h) - S::ad2(u - h)) / (2.0 * h);
        CHECK_THAT(d1, Catch::Matchers::WithinAbs(S::eval(u), 1e-5));
        CHECK_THAT(d2, Catch::Matchers::WithinAbs(S::ad1(u), 1e-4));
    }

    // Verify genuine 2nd-harmonic (even-order) generation under sinusoidal drive via ADAA2.
    hba::dsp::Adaa2<S> adaa;
    constexpr int kN = 1024;
    constexpr int kBin = 17;
    for (int i = -32; i < 0; ++i)
        (void)adaa.process(1.2 * std::sin(2.0 * kPi * kBin * i / kN));
    std::vector<double> y(kN, 0.0);
    for (int i = 0; i < kN; ++i)
        y[static_cast<std::size_t>(i)] = adaa.process(1.2 * std::sin(2.0 * kPi * kBin * i / kN));

    const auto binMag = [&](int bin) {
        double re = 0.0, im = 0.0;
        const double w = 2.0 * kPi * bin / kN;
        for (int n = 0; n < kN; ++n) {
            re += y[static_cast<std::size_t>(n)] * std::cos(w * n);
            im -= y[static_cast<std::size_t>(n)] * std::sin(w * n);
        }
        return std::hypot(re, im);
    };
    const double fund = binMag(kBin);
    const double second = binMag(2 * kBin);
    INFO("fund=" << fund << " 2nd=" << second << " ratio=" << (second / fund));
    CHECK(fund > 1.0);
    CHECK(second / fund > 0.10);
}

TEST_CASE("Shared HyperSaw, DriveMakeup, Post-Pole-1 Ladder, and SvfCascade24 primitives behave cleanly", "[dsp]") {
    // HyperSaw expanding spread & 1/sqrt(N) RMS
    CHECK_THAT(hba::dsp::hyperSpreadSpan(2.0), Catch::Matchers::WithinAbs(0.500, 1e-9));
    CHECK_THAT(hba::dsp::hyperSpreadSpan(9.0), Catch::Matchers::WithinAbs(1.375, 1e-9));
    CHECK_THAT(hba::dsp::hyperRmsGain(4.0), Catch::Matchers::WithinAbs(0.500, 1e-9));
    CHECK_THAT(hba::dsp::hyperDetuneCurve(0.25), Catch::Matchers::WithinAbs(0.0316227766, 1e-6));
    CHECK_THAT(hba::dsp::hyperDetuneCurve(1.0), Catch::Matchers::WithinAbs(1.0, 1e-9));

    // Reciprocal drive/makeup stays bounded and unity at drive=0
    const auto dm0 = hba::dsp::reciprocalDriveMakeup(0.0);
    CHECK_THAT(dm0.inGain, Catch::Matchers::WithinAbs(1.0, 1e-12));
    CHECK_THAT(dm0.outGain, Catch::Matchers::WithinAbs(1.0, 1e-12));
    const auto dm1 = hba::dsp::reciprocalDriveMakeup(1.0);
    CHECK(dm1.inGain > 5.0);
    CHECK(dm1.outGain < 0.5);

    // Post-Pole-1 Ladder self-oscillates from zero input via thermal seeder and stays bounded
    hba::dsp::TptPostPole1Ladder ladder;
    ladder.reset(0x12345678u);
    const double g = hba::dsp::SvfCoefs::prewarp(880.0, 96000.0);
    double peak = 0.0;
    for (int i = 0; i < 8000; ++i) {
        const double y = ladder.process(0.0, g, 0.98, 4, true, 1.0);
        REQUIRE(std::isfinite(y));
        if (i > 3000)
            peak = std::max(peak, std::abs(y));
    }
    CHECK(peak > 0.05);
    CHECK(peak < 3.0);

    // SvfCascade24 bounds hot resonant peaks cleanly
    hba::dsp::SvfCascade24 svf24;
    const auto c = hba::dsp::SvfCoefs::make(1200.0, 8.0, 48000.0);
    double maxY = 0.0;
    for (int i = 0; i < 512; ++i) {
        const double x = std::sin(2.0 * kPi * 1200.0 * i / 48000.0);
        const double y = svf24.lowpass(c, x, 1.2);
        REQUIRE(std::isfinite(y));
        maxY = std::max(maxY, std::abs(y));
    }
    CHECK(maxY > 0.5);
    CHECK(maxY < 16.0);

    // ModuloWrapShaper ADAA2 beats naive modulo wrap significantly on aliasing
    {
        constexpr double drive = 2.6;
        const double naiveDb =
            measureAliasingRatioDb([](double x) { return hba::dsp::ModuloWrapShaper::eval(x); }, drive);
        hba::dsp::Adaa2<hba::dsp::ModuloWrapShaper> adaa2;
        const double adaa2Db = measureAliasingRatioDb([&](double x) { return adaa2.process(x); }, drive);
        INFO("ModuloWrap naive=" << naiveDb << " dB, ADAA2=" << adaa2Db << " dB");
        CHECK(adaa2Db < naiveDb - 10.0);
    }

    // StaggeredFilter5 stays bounded across full resonance & sweeps cleanly
    {
        hba::dsp::StaggeredFilter5 stag;
        double stagPeak = 0.0;
        for (int i = 0; i < 2048; ++i) {
            const double fc = 200.0 + 1800.0 * (static_cast<double>(i) / 2048.0);
            const double x = 0.7 * std::sin(2.0 * kPi * 110.0 * i / 48000.0);
            const double y = stag.process(x, fc, 0.95, 48000.0);
            REQUIRE(std::isfinite(y));
            stagPeak = std::max(stagPeak, std::abs(y));
        }
        CHECK(stagPeak > 0.05);
        CHECK(stagPeak <= 2.0);
    }

    // StaggeredFilter5 output is pinned across a resonance-stepped cutoff sweep
    {
        hba::dsp::StaggeredFilter5 stag;
        std::array<double, 4> probe{};
        for (int i = 0; i < 48000; ++i) {
            const double t = static_cast<double>(i) / 48000.0;
            const double x = 0.8 * std::sin(2.0 * kPi * 55.0 * t) + (i % 97 == 0 ? 0.5 : 0.0);
            const double fc = 120.0 + 9000.0 * (0.5 + 0.5 * std::sin(2.0 * kPi * 1.5 * t));
            const double y = stag.process(x, fc, static_cast<double>(i / 12000) / 3.0, 48000.0);
            if (i == 100)
                probe[0] = y;
            else if (i == 13000)
                probe[1] = y;
            else if (i == 30000)
                probe[2] = y;
            else if (i == 47999)
                probe[3] = y;
        }
        CHECK_THAT(probe[0], Catch::Matchers::WithinAbs(0.36561968471249356, 1e-9));
        CHECK_THAT(probe[1], Catch::Matchers::WithinAbs(-0.18761508186661607, 1e-9));
        CHECK_THAT(probe[2], Catch::Matchers::WithinAbs(0.2661525600279846, 1e-9));
        CHECK_THAT(probe[3], Catch::Matchers::WithinAbs(-0.00045914938776888824, 1e-9));
    }

    // CharacterStage: Clean is identity, AnalogBoost lifts a 55 Hz tone, Disperser keeps flat steady-state magnitude
    {
        hba::dsp::CharacterStage ch;
        ch.prepare(48000.0);
        double l = 0.42, r = -0.37;
        ch.process(l, r, hba::dsp::CharacterMode::clean);
        CHECK_THAT(l, Catch::Matchers::WithinAbs(0.42, 1e-12));
        CHECK_THAT(r, Catch::Matchers::WithinAbs(-0.37, 1e-12));

        ch.reset();
        double boostPeak = 0.0;
        for (int i = 0; i < 2048; ++i) {
            double sL = 0.35 * std::sin(2.0 * kPi * 55.0 * i / 48000.0);
            double sR = sL;
            ch.process(sL, sR, hba::dsp::CharacterMode::analogBoost);
            REQUIRE(std::isfinite(sL));
            if (i > 1024)
                boostPeak = std::max(boostPeak, std::abs(sL));
        }
        CHECK(boostPeak > 0.42); // noticeable sub-bass lift over 0.35

        ch.reset();
        double dispPeak = 0.0;
        for (int i = 0; i < 2048; ++i) {
            double sL = 0.5 * std::sin(2.0 * kPi * 180.0 * i / 48000.0);
            double sR = sL;
            ch.process(sL, sR, hba::dsp::CharacterMode::disperser);
            REQUIRE(std::isfinite(sL));
            if (i > 1024)
                dispPeak = std::max(dispPeak, std::abs(sL));
        }
        CHECK_THAT(dispPeak, Catch::Matchers::WithinAbs(0.5, 0.015)); // exact flat allpass magnitude

        ch.reset();
        for (auto m : {hba::dsp::CharacterMode::vintageAir, hba::dsp::CharacterMode::fixedPoint24,
                       hba::dsp::CharacterMode::bassEnhancer, hba::dsp::CharacterMode::stereoWidener,
                       hba::dsp::CharacterMode::speakerCab}) {
            double sL = 0.5, sR = -0.5;
            ch.process(sL, sR, m);
            CHECK(std::isfinite(sL));
            CHECK(std::isfinite(sR));
        }
    }
}

TEST_CASE(
    "RectifierShaper, HilbertFreqShifter, SpiceOverdrive, KeyTrackRateReducer, and VariSlopeFilter meet DSP specs",
    "[dsp][virus2]") {
    // 1. RectifierShaper: even symmetry of f & F2, odd F1, exact antiderivatives, octave-doubling
    {
        using R = hba::dsp::RectifierShaper;
        CHECK(R::eval(0.0) == 0.0);
        const double h = 1e-6;
        for (double u : {-8.5, -1.7, -0.65, -0.2, 0.2, 0.65, 1.7, 8.5}) {
            CHECK_THAT(R::eval(-u), Catch::Matchers::WithinAbs(R::eval(u), 1e-13));
            CHECK_THAT(R::ad1(-u), Catch::Matchers::WithinAbs(-R::ad1(u), 1e-13));
            CHECK_THAT(R::ad2(-u), Catch::Matchers::WithinAbs(R::ad2(u), 1e-12));
            const double d1 = (R::ad1(u + h) - R::ad1(u - h)) / (2.0 * h);
            const double d2 = (R::ad2(u + h) - R::ad2(u - h)) / (2.0 * h);
            CHECK_THAT(d1, Catch::Matchers::WithinAbs(R::eval(u), 1e-5));
            CHECK_THAT(d2, Catch::Matchers::WithinAbs(R::ad1(u), 1e-4));
        }
        hba::dsp::Adaa2<R> rect;
        for (int i = 0; i < 8; ++i)
            CHECK_THAT(rect.process(0.0), Catch::Matchers::WithinAbs(0.0, 1e-12));
    }

    // 2. StereoFreqShifter: exact single-sideband frequency shift (+250 Hz -> 1250 Hz, image < -40 dB)
    {
        constexpr double sr = 48000.0;
        constexpr int kN = 4096;
        constexpr double fIn = 1000.0;
        constexpr double fShift = 250.0;
        hba::dsp::StereoFreqShifter fs;
        fs.prepare(sr);
        std::vector<double> out(kN);
        for (int i = 0; i < kN + 512; ++i) {
            double l = std::sin(2.0 * kPi * fIn * i / sr);
            double r = l;
            fs.process(l, r, fShift, 0.0, 0.0, 1.0);
            if (i >= 512)
                out[static_cast<std::size_t>(i - 512)] = l;
        }
        auto dftPowerAt = [&](double hz) {
            double re = 0.0, im = 0.0;
            for (int n = 0; n < kN; ++n) {
                const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * n / kN);
                const double ang = 2.0 * kPi * hz * n / sr;
                re += out[static_cast<std::size_t>(n)] * w * std::cos(ang);
                im -= out[static_cast<std::size_t>(n)] * w * std::sin(ang);
            }
            return re * re + im * im;
        };
        const double pTarget = dftPowerAt(fIn + fShift);
        const double pImage = dftPowerAt(fIn - fShift);
        const double rejectDb = 10.0 * std::log10((pTarget + 1e-30) / (pImage + 1e-30));
        INFO("SSB image rejection: " << rejectDb << " dB");
        CHECK(rejectDb > 40.0);
    }

    // 2b. StereoFreqShifter at oversampled bounce rates (> 384 kHz) keeps exact shift Hz
    {
        constexpr double sr = 768000.0; // 48 kHz * 16x offline bounce
        constexpr int kN = 16384;
        constexpr double fIn = 1000.0;
        constexpr double fShift = 250.0;
        hba::dsp::StereoFreqShifter fs;
        fs.prepare(sr);
        std::vector<double> out(kN);
        for (int i = 0; i < kN + 2048; ++i) {
            double l = std::sin(2.0 * kPi * fIn * i / sr);
            double r = l;
            fs.process(l, r, fShift, 0.0, 0.0, 1.0);
            if (i >= 2048)
                out[static_cast<std::size_t>(i - 2048)] = l;
        }
        auto dftPowerAt = [&](double hz) {
            double re = 0.0, im = 0.0;
            for (int n = 0; n < kN; ++n) {
                const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * n / kN);
                const double ang = 2.0 * kPi * hz * n / sr;
                re += out[static_cast<std::size_t>(n)] * w * std::cos(ang);
                im -= out[static_cast<std::size_t>(n)] * w * std::sin(ang);
            }
            return re * re + im * im;
        };
        const double pExact = dftPowerAt(fIn + fShift);
        const double pDoubled = dftPowerAt(fIn + 2.0 * fShift);
        CHECK(10.0 * std::log10((pExact + 1e-30) / (pDoubled + 1e-30)) > 40.0);
    }

    // 3. SpiceOverdrive: all 6 stompbox models stay finite, bounded, and audible across drives
    {
        hba::dsp::SpiceOverdrive spice;
        spice.prepare(48000.0);
        for (int m = 0; m < 6; ++m) {
            spice.reset();
            double peak = 0.0;
            for (int i = 0; i < 1024; ++i) {
                const double x = 0.65 * std::sin(2.0 * kPi * 110.0 * i / 48000.0);
                const double y = spice.process(x, 0.85, static_cast<hba::dsp::SpiceModel>(m));
                REQUIRE(std::isfinite(y));
                peak = std::max(peak, std::abs(y));
            }
            CHECK(peak > 0.15);
            CHECK(peak <= 2.0);
        }
    }

    // 4. KeyTrackRateReducer: stays finite and produces harmonic stepping when clocked at noteHz * ratio
    {
        hba::dsp::KeyTrackRateReducer rr;
        double diffSum = 0.0;
        for (int i = 0; i < 1024; ++i) {
            const double x = 0.7 * std::sin(2.0 * kPi * 110.0 * i / 48000.0);
            const double y = rr.process(x, 110.0 * 7.0, 48000.0, 1.0, 0.0);
            REQUIRE(std::isfinite(y));
            diffSum += std::abs(y - x);
        }
        CHECK(diffSum > 10.0);

        // A note's first sample is held at once, however slow the clock.
        rr.reset();
        CHECK(rr.process(0.5, 80.0, 48000.0) == 0.5);
        CHECK(rr.process(-0.5, 80.0, 48000.0) == 0.5);
    }

    // 5. VariSlopeFilter: 36 dB/oct attenuates stopband significantly more than 6 dB/oct
    {
        auto measureStopband = [](double slope01) {
            hba::dsp::VariSlopeFilter vf;
            double rms = 0.0;
            for (int i = 0; i < 2048; ++i) {
                const double x = std::sin(2.0 * kPi * 4000.0 * i / 48000.0);
                const double y = vf.process(x, 500.0, 0.0, slope01, 48000.0, 0);
                REQUIRE(std::isfinite(y));
                if (i >= 1024)
                    rms += y * y;
            }
            return std::sqrt(rms / 1024.0);
        };
        const double r6 = measureStopband(0.0);
        const double r24 = measureStopband(0.67);
        const double r36 = measureStopband(1.0);
        INFO("VariSlope 4kHz @ 500Hz fc: 6dB=" << r6 << ", 24dB=" << r24 << ", 36dB=" << r36);
        CHECK(r24 < r6 * 0.25);
        CHECK(r36 < r24 * 0.45);
    }
}

TEST_CASE("The frequency shifter keeps its image at the design floor from 20 Hz up, at every rate", "[dsp]") {
    // HilbertCoefs designs hiir's half-band with a 40 Hz transition band (40/fs); as a Hilbert pair that band lies
    // across DC, so the quadrature holds from 20 Hz to fs/2 - 20 Hz and the image climbs below 20 Hz.
    constexpr double kShift = 300.0;
    auto imageDb = [](double sr, double fIn) {
        const auto coefs = hba::dsp::HilbertCoefs::make(sr);
        hba::dsp::FreqShifterVoice voice;
        const int settle = static_cast<int>(sr);
        const int n = static_cast<int>(sr);
        double upRe = 0.0, upIm = 0.0, imageRe = 0.0, imageIm = 0.0;
        for (int i = 0; i < settle + n; ++i) {
            const double y = voice.process(0.25 * std::sin(2.0 * kPi * fIn * i / sr), kShift, 0.0, coefs);
            if (i < settle)
                continue;
            const double w = (0.5 - 0.5 * std::cos(2.0 * kPi * (i - settle) / n)) * y;
            upRe += w * std::cos(2.0 * kPi * (fIn + kShift) * i / sr);
            upIm -= w * std::sin(2.0 * kPi * (fIn + kShift) * i / sr);
            imageRe += w * std::cos(2.0 * kPi * (kShift - fIn) * i / sr);
            imageIm -= w * std::sin(2.0 * kPi * (kShift - fIn) * i / sr);
        }
        return 10.0 * std::log10((imageRe * imageRe + imageIm * imageIm) / (upRe * upRe + upIm * upIm));
    };
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const double at20 = imageDb(sr, 20.0);
        const double at10 = imageDb(sr, 10.0);
        INFO(sr << " Hz: image " << at20 << " dB for 20 Hz in, " << at10 << " dB for 10 Hz in");
        CHECK(at20 < -70.0);
        CHECK(at10 > -40.0);
    }
}

TEST_CASE("Triangular averaging agrees with the sum of the curve's slope changes through both rails", "[adaa]") {
    hba::dsp::TriangularShaper<16> curve;
    std::array<float, 17> nodes{};
    for (int pass = 0; pass < 3; ++pass) {
        for (std::size_t i = 0; i < nodes.size(); ++i)
            nodes[i] = static_cast<float>(std::sin(static_cast<double>(i) * (pass + 1)));
        curve.update(nodes);
        double worst = 0.;
        for (int i = -160; i <= 160; ++i) {
            const double x = i / 96.;
            for (double width : {0., 1.e-11, .01, .06249999, .0625, .06250001, .09, .42, 1., 2.3, 15.}) {
                // A broken line is a sum of shifted positive ramps. The triangle smooths each
                // ramp by a cubic cap. Sum them directly, independent of the prefix integrals.
                double ref = nodes[0], slope = 0.;
                for (std::size_t k = 0; k < nodes.size(); ++k) {
                    const double next =
                        k + 1 == nodes.size() ? 0. : 8. * (static_cast<double>(nodes[k + 1]) - nodes[k]);
                    const double dx = x - (static_cast<double>(k) / 8. - 1.);
                    const double r = width - std::abs(dx);
                    const double cap = r > 0. ? r * r * r / (6. * width * width) : 0.;
                    ref += (next - slope) * (std::max(0., dx) + cap);
                    slope = next;
                }
                worst = std::max(worst, std::abs(curve.average(x, width) - ref));
            }
        }
        CHECK(worst < 1.e-10);
    }
}
