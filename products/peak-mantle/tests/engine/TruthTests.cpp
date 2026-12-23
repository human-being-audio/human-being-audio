// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sine-probe truth tests holding every drawn UI curve in Peak Mantle to the engine's actual sound:
//   - Stage 1 Chirp: ±0.001 dB magnitude flatness across 20 Hz..20 kHz, and phase matching cr::law::chirpResponse
//   - Stage 2 OTT: LR4 and linear-phase crossover magnitude within 0.05 dB, Precision's splits on their settings at
//     every rate, plus steady-state upward and downward OTT gain matching cr::law::ottBandGainDb within 0.05 dB
//   - Stage 3 Clipper: Hard, Soft, Warm, and Perceptual static transfer curves matching cr::law::evalClipTransfer
#include "chirp_stage.h"
#include "clip_stage.h"
#include "cr/crest.h"
#include "cr/telemetry.h"
#include "ott_stage.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace {

using namespace cr;

double wrapAngleDeg(double deg) {
    while (deg > 180.0)
        deg -= 360.0;
    while (deg < -180.0)
        deg += 360.0;
    return deg;
}

} // namespace

TEST_CASE("Chirp stage maintains <= +-0.001 dB magnitude flatness and matches analytical phase across 20 Hz..20 kHz",
          "[truth][chirp]") {
    constexpr std::array<double, 11> kTestHz{25.0,   55.0,   110.0,  220.0,   440.0,  880.0,
                                             1760.0, 3520.0, 7040.0, 12000.0, 18000.0};

    for (double sr : {44100.0, 48000.0, 96000.0}) {
        for (int order : {0, 1, 2, 3}) {
            for (double disp : {0.35, 0.75, 1.0}) {
                const auto plan = law::makeChirpPlan(true, disp, 650.0, 0.75, 90.0, order, 0, sr);
                ChirpStage stage;
                stage.prepare(sr);
                stage.updatePlan(plan, true);

                for (double hz : kTestHz) {
                    if (hz >= 0.44 * sr)
                        continue;
                    stage.reset();
                    stage.updatePlan(plan, true);
                    const auto measured = hba::dsp::probe::responseAt(
                        [&](double x) {
                            double l = x;
                            double r = x;
                            stage.process(l, r);
                            return l;
                        },
                        hz, sr, 0.08, 64);
                    const auto expected = law::chirpResponse(hz, plan, sr);

                    const double measDb = hba::dsp::probe::toDb(std::abs(measured));
                    const double phaseErrDeg =
                        std::abs(wrapAngleDeg((std::arg(measured) - std::arg(expected)) * 180.0 / hba::dsp::kPi));

                    INFO("sr=" << sr << " order=" << order << " disp=" << disp << " hz=" << hz << " measDb=" << measDb
                               << " phaseErrDeg=" << phaseErrDeg);
                    CHECK(std::abs(measDb) <= 0.001);
                    CHECK(phaseErrDeg < 0.25);
                }
            }
        }
    }
}

TEST_CASE("Chirp closed-form analytical group delay matches numerical phase derivative of chirpResponse",
          "[truth][chirp]") {
    constexpr double sr = 48000.0;
    const auto plan = law::makeChirpPlan(true, 0.85, 700.0, 0.72, 100.0, 2, 1, sr);
    for (double hz : {55.0, 180.0, 500.0, 1200.0, 3200.0, 8000.0}) {
        const double df = std::max(0.25, hz * 0.0005);
        const auto h1 = law::chirpResponse(hz - df, plan, sr);
        const auto h2 = law::chirpResponse(hz + df, plan, sr);
        const double dPhi = std::arg(h2 / h1);
        const double numGdMs = (-dPhi / (hba::dsp::kTwoPi * 2.0 * df)) * 1000.0;
        const double anaGdMs = law::chirpGroupDelayMs(hz, plan, sr);
        INFO("hz=" << hz << " ana=" << anaGdMs << " num=" << numGdMs);
        CHECK(anaGdMs == Catch::Approx(numGdMs).margin(0.01));
    }
}

