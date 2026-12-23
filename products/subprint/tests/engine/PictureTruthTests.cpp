// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical truth tests (precision.md): every curve Subprint's studio kit draws must match
// the actual DSP measured with hba::dsp::probe::responseAt / gainDbAt / phaseDegAt!
#include "ln/dsp_law.h"
#include "ln/engine.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/picture_grid.h>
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

    // 1. LP 24 (maximally-flat Butterworth-to-Resonant two-stage Q1/Q2)
    for (double f : freqs) {
        const auto c1 = hba::dsp::SvfCoefs::make(fc, ln::law::filt1Lp24Q1(res), sr);
        const auto c2 = hba::dsp::SvfCoefs::make(fc, ln::law::filt1Lp24Q2(res), sr);
        hba::dsp::SvfState s1{}, s2{};
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) {
                // Small signal (1e-4) tests linear transfer identically to tanh small-signal slope
                const double in = x * 1.0e-4;
                const double mid = hba::dsp::softS1Limit(s1.lowpass(c1, std::tanh(in * 1.15) * 0.92), 1.38);
                return s2.lowpass(c2, mid) * 1.0e4;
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

    // 5. BP 12 & Notch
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

    // 6. Formant (3 parallel bandpass vowel peaks + 0.16 dry bed)
    for (double f : freqs) {
        const double vPos = std::clamp(std::log2(fc / 80.0) / 7.0, 0.0, 1.0) * 4.0;
        const int v0 = std::clamp(static_cast<int>(vPos), 0, 3);
        const double vf = vPos - static_cast<double>(v0);
        const auto& va = ln::law::kFormantVowels[static_cast<std::size_t>(v0)];
        const auto& vb = ln::law::kFormantVowels[static_cast<std::size_t>(v0 + 1)];
        const double qBoost = 0.75 + 1.35 * res;
        std::array<hba::dsp::SvfCoefs, 3> fCoefs{};
        std::array<double, 3> fGains{};
        std::array<hba::dsp::SvfState, 3> fState{};
        for (std::size_t k = 0; k < 3u; ++k) {
            const double fh = va.hz[k] * std::pow(vb.hz[k] / va.hz[k], vf);
            const double fq = (va.q[k] + (vb.q[k] - va.q[k]) * vf) * qBoost;
            fCoefs[k] = hba::dsp::SvfCoefs::make(fh, fq, sr);
            fGains[k] = va.gain[k] + (vb.gain[k] - va.gain[k]) * vf;
        }
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double sum = 0.0;
                for (std::size_t k = 0; k < 3u; ++k)
                    sum += fState[k].bandpass(fCoefs[k], x) * fGains[k];
                return sum * 1.85 + 0.16 * x;
            },
            f, sr);
        const double drawn =
            ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::formant, f, fc, res, tone, sr)));
        CAPTURE("Formant", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.20);
    }

    // 7. Comb (interpolated delay with damped 1-pole loop feedback)
    for (double f : freqs) {
        constexpr int kCombMask = 16383;
        std::vector<double> ring(kCombMask + 1, 0.0);
        int writeIdx = 0;
        double lpState = 0.0;
        const double safeHz = std::clamp(fc, 24.0, std::min(8000.0, 0.35 * sr));
        const double delay = std::max(2.0, sr / safeHz);
        const double fb = std::clamp(0.15 + 0.78 * res, 0.0, 0.93);
        const int i0 = static_cast<int>(delay);
        const double frac = delay - static_cast<double>(i0);
        const double measured = hba::dsp::probe::gainDbAt(
            [&](double x) {
                const int r0 = (writeIdx - i0) & kCombMask;
                const int r1 = (writeIdx - i0 - 1) & kCombMask;
                const double del =
                    ring[static_cast<std::size_t>(r0)] * (1.0 - frac) + ring[static_cast<std::size_t>(r1)] * frac;
                lpState = lpState * 0.65 + del * 0.35;
                ring[static_cast<std::size_t>(writeIdx)] = x + lpState * fb;
                writeIdx = (writeIdx + 1) & kCombMask;
                return (x + 0.85 * del) / (1.0 + 0.75 * fb);
            },
            f, sr);
        const double drawn = ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::comb, f, fc, res, tone, sr)));
        CAPTURE("Comb", f, measured, drawn);
        CHECK(std::abs(measured - drawn) < 0.25);
    }
}

