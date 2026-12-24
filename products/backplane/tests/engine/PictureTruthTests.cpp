// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical picture-truth tests (precision.md): every curve Backplane draws in its Deck Graphs
// (3-Band LR4 splitter, Master Post SVF + Tilt, LR4 Mono Sub Shield, 14-Pole Z-Plane filterbank,
// and Drawable LUT-ADAA2 transfer curve) MUST match the real DSP engine within stated tolerances.
#include "bn/dsp_law.h"
#include "bn/engine.h"
#include "bn/lut_adaa.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using Catch::Approx;

TEST_CASE("Picture truth: 3-Band bilinear LR4 splitter matches analytical law to < 0.05 dB", "[engine][truth]") {
    for (double sr : {48000.0, 96000.0}) {
        const double lowHz = 190.0;
        const double highHz = 2600.0;
        const auto cLo = hba::dsp::butterworth(lowHz, sr);
        const auto cHi = hba::dsp::butterworth(highHz, sr);

        for (double hz : {55.0, 190.0, 620.0, 2600.0, 8500.0}) {
            const auto expected = bn::law::threeBandResponses(hz, lowHz, highHz, sr);
            for (int band = 0; band < 3; ++band) {
                hba::dsp::ThreeBandSplit split;
                const double measuredDb = hba::dsp::probe::gainDbAt(
                    [&](double x) {
                        double lo = 0.0, mid = 0.0, hi = 0.0;
                        split.process(cLo, cHi, x, lo, mid, hi);
                        return band == 0 ? lo : (band == 1 ? mid : hi);
                    },
                    hz, sr);
                const double expectedDb = hba::dsp::probe::toDb(std::abs(expected[static_cast<std::size_t>(band)]));
                if (expectedDb > -45.0) {
                    INFO("sr=" << sr << " hz=" << hz << " band=" << band << " meas=" << measuredDb
                               << " exp=" << expectedDb);
                    REQUIRE(std::abs(measuredDb - expectedDb) < 0.05);
                }
            }
            // Sum of all three bands must be 0.000 dB flat (< 0.02 dB).
            hba::dsp::ThreeBandSplit sumSplit;
            const double sumDb = hba::dsp::probe::gainDbAt(
                [&](double x) {
                    double lo = 0.0, mid = 0.0, hi = 0.0;
                    sumSplit.process(cLo, cHi, x, lo, mid, hi);
                    return lo + mid + hi;
                },
                hz, sr);
            REQUIRE(std::abs(sumDb) < 0.02);
        }
    }
}

TEST_CASE("Picture truth: Master Post SVF + 1 kHz Bilinear Tilt + LR4 Sub Shield match law to < 0.05 dB",
          "[engine][truth]") {
    for (double sr : {48000.0, 96000.0}) {
        const double cutoff = 1850.0;
        const double res = 0.48;
        const double tiltDb = 7.5;
        const auto svfC = hba::dsp::SvfCoefs::make(cutoff, bn::law::filterQFromRes(res), sr);
        const auto tiltC = bn::law::TiltCoefs::make(tiltDb, sr);

        for (bn::FilterMode mode :
             {bn::FilterMode::lowpass, bn::FilterMode::bandpass, bn::FilterMode::highpass, bn::FilterMode::notch}) {
            for (double hz : {90.0, 500.0, 1850.0, 6200.0}) {
                hba::dsp::SvfState svf;
                bn::law::TiltState tilt;
                const double measuredDb = hba::dsp::probe::gainDbAt(
                    [&](double x) {
                        double y = 0.0;
                        switch (mode) {
                        case bn::FilterMode::lowpass:
                            y = svf.lowpass(svfC, x);
                            break;
                        case bn::FilterMode::bandpass:
                            y = svf.bandpass(svfC, x);
                            break;
                        case bn::FilterMode::highpass:
                            y = svf.highpass(svfC, x);
                            break;
                        case bn::FilterMode::notch:
                            y = svf.notch(svfC, x);
                            break;
                        }
                        return tilt.process(tiltC, y);
                    },
                    hz, sr);
                const double expectedDb = bn::law::postChainMagDb(hz, mode, cutoff, res, tiltDb, sr);
                if (expectedDb > -40.0) {
                    INFO("sr=" << sr << " mode=" << static_cast<int>(mode) << " hz=" << hz << " meas=" << measuredDb
                               << " exp=" << expectedDb);
                    REQUIRE(std::abs(measuredDb - expectedDb) < 0.05);
                }
            }
        }

        // Sub Shield LR4 crossover truth test.
        const double subHz = 110.0;
        const auto subC = hba::dsp::butterworth(subHz, sr);
        for (double hz : {50.0, 110.0, 320.0}) {
            hba::dsp::Lr4Split sp;
            const double measLo = hba::dsp::probe::gainDbAt(
                [&](double x) {
                    double lo = 0.0, hi = 0.0;
                    sp.process(subC, x, lo, hi);
                    return lo;
                },
                hz, sr);
            const double expLo = hba::dsp::probe::toDb(bn::law::lr4LowpassMag(hz, subHz, sr));
            REQUIRE(std::abs(measLo - expLo) < 0.05);
        }
    }
}