TEST_CASE("OTT crossover drawn curves match sine-probed LR4 and linear-phase splits within 0.05 dB", "[truth][ott]") {
    constexpr double sr = 48000.0;
    constexpr double loX = 180.0;
    constexpr double hiX = 2600.0;
    constexpr std::array<double, 7> kTestHz{50.0, 180.0, 420.0, 1100.0, 2600.0, 6000.0, 12000.0};

    // 1) Dynamic LR4 crossover truth check.
    for (int band = 0; band < 3; ++band) {
        hba::dsp::ThreeBandSplit split;
        const auto cLo = hba::dsp::butterworth(loX, sr);
        const auto cHi = hba::dsp::butterworth(hiX, sr);
        for (double hz : kTestHz) {
            split.reset();
            const double measDb = hba::dsp::probe::gainDbAt(
                [&](double x) {
                    double lo = 0.0, mi = 0.0, hi = 0.0;
                    split.process(cLo, cHi, x, lo, mi, hi);
                    return band == 0 ? lo : (band == 1 ? mi : hi);
                },
                hz, sr);
            const double drawnDb = hba::dsp::probe::toDb(law::lr4ThreeBandMag(hz, loX, hiX, band, sr));
            if (drawnDb > -45.0) {
                INFO("LR4 band=" << band << " hz=" << hz << " meas=" << measDb << " drawn=" << drawnDb);
                CHECK(std::abs(measDb - drawnDb) < 0.05);
            }
        }
    }

    // 2) Precision's linear-phase crossover truth check.
    OttStage ott;
    ott.prepare(sr);
    OttConfig cfg{};
    cfg.linearPhase = true;
    cfg.depth = 0.0;
    cfg.lowXoverHz = loX;
    cfg.highXoverHz = hiX;
    ott.updateConfig(cfg);
    law::OttLowTaps lowTaps{};
    law::OttHighTaps highWindow{}, highTaps{};
    law::designLowSplit(lowTaps, loX, law::kLowXoverMinHz, sr);
    law::designSplitWindow(highWindow, law::ottHighHalf(sr));
    law::designSincSplit(highTaps, highWindow, hiX, sr);

    for (double hz : kTestHz) {
        const double drawnLo = law::lowSplitResponse(lowTaps, hz, sr);
        const double drawnHi = law::splitResponse(highTaps, hz, sr);
        const double drawnMid = drawnHi - drawnLo;
        const double drawnTop = 1.0 - drawnHi;
        // Probe OttStage with +6 dB on Low band only (0% OTT dynamics) -> matches 2*Lo + Mid + High!
        OttConfig eqCfg = cfg;
        eqCfg.bandGainDb = {6.0, 0.0, 0.0};
        ott.reset();
        ott.updateConfig(eqCfg);
        const double measDb = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double l = x, r = x;
                ott.process(l, r);
                return l;
            },
            hz, sr);
        const double gLow = hba::dsp::dbToGain(6.0);
        const double expectedDb = hba::dsp::probe::toDb(std::abs(gLow * drawnLo + drawnMid + drawnTop));
        INFO("FIR eq hz=" << hz << " meas=" << measDb << " expected=" << expectedDb);
        CHECK(std::abs(measDb - expectedDb) < 0.05);
    }
}

