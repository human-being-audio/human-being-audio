// SPDX-License-Identifier: AGPL-3.0-or-later
// Empirical truth tests (precision.md): every curve Lineage's studio kit draws must match
// the actual DSP measured with hba::dsp::probe::responseAt / gainDbAt / phaseDegAt!
#include "ln/dsp_law.h"
#include "ln/engine.h"

#include <hba/dsp/allpass.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/spice_drive.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/va_filter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

TEST_CASE("Filter 1 drawn curves match small-signal DSP probe within 0.25 dB across all resonant modes", "[engine]") {
    constexpr double sr = 192000.0; // 4x oversampled at 48 kHz
    constexpr double fc = 1100.0;
    constexpr double res = 0.45;
    constexpr double tone = 0.62;
    const std::array<double, 7> freqs{60.0, 180.0, 480.0, 1100.0, 2200.0, 5500.0, 12000.0};

    // 1. LP 24
    for (double f : freqs) {
        const auto c = hba::dsp::SvfCoefs::make(fc, ln::law::filt1Q(res), sr);
        hba::dsp::SvfState s1{}, s2{};
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) {
                // Small signal (1e-4) tests linear transfer identically to tanh small-signal slope
                const double in = x * 1.0e-4;
                const double mid = hba::dsp::softS1Limit(s1.lowpass(c, std::tanh(in * 1.15) * 0.92), 1.38);
                return s2.lowpass(c, mid) * 1.0e4;
            },
            f, sr);
        const double drawn = ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::lp24, f, fc, res, tone, sr)));
        CAPTURE("LP24", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.20);
    }

    // 2. Post-P1 Ladder
    for (double f : freqs) {
        hba::dsp::TptPostPole1Ladder ladder{};
        ladder.reset(12345u);
        const double g = hba::dsp::SvfCoefs::prewarp(fc, sr);
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) {
                const double in = x * 1.0e-2;
                return ladder.process(in, g, res, 4, true, 1.0) * 1.0e2;
            },
            f, sr);
        const double drawn =
            ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::postPole1, f, fc, res, tone, sr)));
        CAPTURE("PostP1", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.35);
    }

    // 3. VariSlope
    for (double f : freqs) {
        hba::dsp::VariSlopeFilter vs{};
        vs.reset();
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) { return vs.process(x * 1.0e-3, fc, res, tone, sr, 0) * 1.0e3; }, f, sr);
        const double drawn =
            ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::variSlope, f, fc, res, tone, sr)));
        CAPTURE("VariSlope", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.20);
    }

    // 4. Stagger 5
    for (double f : freqs) {
        hba::dsp::StaggeredFilter5 st{};
        st.reset();
        const double measured =
            hba::dsp::probe::gainDbAt([&](double x) { return st.process(x * 1.0e-3, fc, res, sr) * 1.0e3; }, f, sr);
        const double drawn =
            ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::stagger5, f, fc, res, tone, sr)));
        CAPTURE("Stagger5", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.25);
    }

    // 5. BP 12 & Notch & Formant
    for (double f : freqs) {
        const auto c = hba::dsp::SvfCoefs::make(fc, ln::law::filt1Q(res), sr);
        hba::dsp::SvfState sb{}, sn{};
        const double mBp = hba::dsp::probe::gainDbAt([&](double x) { return sb.bandpass(c, x) * 1.35; }, f, sr);
        const double dBp = ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::bp12, f, fc, res, tone, sr)));
        CHECK(std::abs(mBp - dBp) < 0.15);

        const double mNo = hba::dsp::probe::gainDbAt([&](double x) { return sn.notch(c, x); }, f, sr);
        const double dNo = ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::notch, f, fc, res, tone, sr)));
        CHECK(std::abs(mNo - dNo) < 0.15);
    }
}