TEST_CASE("Picture truth: 14-Pole Z-Plane in Engine matches bn::law::zPlaneMagDb at osRate to < 0.10 dB",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    for (bn::QualityMode qMode : {bn::QualityMode::fast1x, bn::QualityMode::studio2x}) {
        const double osRate = sr * (qMode == bn::QualityMode::fast1x ? 1.0 : 2.0);
        for (double morph : {0.0, 0.37, 0.72, 1.0}) {
            const double shift = 0.54;
            const double res = 0.60;
            bn::Params p = bn::Params::defaults();
            p[bn::ParamId::splitMode] = static_cast<float>(bn::SplitMode::parallel);
            p[bn::ParamId::quality] = static_cast<float>(qMode);
            p[bn::ParamId::subShield] = 0.0f;
            p[bn::ParamId::limit] = 0.0f;
            p[bn::ParamId::filterHz] = 20000.0f;
            p[bn::ParamId::filterRes] = 0.0f;
            p[bn::ParamId::toneTilt] = 0.0f;
            p[bn::ParamId::laneAMod1] = static_cast<float>(bn::ModuleKind::zPlane);
            p[bn::ParamId::laneAAmt1] = static_cast<float>(morph);
            p[bn::ParamId::laneATone1] = static_cast<float>(shift);
            p[bn::ParamId::laneAChar1] = static_cast<float>(res);
            p[bn::ParamId::laneAMod2] = 0.0f;
            p[bn::ParamId::laneBMod1] = 0.0f;
            p[bn::ParamId::laneBMod2] = 0.0f;
            p[bn::ParamId::laneCMod1] = 0.0f;
            p[bn::ParamId::laneCMod2] = 0.0f;
            p[bn::ParamId::laneASolo] = 1.0f;
            p[bn::ParamId::laneAGain] = static_cast<float>(20.0 * std::log10(3.0)); // Undo 1/3 parallel normalization
            p[bn::ParamId::outputGain] = 0.0f;

            bn::ModRoutes emptyRoutes{};
            bn::Engine eng;
            eng.setParams(p);
            eng.setRoutes(emptyRoutes);
            eng.prepare(sr, 256);

            for (double hz : {180.0, 480.0, 1350.0, 3800.0}) {
                eng.reset();
                // Tiny amplitude (-40 dBFS) probes linear small-signal response without engaging softS1Limit!
                constexpr double amp = 0.01;
                constexpr int N = 16384;
                std::vector<float> in(N), outL(N), outR(N);
                for (int i = 0; i < N; ++i)
                    in[static_cast<std::size_t>(i)] =
                        static_cast<float>(amp * std::sin(2.0 * hba::dsp::kPi * hz * i / sr));
                bn::TransportState tr{128.0, 0.0, true, true};
                bn::MidiState midi{};
                for (int off = 0; off < N; off += 256)
                    eng.process(in.data() + off, in.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi);

                // Measure steady-state RMS after latency + filter settle (last 8192 samples)
                double sq = 0.0;
                for (int i = 8192; i < N; ++i)
                    sq += static_cast<double>(outL[static_cast<std::size_t>(i)]) * outL[static_cast<std::size_t>(i)];
                const double rms = std::sqrt(sq / 8192.0);
                const double inRms = amp / std::sqrt(2.0);
                const double meas = 20.0 * std::log10(std::max(rms / inRms, 1.0e-9));
                // Subtract Master Post-SVF tiny attenuation at high freq (20 kHz cutoff)
                const double postDb = bn::law::postChainMagDb(hz, bn::FilterMode::lowpass, 20000.0, 0.0, 0.0, sr);
                const double exp = bn::law::zPlaneMagDb(hz, morph, shift, res, osRate) + postDb;
                INFO("osRate=" << osRate << " morph=" << morph << " hz=" << hz << " meas=" << meas << " exp=" << exp);
                REQUIRE(std::abs(meas - exp) < 0.10);
            }
        }
    }
}