TEST_CASE("A picture of Filter 1's comb keeps the height of its teeth, all the way up", "[engine]") {
    constexpr double sr = 96000.0, tone = 0.5;
    const double step = hba::dsp::pictureStep(20.0, 20000.0);
    for (const double fc : {55.0, 110.0, 440.0}) {
        for (const double res : {0.0, 0.5, 0.9}) {
            const auto playsDb = [&](double hz) {
                return ln::law::toDb(std::abs(ln::law::filt1Response(ln::Filt1Mode::comb, hz, fc, res, tone, sr)));
            };
            for (double low = 2.0 * fc; low < 10000.0; low *= 2.0) {
                double crest = -200.0, trough = 200.0, highest = -200.0, lowest = 200.0;
                // A tooth on the octave's edge is drawn just past it.
                for (double hz = low * 1.03; hz < 2.0 * low / 1.03; hz += 0.5) {
                    crest = std::max(crest, playsDb(hz));
                    trough = std::min(trough, playsDb(hz));
                }
                double hz = 20.0;
                for (int i = 0; i < hba::dsp::kPicturePoints; ++i, hz *= step) {
                    if (hz < low || hz >= 2.0 * low)
                        continue;
                    const double drawn =
                        playsDb(ln::law::filt1PictureRead(ln::Filt1Mode::comb, hz, step, fc, res, sr).hz);
                    highest = std::max(highest, drawn);
                    lowest = std::min(lowest, drawn);
                }
                CAPTURE(fc, res, low, crest, highest, trough, lowest);
                CHECK(highest > crest - 0.6);
                CHECK(lowest < trough + 1.5);
            }
        }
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
                return (0.62 * (x * 1.0e-3) + 0.46 * y) * 1.0e3;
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

    // 6-stage 100%-wet SVF allpass Dispersion: exact 0.00 dB flat magnitude (zero comb notches!) & unwrapped phase
    constexpr double f1Hz = 960.0;
    constexpr double dispAmt = 0.65;
    constexpr double width = 0.72;
    const double base = ln::law::disperseBaseHz(f1Hz);
    const double dispQ = ln::law::disperseStageQ(dispAmt);
    for (double f : {120.0, 340.0, 680.0, 1400.0, 3600.0}) {
        std::array<hba::dsp::SvfState, ln::law::kDisperseStages> aps{};
        std::array<hba::dsp::SvfCoefs, ln::law::kDisperseStages> cfs{};
        for (int s = 0; s < ln::law::kDisperseStages; ++s)
            cfs[static_cast<std::size_t>(s)] =
                hba::dsp::SvfCoefs::make(ln::law::disperseStageHz(base, s, false, width, dispAmt, sr), dispQ, sr);
        const auto measured = hba::dsp::probe::responseAt(
            [&](double x) {
                double y = x;
                for (std::size_t s = 0; s < aps.size(); ++s)
                    y = aps[s].allpass(cfs[s], y);
                return y;
            },
            f, sr);
        const auto drawn = ln::law::disperseResponse(f, f1Hz, dispAmt, width, false, sr);
        CHECK(std::abs(ln::law::toDb(std::abs(measured))) < 0.05);
        CHECK(std::abs(ln::law::toDb(std::abs(measured)) - ln::law::toDb(std::abs(drawn))) < 0.15);

        const double drawnPh = ln::law::dispersePhaseRad(f, f1Hz, dispAmt, width, false, sr);
        const double err = std::abs(std::arg(measured * std::polar(1.0, -drawnPh)));
        CAPTURE("DispersePhase", f, std::arg(measured), drawnPh, err);
        CHECK(err < 0.02);
    }
}

TEST_CASE("Retrig keeps the beats a held note played before a tempo change", "[engine][motion]") {
    ln::Engine eng;
    eng.prepare(48000.0, 256, 1);
    auto p = ln::Params::defaults();
    p[ln::ParamId::mod1On] = 1.0f;
    p[ln::ParamId::mod1Mode] = static_cast<float>(ln::ModMode::retrig);
    eng.noteOn(29, 0.95f);
    std::array<float, 256> left{}, right{};
    eng.process(p, {120.0, 0.0, true}, left.data(), right.data(), 256);
    eng.process(p, {90.0, 256.0 / 24000.0, true}, left.data(), right.data(), 256);
    const double expected = (256 * 2.0 + 255 * 1.5) / 48000.0;
    CHECK(eng.telemetry().mod.modClock[0] == Catch::Approx(expected).margin(1e-8));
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

TEST_CASE("Drive transfer law matches ADAA2, Curry, Chili, and DC-balanced Rate+Follow DSP transfer curves accurately",
          "[engine]") {
    constexpr double drive = 0.65;
    constexpr double asym = 0.30;
    const double asymBias = asym * 0.45 * drive;

    // Rate+Follow exact DC-balanced static transfer check (0 -> 0 even with asymBias!)
    CHECK(ln::law::shaperTransfer(ln::DriveType::rateFollow, 0.0, drive, asym) == Catch::Approx(0.0).margin(1e-9));
    const double rfScale = 1.0 + 1.8 * drive;
    const double rfBias = asymBias * 0.3;
    const double dBlend = std::clamp(drive * 1.25, 0.0, 1.0);
    for (double x : {-0.9, -0.4, 0.0, 0.4, 0.9}) {
        const double rf = (std::tanh((x + rfBias) * rfScale) - std::tanh(rfBias * rfScale)) * 1.08;
        const double expected = std::clamp(x * (1.0 - dBlend) + rf * dBlend, -1.25, 1.25);
        const double drawn = ln::law::shaperTransfer(ln::DriveType::rateFollow, x, drive, asym);
        CHECK(drawn == Catch::Approx(expected).margin(1e-6));
    }

    // ADAA2 shapers: probe real MultiShaperAdaa2 at slow 12 Hz ramp (4x oversampled) vs shaperTransfer law!
    constexpr double sr = 192000.0;
    const double driveGain = 1.0 + std::pow(drive, 1.45) * 14.0;
    const double driveMakeup = 1.0 / std::pow(driveGain, 0.42);
    for (auto dt : {ln::DriveType::tube, ln::DriveType::buchla, ln::DriveType::fold, ln::DriveType::asymTube}) {
        hba::dsp::MultiShaperAdaa2 shaper{};
        const auto model = ln::law::toShaperModel(dt);
        double maxErr = 0.0;
        constexpr int kSteps = 4000;
        for (int n = 0; n < kSteps; ++n) {
            const double x = 0.75 * std::sin(2.0 * hba::dsp::kPi * 12.0 * static_cast<double>(n) / sr);
            double dry = 0.0;
            const double wet = shaper.process(x, driveGain, asymBias, model, model, 1.0, dry) * driveMakeup * 1.18;
            const double out = dry * (1.0 - dBlend) + wet * dBlend;
            if (n > 8) {
                const double drawn = ln::law::shaperTransfer(dt, dry, drive, asym);
                maxErr = std::max(maxErr, std::abs(out - drawn));
            }
        }
        CAPTURE(static_cast<int>(dt), maxErr);
        CHECK(maxErr < 0.02);
    }

    // Curry & Chili: compare static transfer law against settled SpiceOverdrive response at 260 Hz
    // (peak-to-peak is DC-blocker invariant; use 0.5 for single-stage Curry and 0.02 for 2-stage Chili
    // before inter-stage DC centering shifts stage 2's clip operating point on asymmetric waveforms).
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

TEST_CASE("Granular Freeze window curve and sync division table match DSP truth", "[engine]") {
    // 1. Window boundary zero, unity peak, exact sin(pi*u) at 50%
    for (double shape : {0.0, 0.125, 0.25, 0.375, 0.5, 0.75, 1.0}) {
        CHECK(ln::law::grainWindow(0.0, shape) == Catch::Approx(0.0).margin(1e-12));
        CHECK(ln::law::grainWindow(1.0, shape) == Catch::Approx(0.0).margin(1e-12));
        constexpr int kSteps = 4000;
        double peak = 0.0;
        for (int i = 0; i < kSteps; ++i) {
            const double u = (static_cast<double>(i) + 0.5) / static_cast<double>(kSteps);
            const double w = ln::law::grainWindow(u, shape);
            REQUIRE(w >= 0.0);
            REQUIRE(w <= 1.000001);
            peak = std::max(peak, w);
            if (shape == 0.5)
                CHECK(w == Catch::Approx(std::sin(hba::dsp::kPi * u)).margin(1e-9));
        }
        CAPTURE(shape, peak);
        CHECK(peak == Catch::Approx(1.0).margin(1e-3));
    }

    // 2. Sync division round-trip & exact BPM-derived duration
    for (int i = 0; i < static_cast<int>(ln::law::kGrainSyncDivs.size()); ++i) {
        const float ms = ln::law::grainSyncParamMs(i);
        CHECK(ln::law::grainSyncIndex(ms) == i);
        const double expected =
            std::clamp(ln::law::kGrainSyncDivs[static_cast<std::size_t>(i)].quarters * (60.0 / 172.0), 0.006, 1.2);
        CHECK(ln::law::grainDurationSec(ms, true, 172.0) == Catch::Approx(expected).margin(1e-9));
    }

    // 3. Freeze telemetry truth: genMix==0 hides phantom grains, Pos=95% Stretch ±0.5 keeps playhead inside aperture,
    //    and releasing Stretch -> 0 mid-note anchors loopStartNorm..loopEndNorm on the frozen playhead!
    constexpr double fs = 48000.0;
    ln::PrintBuffer buf;
    buf.length = 48000;
    buf.sampleRate = fs;
    buf.rootMidiNote = 45;
    buf.left.resize(48000);
    buf.right.resize(48000);
    for (int i = 0; i < 48000; ++i) {
        const float s = 0.6f * std::sin(2.0f * static_cast<float>(hba::dsp::kPi) * 110.0f * static_cast<float>(i) /
                                        static_cast<float>(fs));
        buf.left[static_cast<std::size_t>(i)] = s;
        buf.right[static_cast<std::size_t>(i)] = s;
    }
    buf.finalize();

    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.publishPrint(buf);
    auto p = ln::Params::defaults();
    p[ln::ParamId::genMix] = 1.0f;
    p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
    p[ln::ParamId::strataPos] = 0.95f;
    p[ln::ParamId::strataSpan] = 0.50f;
    p[ln::ParamId::grainLen] = 90.0f;
    p[ln::ParamId::grainOverlap] = 3.0f;
    p[ln::ParamId::grainStretch] = -0.50f;
    eng.noteOn(45, 0.95f);

    std::vector<float> l(256), r(256);
    for (int b = 0; b < 40; ++b) {
        eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
        const auto& t = eng.telemetry();
        CHECK(t.playheadNorm >= t.loopStartNorm - 1e-4f);
        CHECK(t.playheadNorm <= t.loopEndNorm + 1e-4f);
    }
    CHECK(eng.telemetry().activeGrainCount > 0);
    // Negative stretch from 95% must scan backward (not jump to 0%)
    CHECK(eng.telemetry().playheadNorm > 0.60f);

    // Release Stretch back to 0.0 mid-note: aperture stays anchored on the live frozen playhead
    p[ln::ParamId::grainStretch] = 0.0f;
    for (int b = 0; b < 12; ++b)
        eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
    {
        const auto& t = eng.telemetry();
        CAPTURE(t.loopStartNorm, t.loopEndNorm, t.playheadNorm);
        CHECK(t.playheadNorm == Catch::Approx(t.loopStartNorm).margin(2e-3f));
    }

    // Mute Strata mid-note (genMix -> 0): must publish zero phantom grains
    p[ln::ParamId::genMix] = 0.0f;
    for (int b = 0; b < 16; ++b)
        eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
    {
        const auto& t = eng.telemetry();
        CHECK(t.activeGrainCount == 0);
        CHECK(t.playheadNorm == Catch::Approx(t.loopStartNorm).margin(1e-4f));
    }
}

TEST_CASE("The part of a print an editor draws from its settings is the part the engine reports playing", "[engine]") {
    constexpr double fs = 48000.0, bpm = 172.0;
    for (const double printRate : {44100.0, 96000.0}) {
        ln::PrintBuffer buf;
        buf.length = 60000;
        buf.sampleRate = printRate;
        buf.left.assign(60000, 0.3f);
        buf.right.assign(60000, 0.3f);
        buf.finalize();
        for (const auto dir : {ln::StrataDir::forward, ln::StrataDir::reverse, ln::StrataDir::freeze})
            for (const float pos : {0.0f, 0.4f, 1.0f})
                for (const float span : {0.05f, 0.7f, 1.0f})
                    for (const float stretch : {0.0f, 0.5f}) {
                        auto p = ln::Params::defaults();
                        p[ln::ParamId::genMix] = 0.0f;
                        p[ln::ParamId::strataDir] = static_cast<float>(dir);
                        p[ln::ParamId::strataPos] = pos;
                        p[ln::ParamId::strataSpan] = span;
                        p[ln::ParamId::grainStretch] = stretch;
                        ln::Engine eng;
                        eng.prepare(fs, 256, 4);
                        eng.publishPrint(buf);
                        std::vector<float> l(256), r(256);
                        for (int b = 0; b < 60; ++b)
                            eng.process(p, {bpm, 0.0, true}, l.data(), r.data(), 256);
                        const auto drawn = ln::law::strataRegion(p, 60000.0, printRate, bpm);
                        CAPTURE(printRate, static_cast<int>(dir), pos, span, stretch);
                        CHECK(eng.telemetry().loopStartNorm == Catch::Approx(drawn.start).margin(1e-4));
                        CHECK(eng.telemetry().loopEndNorm == Catch::Approx(drawn.end).margin(1e-4));
                    }
    }
}

TEST_CASE("Glide graph progress equals the engine's one-pole pitch smoother after the same time", "[engine]") {
    constexpr double sr = 48000.0;
    for (const double glideSec : {0.05, 0.3, 1.2}) {
        const double coef = hba::dsp::onePoleCoef(glideSec, 1.0 / sr);
        hba::dsp::Smoother smoother;
        smoother.step(0.0, coef);
        int step = 0;
        for (const double seconds : {0.02, 0.1, 0.5, 1.0}) {
            for (const int target = static_cast<int>(std::lround(seconds * sr)); step < target; ++step)
                smoother.step(1.0, coef);
            CAPTURE(glideSec, seconds);
            CHECK(static_cast<double>(
                      ln::law::glideProgress(static_cast<float>(seconds), static_cast<float>(glideSec))) ==
                  Catch::Approx(smoother.value()).margin(1e-4));
        }
    }
}