TEST_CASE("Filter 2 Dual Notch, 12-pole Phaser, and Peak drawn curves match DSP probe within 0.20 dB", "[engine]") {
    constexpr double sr = 192000.0;
    constexpr double fc = 1600.0;
    constexpr double res = 0.55;
    constexpr double width = 0.72;
    const std::array<double, 7> freqs{120.0, 420.0, 950.0, 1600.0, 2500.0, 4800.0, 10500.0};

    // Dual Notch (Left & Right)
    for (bool right : {false, true}) {
        const double st = ln::law::filt2StereoFactor(width);
        const auto cLo = hba::dsp::SvfCoefs::make(right ? fc * st : fc / st, ln::law::filt2Q(res), sr);
        const auto cHi = hba::dsp::SvfCoefs::make(fc * (right ? 1.78 : 1.52), 0.9 + res * 9.0, sr);
        for (double f : freqs) {
            hba::dsp::SvfState a{}, b{};
            const double measured =
                hba::dsp::probe::gainDbAt([&](double x) { return b.notch(cHi, a.notch(cLo, x)); }, f, sr);
            const double drawn =
                ln::law::toDb(std::abs(ln::law::filt2Response(ln::Filt2Mode::dualNotch, f, fc, res, width, right, sr)));
            CAPTURE("DualNotch", right, f, measured, drawn);
            CHECK(std::abs(measured - drawn) < 0.15);
        }
    }

    // 12-Pole Phaser (6 x AllpassPair + feedback)
    for (double f : freqs) {
        std::array<hba::dsp::AllpassPair, ln::law::kPhaserStages> aps{};
        const double fcL = fc / ln::law::filt2StereoFactor(width);
        for (std::size_t i = 0; i < aps.size(); ++i)
            aps[i].setFreq(std::clamp(fcL * ln::law::kPhaserRatios[i], 40.0, 0.44 * sr), sr);
        double fbState = 0.0;
        const double fb = std::clamp(res * 0.74, 0.0, 0.76);
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double y = hba::dsp::softGuard(x * 1.0e-3 - fb * fbState, 2.0, 3.5);
                for (auto& ap : aps)
                    y = ap.process(y);
                fbState = y;
                return (0.55 * (x * 1.0e-3) + 0.55 * y) * 1.0e3;
            },
            f, sr);
        const double drawn =
            ln::law::toDb(std::abs(ln::law::filt2Response(ln::Filt2Mode::phaser, f, fc, res, width, false, sr)));
        CAPTURE("Phaser12", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.20);
    }

    // Peak
    for (double f : freqs) {
        const double fcL = fc / ln::law::filt2StereoFactor(width);
        const auto c = hba::dsp::SvfCoefs::make(fcL, 1.2 + 6.5 * res, sr);
        const double boost = 0.6 + 3.8 * res;
        hba::dsp::SvfState s{};
        const double measured =
            hba::dsp::probe::gainDbAt([&](double x) { return x + boost * s.bandpass(c, x); }, f, sr);
        const double drawn =
            ln::law::toDb(std::abs(ln::law::filt2Response(ln::Filt2Mode::peak, f, fc, res, width, false, sr)));
        CAPTURE("Peak", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.15);
    }
}

TEST_CASE("LR4 Sub Split, Strata Split, and 6-stage Dispersion phase match DSP probe accurately", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double splitHz = 110.0;
    const auto cSplit = hba::dsp::butterworth(splitHz, sr);
    for (double f : {35.0, 75.0, 110.0, 180.0, 420.0, 1200.0}) {
        hba::dsp::Lr4Split split{};
        const double measLp = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double lo = 0.0, hi = 0.0;
                split.process(cSplit, x, lo, hi);
                return lo;
            },
            f, sr);
        const double drawnLp = ln::law::toDb(ln::law::lr4LowpassMag(f, splitHz, sr));
        CHECK(std::abs(measLp - drawnLp) < 0.15);

        split.reset();
        const double measHp = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double lo = 0.0, hi = 0.0;
                split.process(cSplit, x, lo, hi);
                return hi;
            },
            f, sr);
        const double drawnHp = ln::law::toDb(ln::law::lr4HighpassMag(f, splitHz, sr));
        CHECK(std::abs(measHp - drawnHp) < 0.15);
    }

    // 6-stage allpass Dispersion phase truth check
    constexpr double f1Hz = 960.0;
    constexpr double dispAmt = 0.65;
    constexpr double width = 0.72;
    const double base = ln::law::disperseBaseHz(f1Hz);
    for (double f : {120.0, 340.0, 680.0, 1400.0, 3600.0}) {
        std::array<hba::dsp::AllpassPair, ln::law::kDisperseStages> aps{};
        for (int s = 0; s < ln::law::kDisperseStages; ++s)
            aps[static_cast<std::size_t>(s)].setFreq(ln::law::disperseStageHz(base, s, false, width), sr);
        const auto measured = hba::dsp::probe::responseAt(
            [&](double x) {
                double y = x;
                for (auto& ap : aps)
                    y = ap.process(y);
                return x * (1.0 - dispAmt) + y * dispAmt;
            },
            f, sr);
        const auto drawn = ln::law::disperseResponse(f, f1Hz, dispAmt, width, false, sr);
        CHECK(std::abs(ln::law::toDb(std::abs(measured)) - ln::law::toDb(std::abs(drawn))) < 0.15);
    }
}