TEST_CASE("Picture truth: Transient Chirp allpass dispersion is flat |H| == 0.00 dB at fractional Dispersion",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    for (float disp : {0.0625f, 0.35f, 0.4375f, 0.5625f, 0.8125f, 1.0f}) {
        bn::Params p = bn::Params::defaults();
        p[bn::ParamId::splitMode] = static_cast<float>(bn::SplitMode::parallel);
        p[bn::ParamId::quality] = static_cast<float>(bn::QualityMode::fast1x);
        p[bn::ParamId::subShield] = 0.0f;
        p[bn::ParamId::limit] = 0.0f;
        p[bn::ParamId::filterMode] = static_cast<float>(bn::FilterMode::lowpass);
        p[bn::ParamId::filterHz] = 20000.0f;
        p[bn::ParamId::filterRes] = 0.0f;
        p[bn::ParamId::toneTilt] = 0.0f;
        p[bn::ParamId::laneAMod1] = static_cast<float>(bn::ModuleKind::transientChirp);
        p[bn::ParamId::laneAAmt1] = 0.0f;   // 0 punch so only allpass dispersion chain runs
        p[bn::ParamId::laneATone1] = 0.48f; // chirpFreq ~ 663 Hz
        p[bn::ParamId::laneAChar1] = disp;
        p[bn::ParamId::laneAMod2] = 0.0f;
        p[bn::ParamId::laneBMod1] = 0.0f;
        p[bn::ParamId::laneBMod2] = 0.0f;
        p[bn::ParamId::laneCMod1] = 0.0f;
        p[bn::ParamId::laneCMod2] = 0.0f;
        p[bn::ParamId::laneASolo] = 1.0f;
        p[bn::ParamId::laneAGain] = static_cast<float>(20.0 * std::log10(3.0));

        bn::ModRoutes emptyRoutes{};
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(emptyRoutes);
        eng.prepare(sr, 256);

        // Probe right at chirpFreq (~663 Hz) where dry/wet allpass mixing previously created a -inf dB null!
        for (double hz : {320.0, 663.0, 1400.0, 4200.0}) {
            eng.reset();
            constexpr double amp = 0.1;
            constexpr int N = 12288;
            std::vector<float> in(N), outL(N), outR(N);
            for (int i = 0; i < N; ++i)
                in[static_cast<std::size_t>(i)] = static_cast<float>(amp * std::sin(2.0 * hba::dsp::kPi * hz * i / sr));
            bn::TransportState tr{128.0, 0.0, true, true};
            bn::MidiState midi{};
            for (int off = 0; off < N; off += 256)
                eng.process(in.data() + off, in.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi);
            double sq = 0.0;
            for (int i = 6144; i < N; ++i)
                sq += static_cast<double>(outL[static_cast<std::size_t>(i)]) * outL[static_cast<std::size_t>(i)];
            const double meas = 20.0 * std::log10(std::max(std::sqrt(sq / 6144.0) / (amp / std::sqrt(2.0)), 1.0e-9));
            const double postDb = bn::law::postChainMagDb(hz, bn::FilterMode::lowpass, 20000.0, 0.0, 0.0, sr);
            INFO("disp=" << disp << " hz=" << hz << " meas=" << meas << " postDb=" << postDb);
            REQUIRE(std::abs(meas - postDb) < 0.08);
        }
    }
}