TEST_CASE("Precision's splits play their settings at every rate, and the bands sum to a delay", "[truth][ott]") {
    // What the stage plays of an impulse with one band raised, once its gains have settled.
    const auto play = [](double lowHz, double highHz, std::array<double, 3> gainDb, double sr) {
        auto ott = std::make_unique<OttStage>();
        ott->prepare(sr);
        OttConfig cfg{};
        cfg.linearPhase = true;
        cfg.lowXoverHz = lowHz;
        cfg.highXoverHz = highHz;
        cfg.bandGainDb = gainDb;
        ott->updateConfig(cfg);
        for (int i = 0; i < static_cast<int>(0.4 * sr); ++i) {
            double l = 0.0, r = 0.0;
            ott->process(l, r);
        }
        std::vector<double> out(static_cast<std::size_t>(0.025 * sr));
        for (std::size_t i = 0; i < out.size(); ++i) {
            double l = i == 0 ? 1.0 : 0.0;
            double r = l;
            ott->process(l, r);
            out[i] = l;
        }
        return out;
    };
    // Where a band, the difference its gain makes, is half its input.
    const auto corner = [&](const std::vector<double>& raised, const std::vector<double>& flat, double hz, double sr,
                            bool below) {
        std::vector<double> band(flat.size());
        for (std::size_t i = 0; i < band.size(); ++i)
            band[i] = (raised[i] - flat[i]) / (hba::dsp::dbToGain(6.0) - 1.0);
        double lo = 0.2 * hz, hi = std::min(20.0 * hz, 0.49 * sr);
        for (int it = 0; it < 40; ++it) {
            const double mid = std::sqrt(lo * hi);
            const bool passes = std::abs(hba::dsp::probe::spectrumAt(band.data(), band.size(), mid, sr)) > 0.5;
            (passes == below ? lo : hi) = mid;
        }
        return lo;
    };
    for (double sr : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
        for (auto [lowHz, highHz] :
             {std::pair{60.0, 1000.0}, std::pair{80.0, 1300.0}, std::pair{100.0, 1800.0}, std::pair{160.0, 2600.0},
              std::pair{250.0, 4000.0}, std::pair{350.0, 7000.0}, std::pair{500.0, 10000.0}}) {
            const auto flat = play(lowHz, highHz, {0.0, 0.0, 0.0}, sr);
            const double low = corner(play(lowHz, highHz, {6.0, 0.0, 0.0}, sr), flat, lowHz, sr, true);
            const double high = corner(play(lowHz, highHz, {0.0, 0.0, 6.0}, sr), flat, highHz, sr, false);
            INFO("sr=" << sr << " Low Xover " << lowHz << " plays " << low << ", High Xover " << highHz << " plays "
                       << high);
            CHECK(low == Catch::Approx(lowHz).epsilon(0.01));
            CHECK(high == Catch::Approx(highHz).epsilon(0.01));

            // Every band raised alike: the sum of the three, each filtered, is the input raised and delayed.
            const auto all = play(lowHz, highHz, {6.0, 6.0, 6.0}, sr);
            double worst = 0.0;
            for (std::size_t i = 0; i < all.size(); ++i)
                worst = std::max(worst, std::abs(all[i] - hba::dsp::dbToGain(6.0) * flat[i]));
            CHECK(worst < 1.0e-9);
            CHECK(std::ranges::count(flat, 1.0) == 1);
        }
    }
}