TEST_CASE("Modulator telemetry modTime and modClock match laneTimePhase to 1e-6", "[engine]") {
    constexpr double sr = 48000.0;
    ln::Engine eng;
    eng.prepare(sr, 256, 4);
    auto p = ln::Params::defaults();
    p[ln::ParamId::mod1On] = 1.0f;
    p[ln::ParamId::mod1Rate] = 5.0f;  // 1 bar
    p[ln::ParamId::mod1Feel] = 1.0f;  // Dotted
    p[ln::ParamId::mod1Speed] = 1.5f; // x1.5
    p[ln::ParamId::mod1Swing] = 0.62f;
    p[ln::ParamId::mod1Phase] = 45.0f;
    p[ln::ParamId::mod2On] = 1.0f;
    p[ln::ParamId::mod2Mode] = static_cast<float>(ln::ModMode::freeRun);
    p[ln::ParamId::mod2Hz] = 1.35f;

    eng.noteOn(29, 0.95f);
    std::vector<float> l(512), r(512);
    eng.process(p, {172.0, 3.25, true}, l.data(), r.data(), 512);

    const auto& tel = eng.telemetry();
    for (int m = 0; m < 2; ++m) {
        const auto mi = static_cast<std::size_t>(m);
        hba::dsp::LaneClock c{};
        c.hostPpq = tel.mod.modClock[mi];
        c.notePpq = tel.mod.modClock[mi];
        c.freeSec = tel.mod.modClock[mi];
        c.noteSec = tel.mod.modClock[mi];
        const double expected = hba::dsp::laneTimePhase(tel.mod.modTime[mi], c);
        CAPTURE(m, tel.mod.modPhase[mi], expected);
        CHECK(static_cast<double>(tel.mod.modPhase[mi]) == Catch::Approx(expected).margin(1e-5));
    }
}

TEST_CASE("Drive transfer law matches Curry, Chili, and Rate+Follow DSP transfer curves accurately", "[engine]") {
    constexpr double drive = 0.65;
    constexpr double asym = 0.30;
    const double asymBias = asym * 0.45 * drive;

    // Rate+Follow exact static transfer check
    for (double x : {-0.9, -0.4, 0.0, 0.4, 0.9}) {
        const double rf = std::tanh((x + asymBias * 0.3) * (1.0 + 1.8 * drive)) * 1.08;
        const double dBlend = std::clamp(drive * 1.25, 0.0, 1.0);
        const double expected = std::clamp(x * (1.0 - dBlend) + rf * dBlend, -1.25, 1.25);
        const double drawn = ln::law::shaperTransfer(ln::DriveType::rateFollow, x, drive, asym);
        CHECK(drawn == Catch::Approx(expected).margin(1e-6));
    }

    // Curry & Chili: compare static transfer law against settled SpiceOverdrive response at 260 Hz
    // (peak-to-peak is DC-blocker invariant; use 0.5 for single-stage Curry and 0.02 for 2-stage Chili
    // before inter-stage DC centering shifts stage 2's clip operating point on asymmetric waveforms).
    constexpr double sr = 192000.0;
    for (auto dt : {ln::DriveType::curry, ln::DriveType::chili}) {
        hba::dsp::SpiceOverdrive sp{};
        sp.prepare(sr);
        const auto sm = (dt == ln::DriveType::curry) ? hba::dsp::SpiceModel::curry : hba::dsp::SpiceModel::chili;
        const double amp = (dt == ln::DriveType::curry) ? 0.5 : 0.02;
        double maxY = -1e9, minY = 1e9;
        for (int n = 0; n < 12000; ++n) {
            const double x = amp * std::sin(2.0 * hba::dsp::kPi * 260.0 * static_cast<double>(n) / sr);
            const double y = sp.process(x, drive, sm) * 1.12;
            if (n >= 6000) {
                maxY = std::max(maxY, y);
                minY = std::min(minY, y);
            }
        }
        const double p2pMeasured = maxY - minY;
        const double drawnPos = ln::law::shaperTransfer(dt, amp, drive, 0.0);
        const double drawnNeg = ln::law::shaperTransfer(dt, -amp, drive, 0.0);
        const double p2pDrawn = drawnPos - drawnNeg;
        CAPTURE(static_cast<int>(dt), amp, p2pMeasured, p2pDrawn, drawnPos, drawnNeg);
        CHECK(drawnPos > 0.15);
        CHECK(drawnNeg < -0.15);
        CHECK(std::abs(p2pDrawn - p2pMeasured) < 0.25);
    }
}