TEST_CASE("Picture truth: Modulating Mod 1 Speed and Motion actually steps played timing and output",
          "[engine][truth]") {
    bn::Params p = bn::Params::defaults();
    p[bn::ParamId::mod1On] = 1.0f;
    p[bn::ParamId::mod1Mode] = static_cast<float>(bn::ModMode::sync);
    p[bn::ParamId::mod1Rate] = 5.0f; // 1 bar (4 quarters in kLaneLengthQuarters)
    p[bn::ParamId::mod1Speed] = 1.0f;
    p[bn::ParamId::mod1Depth] = 1.0f;
    p[bn::ParamId::motion] = 1.0f;
    p[bn::ParamId::macro1] = 1.0f; // Drives mod1Speed +2 octaves -> x4!
    p[bn::ParamId::macro2] = 0.5f; // Halves Motion -> 0.5

    bn::ModRoutes routes{};
    routes[0] = bn::ModRoute{bn::ModSource::macro1, *bn::modDestFor(bn::ParamId::mod1Speed), 1.0f, {}};
    routes[1] = bn::ModRoute{bn::ModSource::macro2, *bn::modDestFor(bn::ParamId::motion), -1.0f, {}};

    bn::Engine eng;
    eng.setParams(p);
    eng.setRoutes(routes);
    eng.prepare(48000.0, 256);

    std::vector<float> z(256, 0.0f), oL(256, 0.0f), oR(256, 0.0f);
    // At ppq = 0.25 (1/4 of a 1-quarter cycle at x4 speed), sin(2*pi*0.25) == +1.0!
    bn::TransportState tr{120.0, 0.25, true, true};
    bn::MidiState midi{};
    eng.process(z.data(), z.data(), oL.data(), oR.data(), 256, tr, midi);

    const auto& tel = eng.telemetry();
    REQUIRE(tel.modTimes[0].speed == Approx(4.0).margin(1.0e-4));
    REQUIRE(tel.modTimes[0].quarters == Approx(1.0).margin(1.0e-4));
    REQUIRE(tel.modClocks[0] == Approx(0.25).margin(0.02));
    // Motion modulated from 1.0 down by 0.5 -> 0.5, so sine peak at phase 0.25 must be ~0.5 (not 1.0!).
    REQUIRE(tel.modOutputs[0] == Approx(0.5f).margin(0.08f));
}