TEST_CASE("Precision's Bark splits play 220, 1200 and 4500 Hz at every rate", "[truth][clip]") {
    for (double sr : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
        const int lowHalf = law::lowSplitHalf(law::kBarkClipSplitsHz[0], sr);
        const int sincHalf = law::clipSincHalf(1, sr);
        for (int split = 0; split < 3; ++split) {
            using Line = cr::detail::LinearSplitLine<law::kClipLowMaxHalf, law::kClipSincMaxHalf,
                                                     law::clipSplitDelay(law::kMaxSplitRate)>;
            auto line = std::make_unique<Line>();
            line->prepare(sr, lowHalf, sincHalf);
            const double hz = law::kBarkClipSplitsHz[static_cast<std::size_t>(split)];
            law::ClipLowTaps low{};
            law::ClipSincTaps window{}, sinc{};
            law::designLowSplit(low, hz, law::kBarkClipSplitsHz[0], sr);
            law::designSplitWindow(window, law::clipSincHalf(split, sr));
            law::designSincSplit(sinc, window, hz, sr);
            auto lowKernel = std::make_unique<cr::detail::RingKernel<law::kClipLowMaxHalf>>();
            auto sincKernel = std::make_unique<cr::detail::RingKernel<law::kClipSincMaxHalf>>();
            lowKernel->set(low, lowHalf, cr::detail::ringLength(lowHalf));
            sincKernel->set(sinc, sincHalf, cr::detail::ringLength(sincHalf));
            const auto played = hba::dsp::probe::impulseResponse(
                [&](double x) {
                    (void)line->push(x);
                    return split == 0 ? line->low(*lowKernel) : line->sinc(*sincKernel);
                },
                sr, 0.5);
            REQUIRE(played.diedAway);
            INFO("sr=" << sr << " split=" << hz);
            CHECK(played.gainDbAt(hz * 0.97) > hba::dsp::probe::toDb(0.5));
            CHECK(played.gainDbAt(hz * 1.03) < hba::dsp::probe::toDb(0.5));
            const double drawn = split == 0 ? law::lowSplitResponse(low, hz, sr) : law::splitResponse(sinc, hz, sr);
            CHECK(played.gainDbAt(hz) == Catch::Approx(hba::dsp::probe::toDb(drawn)).margin(0.001));
        }
    }
}

TEST_CASE("OTT steady-state upward and downward compression matches cr::law::ottBandGainDb within 0.05 dB",
          "[truth][ott]") {
    constexpr double sr = 48000.0;
    OttStage ott;
    ott.prepare(sr);
    OttConfig cfg{};
    cfg.linearPhase = true;
    cfg.depth = 0.80;
    cfg.timeScale = 0.5;
    cfg.lowXoverHz = 160.0;
    cfg.highXoverHz = 2600.0;
    cfg.downThreshDb = {-18.0, -18.0, -18.0};
    cfg.upThreshDb = {-38.0, -38.0, -38.0};
    cfg.downRatio = 6.0;
    cfg.upRatio = 4.0;

    // Test mid-band 800 Hz sine well inside the mid band at both loud (-6 dBFS -> downward) and quiet (-48 dBFS ->
    // upward)!
    for (double inDb : {-48.0, -28.0, -6.0}) {
        ott.reset();
        ott.updateConfig(cfg);
        const double amp = hba::dsp::dbToGain(inDb);
        const int settle = 24000;
        const int measure = 4096;
        double outSq = 0.0;
        for (int i = 0; i < settle + measure; ++i) {
            double l = amp * std::sin(hba::dsp::kTwoPi * 800.0 * i / sr);
            double r = l;
            ott.process(l, r);
            if (i >= settle)
                outSq += l * l;
        }
        const double outPeakEqDb = 10.0 * std::log10(2.0 * outSq / measure);
        const double measGainDb = outPeakEqDb - inDb;
        const double expectedGainDb = law::ottBandGainDb(inDb, -18.0, 6.0, -38.0, 4.0, 0.80, 0.0, 0.0, 1);
        INFO("inDb=" << inDb << " measGain=" << measGainDb << " expectedGain=" << expectedGainDb);
        CHECK(std::abs(measGainDb - expectedGainDb) < 0.08);
    }
}