TEST_CASE("Picture truth: Drawable LUT-ADAA2 matches drawn curve and suppresses aliasing > 30 dB", "[engine][truth]") {
    // 1. Slow DC ramp through LutAdaa2Processor matches the drawn curve on every preset.
    for (int p = 0; p < static_cast<int>(bn::LutShapePreset::count); ++p) {
        const auto curve = bn::lutPresetCurve(static_cast<bn::LutShapePreset>(p));
        bn::LutAdaa2Table table;
        table.build(curve);
        bn::LutAdaa2Processor proc;
        proc.reset();

        double maxErr = 0.0;
        constexpr int steps = 4000;
        for (int i = 0; i < steps; ++i) {
            const double u = -0.98 + 1.96 * static_cast<double>(i) / static_cast<double>(steps - 1);
            const double y = proc.process(table, u);
            if (i >= 4) {
                // Exact 1-sample ADAA2 group delay aligns y[i] with table.eval(u[i-1]).
                const double uPrev = -0.98 + 1.96 * static_cast<double>(i - 1) / static_cast<double>(steps - 1);
                maxErr = std::max(maxErr, std::abs(y - table.eval(uPrev)));
            }
        }
        INFO("LUT preset " << p << " max ramp error=" << maxErr);
        // Step has vertical jumps so ADAA2 smoothly averages across one tiny ramp step (~0.005); smooth curves < 1e-3.
        const double tol = (static_cast<bn::LutShapePreset>(p) == bn::LutShapePreset::step) ? 0.06 : 2.0e-3;
        REQUIRE(maxErr < tol);
    }

    // 2. Aliasing suppression proof: 1937 Hz sine driven 2.5x into SineFold LUT.
    // Compare naive 1x table lookup vs ADAA2 + 4x HIIR oversampling at non-harmonic alias floor.
    constexpr double sr = 48000.0;
    constexpr int N = 4096;
    const double f0 = 1937.0; // non-integer bin ratios make aliased foldbacks land cleanly between harmonics
    bn::LutAdaa2Table table;
    table.build(bn::lutPresetCurve(bn::LutShapePreset::sineFold));

    bn::LutAdaa2Processor adaa;
    hba::dsp::Oversampler os;
    os.prepare(4);

    std::vector<double> naiveBuf(N, 0.0), adaaBuf(N, 0.0);
    for (int i = 0; i < N + 256; ++i) {
        const double x = 0.90 * std::sin(2.0 * hba::dsp::kPi * f0 * static_cast<double>(i) / sr);
        const double yNaive = table.eval(x * 2.5);
        std::array<float, 4> up{};
        os.up(static_cast<float>(x), up.data());
        for (int k = 0; k < 4; ++k)
            up[static_cast<std::size_t>(k)] =
                static_cast<float>(adaa.process(table, static_cast<double>(up[static_cast<std::size_t>(k)]) * 2.5));
        const double yAdaa = static_cast<double>(os.down(up.data()));
        if (i >= 256) {
            naiveBuf[static_cast<std::size_t>(i - 256)] = yNaive;
            adaaBuf[static_cast<std::size_t>(i - 256)] = yAdaa;
        }
    }

    // Compute inharmonic alias energy (sum of DFT bins >= 500 Hz that are > 120 Hz from any k*f0 harmonic).
    const auto measureAliasDb = [&](const std::vector<double>& buf) {
        double aliasPow = 0.0;
        double fundPow = 0.0;
        for (int k = 1; k < N / 2; ++k) {
            const double hz = static_cast<double>(k) * sr / static_cast<double>(N);
            double re = 0.0, im = 0.0;
            const double w = 2.0 * hba::dsp::kPi * static_cast<double>(k) / static_cast<double>(N);
            for (int n = 0; n < N; ++n) {
                const double win =
                    0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * static_cast<double>(n) / static_cast<double>(N));
                const double s = buf[static_cast<std::size_t>(n)] * win;
                re += s * std::cos(w * static_cast<double>(n));
                im -= s * std::sin(w * static_cast<double>(n));
            }
            const double p = re * re + im * im;
            if (std::abs(hz - f0) < 60.0) {
                fundPow += p;
            } else if (hz > 500.0 && hz < 20000.0) {
                bool isHarmonic = false;
                for (int h = 1; h <= 12; ++h)
                    if (std::abs(hz - static_cast<double>(h) * f0) < 110.0)
                        isHarmonic = true;
                if (!isHarmonic)
                    aliasPow += p;
            }
        }
        return 10.0 * std::log10(std::max(aliasPow, 1.0e-30) / std::max(fundPow, 1.0e-30));
    };

    const double naiveAliasDb = measureAliasDb(naiveBuf);
    const double adaaAliasDb = measureAliasDb(adaaBuf);
    INFO("Naive alias = " << naiveAliasDb << " dB, ADAA2+4x alias = " << adaaAliasDb << " dB");
    REQUIRE(naiveAliasDb - adaaAliasDb > 30.0);
}

TEST_CASE("Picture truth: a lane's live spectrum draws a sine at its own frequency and in dB", "[engine][truth]") {
    // The lane page's own points (ui/src/deck.cpp) over what the engine reports.
    constexpr int kPoints = 128;
    struct Peak {
        double fromHz = 0.0, toHz = 0.0, db = 0.0;
    };
    const auto draw = [](double sr, bn::QualityMode quality, double hz, double gain) {
        auto p = bn::Params::defaults();
        p[bn::ParamId::splitMode] = static_cast<float>(bn::SplitMode::parallel);
        p[bn::ParamId::quality] = static_cast<float>(quality);
        bn::Engine engine;
        engine.setParams(p);
        engine.prepare(sr, 256);
        std::vector<float> in(256), left(256), right(256);
        for (int block = 0, n = 0; block < static_cast<int>(sr / 256.0); ++block) {
            for (auto& x : in)
                x = static_cast<float>(gain * std::sin(bn::law::kTwoPi * hz * static_cast<double>(n++) / sr));
            engine.process(in.data(), in.data(), left.data(), right.data(), 256, {}, {});
        }
        const auto& bands = engine.telemetry().specA;
        const double ratio = bn::law::spectrumHighHz(sr) / bn::law::kSpectrumLowHz;
        const float top = *std::ranges::max_element(bands);
        Peak peak{.db = static_cast<double>((top - 1.0f) * -bn::law::kSpectrumFloorDb)};
        for (int i = 0; i < kPoints; ++i) {
            const float unit = static_cast<float>(i) / static_cast<float>(kPoints - 1);
            if (bn::law::spectrumAt(bands, unit) < top - 1.0e-5f)
                continue;
            const double at = bn::law::kSpectrumLowHz * std::pow(ratio, static_cast<double>(unit));
            peak.fromHz = peak.fromHz > 0.0 ? peak.fromHz : at;
            peak.toHz = at;
        }
        return peak;
    };
    for (const double sr : {32000.0, 44100.0, 48000.0, 96000.0}) {
        for (const auto quality : {bn::QualityMode::fast1x, bn::QualityMode::studio2x}) {
            const double highHz = bn::law::spectrumHighHz(sr);
            // One bin of the analysis, and one step of the drawn points.
            auto p = bn::Params::defaults();
            p[bn::ParamId::quality] = static_cast<float>(quality);
            const double binHz = sr / bn::stftSizeFor(p, sr);
            const double step = std::pow(highHz / bn::law::kSpectrumLowHz, 1.0 / (kPoints - 1));
            for (const double hz : {45.0, 1000.0, 0.7 * highHz, 0.97 * highHz}) {
                const auto peak = draw(sr, quality, hz, 1.0);
                INFO("rate " << sr << ", bin " << binHz << " Hz, tone " << hz << " Hz drawn from " << peak.fromHz
                             << " to " << peak.toHz << " Hz at " << peak.db << " dB");
                CHECK(hz > peak.fromHz / step - binHz);
                CHECK(hz < peak.toHz * step + binHz);
                // No wider than the bands that hold the tone's bins.
                CHECK(peak.toHz - peak.fromHz < 0.11 * hz + 3.0 * binHz);
                // 20 dB down is drawn 20 dB down.
                CHECK(draw(sr, quality, hz, 0.1).db - peak.db == Approx(-20.0).margin(0.1));
            }
            // The lane is given a third, -9.54 dB. Down here a band averages one bin or two, so a sine centred on a
            // bin reads that or 2.5 dB less.
            const double low = draw(sr, quality, binHz * std::ceil(bn::law::kSpectrumLowHz / binHz), 1.0).db;
            INFO("rate " << sr << ", the lowest bin reads " << low << " dB");
            CHECK(low < -9.5);
            CHECK(low > -12.1);
        }
    }
}