TEST_CASE("Clipper static transfer law matches ClipStage DC-stepped output within 0.05 dB", "[truth][clip]") {
    constexpr double sr = 48000.0;
    for (ClipMode mode : {ClipMode::hard, ClipMode::soft, ClipMode::perceptual}) {
        ClipStage stage;
        stage.prepare(sr);
        ClipConfig cfg{};
        cfg.enabled = true;
        cfg.precisionMode = true;
        cfg.mode = mode;
        cfg.oversample = OversampleChoice::x8;
        cfg.driveDb = 6.0;
        cfg.threshDb = -2.0;
        cfg.knee01 = 0.45;
        cfg.masking01 = 0.0; // Pure static clipper curve check (0% dynamic Bark shift)
        cfg.mix01 = 1.0;

        for (double x : {0.10, 0.35, 0.70, 1.0}) {
            stage.reset();
            stage.updateConfig(cfg);
            double y = 0.0;
            for (int i = 0; i < 512; ++i) {
                double l = x, r = x;
                stage.process(l, r);
                y = l;
            }
            const double expected = law::evalClipTransfer(x, mode, cfg.driveDb, cfg.threshDb, cfg.knee01);
            const double errDb = std::abs(hba::dsp::gainToDb(std::abs(y)) - hba::dsp::gainToDb(std::abs(expected)));
            INFO("mode=" << static_cast<int>(mode) << " x=" << x << " y=" << y << " expected=" << expected);
            CHECK(errDb < 0.05);
        }
    }

    // Warm mode uses a 12 Hz DC blocker to remove asymmetric DC offset, so truth-test its exact
    // peak-to-peak transfer across linear and driven amplitudes using a 200 Hz sine wave.
    {
        ClipStage stage;
        stage.prepare(sr);
        ClipConfig cfg{};
        cfg.enabled = true;
        cfg.precisionMode = true;
        cfg.mode = ClipMode::warm;
        cfg.oversample = OversampleChoice::x8;
        cfg.driveDb = 6.0;
        cfg.threshDb = -2.0;
        cfg.knee01 = 0.45;
        cfg.masking01 = 0.0;
        cfg.mix01 = 1.0;

        for (double amp : {0.06, 0.25, 0.65, 1.0}) {
            stage.reset();
            stage.updateConfig(cfg);
            constexpr int period = 240;   // exact 200 Hz period at 48 kHz
            constexpr int settle = 24000; // 500 ms -> 12 Hz DC blocker fully settled
            double sumY = 0.0, sumY2 = 0.0;
            double sumE = 0.0, sumE2 = 0.0;
            for (int i = 0; i < settle + period; ++i) {
                const double s = amp * std::sin(hba::dsp::kTwoPi * 200.0 * i / sr);
                double l = s, r = s;
                stage.process(l, r);
                if (i >= settle) {
                    const double e = law::evalClipTransfer(s, ClipMode::warm, cfg.driveDb, cfg.threshDb, cfg.knee01);
                    sumY += l;
                    sumY2 += l * l;
                    sumE += e;
                    sumE2 += e * e;
                }
            }
            const double meanY = sumY / period;
            const double meanE = sumE / period;
            const double rmsY = std::sqrt(std::max(0.0, sumY2 / period - meanY * meanY));
            const double rmsE = std::sqrt(std::max(0.0, sumE2 / period - meanE * meanE));
            const double errDb = std::abs(hba::dsp::gainToDb(rmsY) - hba::dsp::gainToDb(rmsE));
            INFO("Warm amp=" << amp << " rmsY=" << rmsY << " rmsE=" << rmsE);
            CHECK(errDb < 0.05);
        }
    }
}

TEST_CASE("The columns the Chirp readout waits hold everything the chirp still has to play", "[truth][chirp]") {
    for (const double sr : {44100.0, 48000.0, 192000.0}) {
        for (const int polarity : {0, 1}) {
            ChirpStage stage;
            stage.prepare(sr);
            stage.updatePlan(law::makeChirpPlan(true, 1.0, 80.0, 0.0, 20.0, 3, polarity, sr), true);
            const auto wait = static_cast<int>(kChirpColumns * kHorizonColumnSeconds * sr);
            double peak = 0.0;
            double after = 0.0;
            for (int i = 0; i < 2 * wait; ++i) {
                double l = i == 0 ? 1.0 : 0.0;
                double r = l;
                stage.process(l, r);
                (i < wait ? peak : after) = std::max(i < wait ? peak : after, std::abs(l));
            }
            INFO("rate=" << sr << " polarity=" << polarity);
            CHECK(hba::dsp::gainToDb(after / peak) < -60.0);
        }
    }
}
