// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Exact analytical DSP transfer & curve laws shared by Subprint's engine, studio kit graphs,
// and empirical probe truth tests (precision.md: one formula, two readers).
#pragma once

#include "ln/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/picture_grid.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace ln::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;

// The SVF prototypes its filters play (hba/dsp/svf_response.h).
using hba::dsp::response::bilinearRatio;
using hba::dsp::response::svfAllpass;
using hba::dsp::response::svfBp;
using hba::dsp::response::svfHp;
using hba::dsp::response::svfLp;
using hba::dsp::response::svfNotch;

inline constexpr int kDisperseStages = 6;
inline constexpr int kPhaserStages = 6; // 12 poles: six 2nd-order allpass pairs

struct FormantVowel {
    std::array<double, 3> hz;
    std::array<double, 3> q;
    std::array<double, 3> gain;
};
inline constexpr std::array<FormantVowel, 5> kFormantVowels{{
    {{730.0, 1090.0, 2440.0}, {6.0, 8.0, 10.0}, {1.0, 0.68, 0.32}},  // a
    {{660.0, 1720.0, 2410.0}, {6.0, 8.5, 10.0}, {1.0, 0.74, 0.36}},  // ae
    {{270.0, 2290.0, 3010.0}, {6.5, 9.5, 11.0}, {0.95, 0.72, 0.38}}, // i
    {{570.0, 840.0, 2410.0}, {6.0, 8.0, 10.0}, {1.0, 0.72, 0.28}},   // o
    {{300.0, 870.0, 2240.0}, {6.5, 8.0, 10.0}, {1.0, 0.62, 0.24}},   // u
}};

inline constexpr std::array<double, kPhaserStages> kPhaserRatios{0.34, 0.62, 1.05, 1.72, 2.75, 4.20};

// One of hba::dsp::AllpassPair's two sections: (-c + z^-1) / (1 - c z^-1).
inline std::complex<double> allpass1(double hz, double cutoff, double sr) noexcept {
    const double c = hba::dsp::allpassCoef(cutoff, sr);
    const double w = kTwoPi * hz / sr;
    const std::complex<double> zInv = std::polar(1.0, -w);
    return (-c + zInv) / (1.0 - c * zInv);
}

inline std::complex<double> allpassPair(double hz, double cutoff, double sr) noexcept {
    const auto h = allpass1(hz, cutoff, sr);
    return h * h;
}

inline double filt1Q(double res01) noexcept HBA_NONBLOCKING {
    return 0.65 + std::pow(std::clamp(res01, 0.0, 1.0), 1.55) * 9.5;
}

// Maximally-flat 4th-order Butterworth-to-Resonant staging for LP 24:
// res = 0 -> exact Butterworth (Q1 = 0.5412, Q2 = 1.3066, 0.0 dB ripple, -3 dB at cutoff);
// res > 0 -> smooth musical +3..+18 dB peak without Q^2 kazoo whistling!
inline double filt1Lp24Q1(double res01) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res01, 0.0, 1.0);
    return 0.541196100146197 + 0.65 * r * r;
}

inline double filt1Lp24Q2(double res01) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res01, 0.0, 1.0);
    return 1.3065629648763766 + 6.8 * std::pow(r, 1.75);
}

inline double filt1EffectiveHz(double cutoffHz, double keytrack01, double noteMidi) noexcept HBA_NONBLOCKING {
    // 0 dB offset at F1 (MIDI 29), tracks note pitch cleanly above/below
    const double semitones = (noteMidi - 29.0) * std::clamp(keytrack01, 0.0, 1.0);
    return std::clamp(cutoffHz * std::exp2(semitones / 12.0), 24.0, 18000.0);
}

inline double freqShiftHz(double cutoffHz) noexcept HBA_NONBLOCKING {
    return std::clamp(std::log2(std::max(cutoffHz, 20.0) / 600.0) * 145.0, -720.0, 720.0);
}

inline double filt2Q(double res01) noexcept HBA_NONBLOCKING {
    return 0.75 + std::pow(std::clamp(res01, 0.0, 1.0), 1.4) * 11.0;
}

inline double filt2StereoFactor(double width01) noexcept HBA_NONBLOCKING {
    return 1.0 + 0.075 * std::clamp(width01, 0.0, 1.0);
}

inline double disperseBaseHz(double filt1Hz) noexcept HBA_NONBLOCKING {
    return std::clamp(filt1Hz * 0.65, 90.0, 2800.0);
}

// True 100%-wet flat-magnitude 6-stage 2nd-order SVF Allpass Disperser:
// - For disperse >= 0.01: 100%-wet pure allpass (|H(e^jw)| == 1.000 at every frequency — ZERO comb notches!).
// - For disperse in [0.03, 1.0]: 100% sample-rate-independent stage frequencies across >= 44.1 kHz SRs.
// - For disperse in [0.0, 0.01): click-free turn-on ramp at 0.4995*sr where phase < 2 deg (< 0.01 dB ripple).
inline double disperseWetMix(double disperse01) noexcept HBA_NONBLOCKING {
    return std::clamp(disperse01 / 0.01, 0.0, 1.0);
}

inline double disperseStageHz(double baseHz, int stage, bool right, double width01, double disperse01,
                              double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double nyqIdle = 0.49 * sr; // matches SvfCoefs::make exact upper clamp (zero silent clamping)
    const double engageTop = std::min(20000.0, 0.47 * sr);
    const double target = std::clamp(baseHz * (0.72 + 0.14 * static_cast<double>(stage)) *
                                         (right ? (1.0 + 0.012 * std::clamp(width01, 0.0, 1.0)) : 1.0),
                                     std::min(40.0, engageTop), engageTop);
    const double d = std::clamp(disperse01, 0.0, 1.0);
    if (d <= 0.01)
        return nyqIdle;
    if (d < 0.03) {
        const double t = (d - 0.01) / 0.02;
        const double u = t * t * (3.0 - 2.0 * t);
        return nyqIdle * std::pow(engageTop / nyqIdle, u);
    }
    const double engage = std::clamp((d - 0.03) / 0.19, 0.0, 1.0);
    const double u = engage * engage * (3.0 - 2.0 * engage);
    return engageTop * std::pow(target / engageTop, u);
}

inline double disperseStageQ(double disperse01) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(disperse01, 0.0, 1.0);
    return 0.45 + 1.85 * std::pow(d, 1.15);
}

inline constexpr double kCombWet = 0.85; // how much of the comb's delay is heard beside its input

// Filter 1's comb at `hz`: its delay, and what of the delay goes back in, through the low-pass in the loop.
struct Filt1Comb {
    double feedback;
    std::complex<double> delay, fed;
};
inline Filt1Comb filt1Comb(double hz, double cutoffHz, double res01, double osRate) noexcept {
    const double sr = std::max(osRate, 8000.0);
    const double safeHz = std::clamp(cutoffHz, 24.0, std::min(8000.0, 0.35 * sr));
    const double d = std::max(2.0, sr / safeHz);
    const double w = kTwoPi * hz / sr;
    const double dFloor = std::floor(d);
    const double frac = d - dFloor;
    const double fb = std::clamp(0.15 + 0.78 * std::clamp(res01, 0.0, 1.0), 0.0, 0.93);
    return {fb, std::polar(1.0 - frac, -w * dFloor) + std::polar(frac, -w * (dFloor + 1.0)),
            fb * (0.35 / (1.0 - 0.65 * std::polar(1.0, -w)))};
}

// Small-signal complex response of Filter 1 at `hz` (running at `osRate`).
inline std::complex<double> filt1Response(Filt1Mode mode, double hz, double cutoffHz, double res01, double tone01,
                                          double osRate) noexcept {
    const double sr = std::max(osRate, 8000.0);
    const double fc = std::clamp(cutoffHz, 24.0, 0.44 * sr);
    const double r = std::clamp(res01, 0.0, 1.0);
    const double q = filt1Q(r);

    switch (mode) {
    case Filt1Mode::lp24: {
        // Small-signal slope of std::tanh(x * 1.15) * 0.92 is 1.15 * 0.92 = 1.058.
        return (1.15 * 0.92) * svfLp(hz, fc, filt1Lp24Q1(r), sr) * svfLp(hz, fc, filt1Lp24Q2(r), sr);
    }
    case Filt1Mode::postPole1: {
        const double k = 4.65 * r * (0.62 + 0.38 * r);
        const std::complex<double> s(0.0, bilinearRatio(hz, fc, sr));
        const auto onePlusS = std::complex<double>(1.0, 0.0) + s;
        const auto p4 = onePlusS * onePlusS * onePlusS * onePlusS;
        return (1.0 + 0.32 * r) / (p4 + k);
    }
    case Filt1Mode::variSlope: {
        const double sl = std::clamp(tone01, 0.0, 1.0);
        const std::complex<double> s(0.0, bilinearRatio(hz, fc, sr));
        const auto p1 = 1.0 / (std::complex<double>(1.0, 0.0) + s);
        const auto p2 = svfLp(hz, fc, 0.707 + 3.4 * r * r, sr);
        const auto p4 = p2 * svfLp(hz, fc, 0.707 + 1.8 * r * r, sr);
        const auto p6 = p4 * svfLp(hz, fc, 0.707 + 1.2 * r * r, sr);
        std::complex<double> fwd = p4;
        const double seg = sl * 3.0;
        if (seg < 1.0)
            fwd = p1 + seg * (p2 - p1);
        else if (seg < 2.0)
            fwd = p2 + (seg - 1.0) * (p4 - p2);
        else
            fwd = p4 + (seg - 2.0) * (p6 - p4);
        const double fb = 0.48 * r * r;
        const std::complex<double> zInv = std::polar(1.0, -kTwoPi * hz / sr);
        return fwd / (1.0 + fb * zInv * fwd);
    }
    case Filt1Mode::stagger5: {
        constexpr std::array<double, 5> kRatios{0.36, 0.64, 1.00, 1.62, 2.55};
        constexpr std::array<double, 5> kWeights{0.72, -0.58, 0.92, -0.64, 0.52};
        const double fcSafe = std::clamp(cutoffHz, 40.0, 0.32 * sr);
        const double qSt = 1.6 + 8.5 * r * r;
        const double fb = 0.42 * r;
        const std::complex<double> zInv = std::polar(1.0, -kTwoPi * hz / sr);
        std::complex<double> sum{0.0, 0.0};
        for (std::size_t i = 0; i < 5u; ++i) {
            const double f = std::clamp(fcSafe * kRatios[i], 30.0, 0.45 * sr);
            sum += kWeights[i] * svfBp(hz, f, qSt, sr);
        }
        const double f0 = std::clamp(fcSafe * kRatios[0], 30.0, 0.45 * sr);
        const auto lp0 = svfLp(hz, f0, qSt, sr);
        // After stages[0].bandpass(): ic2[n] = 2*v2[n] - ic2[n-1] => IC2(z) = 2/(1 + z^-1) * H_lp(z)
        const auto denom = 1.0 + zInv;
        const auto ic2 = std::norm(denom) > 1.0e-18 ? (2.0 / denom) * lp0 : std::complex<double>{0.0, 0.0};
        const auto fwd = sum * 0.78 + ic2 * 0.35 + 0.25;
        return fwd / (1.0 + fb * zInv * fwd);
    }
    case Filt1Mode::bp12:
        return svfBp(hz, fc, q, sr) * 1.35;
    case Filt1Mode::notch:
        return svfNotch(hz, fc, q, sr);
    case Filt1Mode::formant: {
        const double vPos = std::clamp(std::log2(fc / 80.0) / 7.0, 0.0, 1.0) * 4.0;
        const int v0 = std::clamp(static_cast<int>(vPos), 0, 3);
        const double vf = vPos - static_cast<double>(v0);
        const auto& a = kFormantVowels[static_cast<std::size_t>(v0)];
        const auto& b = kFormantVowels[static_cast<std::size_t>(v0 + 1)];
        const double qBoost = 0.75 + 1.35 * r;
        std::complex<double> sum{0.0, 0.0};
        for (std::size_t k = 0; k < 3u; ++k) {
            const double fh = a.hz[k] * std::pow(b.hz[k] / a.hz[k], vf);
            const double fq = (a.q[k] + (b.q[k] - a.q[k]) * vf) * qBoost;
            const double fg = a.gain[k] + (b.gain[k] - a.gain[k]) * vf;
            sum += svfBp(hz, fh, fq, sr) * fg;
        }
        return sum * 1.85 + 0.16;
    }
    case Filt1Mode::comb: {
        const auto comb = filt1Comb(hz, cutoffHz, r, sr);
        const auto loop = 1.0 / (1.0 - comb.fed * comb.delay);
        return ((1.0 + kCombWet * comb.delay * loop) / (1.0 + 0.75 * comb.feedback));
    }
    case Filt1Mode::freqShift:
        return {1.0, 0.0};
    }
    return {1.0, 0.0};
}

// Where a picture whose points are `step` apart (hba/dsp/picture_grid.h) reads Filter 1 at `hz`. The comb peaks where
// its loop comes round in phase and dips where the loop's numerator does, and the low-pass in the loop parts the two.
inline hba::dsp::PictureRead filt1PictureRead(Filt1Mode mode, double hz, double step, double cutoffHz, double res01,
                                              double osRate) noexcept {
    if (mode != Filt1Mode::comb)
        return {hz};
    const auto readBy = [&](bool trough) {
        const auto round = [&](double at) {
            const auto comb = filt1Comb(at, cutoffHz, res01, osRate);
            return (trough ? kCombWet - comb.fed : comb.fed) * comb.delay;
        };
        const std::complex<double> here = round(hz);
        const double turn = std::arg(round(hz * 1.0001) * std::conj(here)) / (hz * 0.0001);
        return hba::dsp::pictureComb(hz, step, std::arg(here), turn);
    };
    const auto read = readBy(false);
    return read.at == hba::dsp::PictureRead::At::trough ? readBy(true) : read;
}

// Small-signal complex response of Filter 2 at `hz` (running at `osRate`).
inline std::complex<double> filt2Response(Filt2Mode mode, double hz, double cutoffHz, double res01, double width01,
                                          bool right, double osRate) noexcept {
    const double sr = std::max(osRate, 8000.0);
    const double r = std::clamp(res01, 0.0, 1.0);
    const double q = filt2Q(r);
    const double st = filt2StereoFactor(width01);
    const double fc = std::clamp(right ? cutoffHz * st : cutoffHz / st, 40.0, 0.44 * sr);

    switch (mode) {
    case Filt2Mode::notch:
        return svfNotch(hz, fc, q, sr);
    case Filt2Mode::dualNotch: {
        const double qHi = 0.9 + r * 9.0;
        const double fcHi = std::clamp(cutoffHz * (right ? 1.78 : 1.52), 80.0, 0.44 * sr);
        return svfNotch(hz, fc, q, sr) * svfNotch(hz, fcHi, qHi, sr);
    }
    case Filt2Mode::lp12:
        return svfLp(hz, fc, q, sr);
    case Filt2Mode::bp12:
        return svfBp(hz, fc, q, sr) * 1.30;
    case Filt2Mode::phaser: {
        std::complex<double> ap{1.0, 0.0};
        for (int i = 0; i < kPhaserStages; ++i)
            ap *= allpassPair(hz, std::clamp(fc * kPhaserRatios[static_cast<std::size_t>(i)], 40.0, 0.44 * sr), sr);
        const double fb = std::clamp(r * 0.74, 0.0, 0.76);
        const std::complex<double> zInv = std::polar(1.0, -kTwoPi * hz / sr);
        const auto wet = ap / (1.0 + fb * zInv * ap);
        return 0.62 + 0.46 * wet;
    }
    case Filt2Mode::peak: {
        // Resonant stereo bell peak: unity outside band, +3..+15 dB boost around fc
        const double boost = 0.6 + 3.8 * r;
        return 1.0 + boost * svfBp(hz, fc, 1.2 + 6.5 * r, sr);
    }
    }
    return {1.0, 0.0};
}

// LR4 low-pass / high-pass magnitude at `hz` (two cascaded Butterworth SVFs at `sampleRate`).
inline double lr4LowpassMag(double hz, double cutoffHz, double sampleRate) noexcept {
    const auto h = svfLp(hz, cutoffHz, hba::dsp::kButterworthQ, sampleRate);
    return std::abs(h * h);
}
inline double lr4HighpassMag(double hz, double cutoffHz, double sampleRate) noexcept {
    const auto h = svfHp(hz, cutoffHz, hba::dsp::kButterworthQ, sampleRate);
    return std::abs(h * h);
}

// Dispersion 6-stage 100%-wet SVF allpass complex & continuous unwrapped phase response (0..-12*pi rad).
inline std::complex<double> disperseResponse(double hz, double filt1Hz, double disperse01, double width01, bool right,
                                             double sampleRate) noexcept {
    if (disperse01 <= 1.0e-5)
        return {1.0, 0.0};
    const double base = disperseBaseHz(filt1Hz);
    const double q = disperseStageQ(disperse01);
    std::complex<double> ap{1.0, 0.0};
    for (int s = 0; s < kDisperseStages; ++s)
        ap *= svfAllpass(hz, disperseStageHz(base, s, right, width01, disperse01, sampleRate), q, sampleRate);
    const double wet = disperseWetMix(disperse01);
    if (wet < 1.0)
        return std::complex<double>{1.0 - wet, 0.0} + wet * ap;
    return ap;
}

inline double dispersePhaseRad(double hz, double filt1Hz, double disperse01, double width01, bool right,
                               double sampleRate) noexcept {
    if (disperse01 <= 1.0e-5)
        return 0.0;
    const double wet = disperseWetMix(disperse01);
    if (wet < 1.0)
        return std::arg(disperseResponse(hz, filt1Hz, disperse01, width01, right, sampleRate));
    const double base = disperseBaseHz(filt1Hz);
    const double sr = std::max(sampleRate, 8000.0);
    const double k = 1.0 / std::max(disperseStageQ(disperse01), 1.0e-6);
    double total = 0.0;
    for (int s = 0; s < kDisperseStages; ++s) {
        const double fc = disperseStageHz(base, s, right, width01, disperse01, sr);
        const double r = bilinearRatio(hz, fc, sr);
        total -= 2.0 * std::atan2(k * r, 1.0 - r * r);
    }
    return total;
}

inline hba::dsp::ShaperModel toShaperModel(DriveType dt) noexcept HBA_NONBLOCKING {
    switch (dt) {
    case DriveType::tube:
        return hba::dsp::ShaperModel::tube;
    case DriveType::fold:
        return hba::dsp::ShaperModel::fold;
    case DriveType::buchla:
        return hba::dsp::ShaperModel::buchla;
    case DriveType::sine:
        return hba::dsp::ShaperModel::sine;
    case DriveType::clip:
        return hba::dsp::ShaperModel::clip;
    case DriveType::parabolic:
        return hba::dsp::ShaperModel::parabolic;
    case DriveType::asymSoft:
        return hba::dsp::ShaperModel::asymSoft;
    case DriveType::asymTube:
        return hba::dsp::ShaperModel::asymTube;
    case DriveType::wrap:
        return hba::dsp::ShaperModel::wrap;
    case DriveType::rectifier:
        return hba::dsp::ShaperModel::rectifier;
    case DriveType::bounce:
        return hba::dsp::ShaperModel::bounce;
    case DriveType::curry:
    case DriveType::chili:
    case DriveType::rateFollow:
        return hba::dsp::ShaperModel::asymTube;
    }
    return hba::dsp::ShaperModel::tube;
}

inline bool isSpiceDrive(DriveType dt) noexcept HBA_NONBLOCKING {
    return dt == DriveType::curry || dt == DriveType::chili;
}

// Static transfer curve matching the engine's shaper stage (excluding pre/post EQ & DC blocker memory).
inline double shaperTransfer(DriveType dt, double x, double drive01, double asym) noexcept {
    const double d = std::clamp(drive01, 0.0, 1.0);
    const double driveGain = 1.0 + std::pow(d, 1.45) * 14.0;
    const double driveMakeup = 1.0 / std::pow(driveGain, 0.42);
    const double asymBias = std::clamp(asym, -1.0, 1.0) * 0.45 * d;
    const double dBlend = std::clamp(d * 1.25, 0.0, 1.0);

    double wet = 0.0;
    if (dt == DriveType::rateFollow) {
        // Rate+Follow performs time-domain key-tracked S&H followed by DC-balanced soft tanh saturation
        const double rfScale = 1.0 + 1.8 * d;
        const double rfBias = asymBias * 0.3;
        wet = (std::tanh((x + rfBias) * rfScale) - std::tanh(rfBias * rfScale)) * 1.08;
    } else if (dt == DriveType::curry) {
        // SpiceOverdrive's curry model with no asym input, times 1.12.
        const double inGain = 1.0 + 7.5 * d * d + 1.5 * d;
        const double makeup = 1.0 / (1.0 + 0.55 * d);
        const double sat = hba::dsp::AsymMiddleShaper::eval(x * inGain * 0.85) * 1.45;
        const double dc0 = hba::dsp::AsymMiddleShaper::eval(0.0) * 1.45;
        wet = hba::dsp::softS1Limit((sat - dc0) * makeup, 1.8) * 1.12;
    } else if (dt == DriveType::chili) {
        // SpiceOverdrive's chili model (two-stage cascade) with no asym input, times 1.12.
        const double inGain = 1.0 + 7.5 * d * d + 1.5 * d;
        const double makeup = 1.0 / (1.0 + 0.55 * d);
        const double stg1 =
            (hba::dsp::AsymSoftShaper::eval(x * inGain * 0.82) - hba::dsp::AsymSoftShaper::eval(0.0)) * 1.95;
        const double stg2 = hba::dsp::HardClipShaper::eval(stg1 * (1.0 + 1.8 * d));
        wet = hba::dsp::softS1Limit(stg2 * (0.85 * makeup), 1.8) * 1.12;
    } else {
        const double u = x * driveGain + asymBias;
        const double u0 = asymBias;
        const auto m = toShaperModel(dt);
        // Subtract DC bias at x = 0 so static curve mirrors the DC-blocked audio transfer!
        wet = (hba::dsp::evalShaper(m, u) - hba::dsp::evalShaper(m, u0)) * driveMakeup * 1.18;
    }
    return x * (1.0 - dBlend) + wet * dBlend;
}

// Single-voice waveform over phase p in [0, 1) for the Core page preview.
inline double coreWaveformSample(CoreMode mode, double p, double tone01) noexcept {
    const double t = std::clamp(tone01, 0.0, 1.0);
    const double saw = 2.0 * p - 1.0;
    const double th = kTwoPi * p;
    switch (mode) {
    case CoreMode::analogReese: {
        const double warp = 0.42 * (1.0 - t);
        const double bentSaw = 2.0 * (p + warp / kTwoPi * std::sin(th)) - 1.0;
        const double saw2 = 2.0 * hba::dsp::frac(p + 0.37) - 1.0;
        const double octSaw = 2.0 * hba::dsp::frac(p * 2.0) - 1.0;
        const double body = std::sin(th);
        return (0.76 * bentSaw + 0.22 * (1.0 - 0.5 * t) * body + 0.28 * t * saw2 + 0.18 * t * octSaw) * 0.85;
    }
    case CoreMode::hyperSaw: {
        const double saw2 = 2.0 * hba::dsp::frac(p + 0.31) - 1.0;
        const double body = std::sin(th);
        return (0.78 * saw + 0.52 * t * saw2 + 0.20 * (1.0 - t) * body) * 0.85;
    }
    case CoreMode::pulseReese: {
        const double pw = std::clamp(0.50 - 0.36 * t, 0.09, 0.91);
        const double pulse = ((p < pw) ? 1.0 : -1.0) - (2.0 * pw - 1.0);
        return 0.62 * pulse + 0.38 * saw;
    }
    case CoreMode::softSync: {
        const double syncRatio = 1.6 + 7.5 * std::pow(t, 1.15);
        const double win = 0.5 - 0.5 * std::cos(th);
        const double a = (p - 0.5) * kTwoPi * syncRatio;
        const double formant = std::tanh((std::sin(a) + 0.45 * std::sin(2.0 * a)) * (1.4 + 1.1 * t));
        return (0.46 * saw + 0.74 * win * formant) * 0.90;
    }
    case CoreMode::hardSync: {
        const double syncRatio = 1.0 + 5.2 * std::pow(t, 1.25);
        const double syncSlave = 2.0 * hba::dsp::frac(p * syncRatio) - 1.0;
        return 0.38 * saw + 0.68 * syncSlave;
    }
    case CoreMode::tzfm: {
        const double fmIndex = 0.65 + 3.4 * t;
        const double w1 = std::clamp(1.0 - t * 2.0, 0.0, 1.0);
        const double w2 = 1.0 - std::abs(t * 2.0 - 1.0);
        const double w3 = std::clamp(t * 2.0 - 1.0, 0.0, 1.0);
        const double fb = 0.25 + 0.55 * t;
        // Fixed-point iteration solving m = F(th + fb * m) to match the engine's self-feedback modulator
        double m = 0.0;
        for (int it = 0; it < 4; ++it) {
            const double mTh = th + fb * m;
            const double s1 = std::sin(mTh);
            const double c1 = std::cos(mTh);
            const double s2 = 2.0 * s1 * c1;
            const double s3 = s1 * (3.0 - 4.0 * s1 * s1);
            m = 0.5 * (m + (w1 * s1 + w2 * s2 + w3 * s3));
        }
        return 0.28 * saw + 0.78 * std::sin(th + fmIndex * m);
    }
    case CoreMode::subFold: {
        const double foldDrive = 1.2 + 4.0 * t;
        const double baseWave = 0.78 * std::sin(th) + 0.22 * saw;
        const double folded =
            0.68 * hba::dsp::Buchla259Shaper::eval(baseWave * foldDrive) + 0.32 * std::sin(baseWave * foldDrive * 1.25);
        return 0.35 * std::sin(th) + 0.72 * folded;
    }
    case CoreMode::virusGrain: {
        const double f1 = 2.8 + 10.5 * std::pow(t, 1.2);
        const double f2 = f1 * 2.15;
        const double win = 0.5 - 0.5 * std::cos(th);
        const double c1 = std::sin(th * f1) + 0.40 * std::sin(2.0 * th * f1);
        const double c2 = std::sin(th * f2) + 0.30 * std::sin(2.0 * th * f2);
        const double fund = 0.38 * std::sin(th) + 0.24 * saw;
        return std::tanh((fund + win * (0.64 * c1 + 0.46 * c2)) * (1.1 + 0.45 * t));
    }
    }
    return saw;
}

// Exponential glide progress (0..1) of a one-pole smoother with time constant glideSec.
inline float glideProgress(float seconds, float glideSec) noexcept {
    if (glideSec <= 1.0e-4f)
        return 1.0f;
    return 1.0f - std::exp(-std::max(0.0f, seconds) / glideSec);
}

struct GrainSyncDiv {
    std::string_view label;
    double quarters; // duration in quarter notes (beats)
};

// Ordered fastest -> slowest so dragging LENGTH right lengthens grains in both Free and Sync modes.
inline constexpr std::array<GrainSyncDiv, 12> kGrainSyncDivs{{
    {"1/128", 1.0 / 32.0},
    {"1/64T", 1.0 / 24.0},
    {"1/64", 1.0 / 16.0},
    {"1/32T", 1.0 / 12.0},
    {"1/32", 1.0 / 8.0},
    {"1/16T", 1.0 / 6.0},
    {"1/16", 1.0 / 4.0},
    {"1/8T", 1.0 / 3.0},
    {"1/8", 1.0 / 2.0},
    {"1/4T", 2.0 / 3.0},
    {"1/4", 1.0},
    {"1/2", 2.0},
}};

inline constexpr double kGrainMinMs = static_cast<double>(spec(ParamId::grainLen).min);
inline constexpr double kGrainMaxMs = static_cast<double>(spec(ParamId::grainLen).max);

inline int grainSyncIndex(double lenMs) noexcept HBA_NONBLOCKING {
    const double clamped = std::clamp(lenMs, kGrainMinMs, kGrainMaxMs);
    const double u = std::clamp(std::log2(clamped / kGrainMinMs) / std::log2(kGrainMaxMs / kGrainMinMs), 0.0, 1.0);
    const int maxIdx = static_cast<int>(kGrainSyncDivs.size()) - 1;
    return std::clamp(static_cast<int>(std::lround(u * static_cast<double>(maxIdx))), 0, maxIdx);
}

inline float grainSyncParamMs(int idx) noexcept HBA_NONBLOCKING {
    const int maxIdx = static_cast<int>(kGrainSyncDivs.size()) - 1;
    const double u = static_cast<double>(std::clamp(idx, 0, maxIdx)) / static_cast<double>(maxIdx);
    return static_cast<float>(kGrainMinMs * std::pow(kGrainMaxMs / kGrainMinMs, u));
}

inline double grainDurationSec(double lenMs, bool sync, double bpm) noexcept HBA_NONBLOCKING {
    if (!sync)
        return std::clamp(lenMs, kGrainMinMs, kGrainMaxMs) * 0.001;
    const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
    const int idx = grainSyncIndex(lenMs);
    const double sec = kGrainSyncDivs[static_cast<std::size_t>(idx)].quarters * (60.0 / safeBpm);
    return std::clamp(sec, 0.006, 1.2);
}

// The part of a print a loop plays, in samples.
struct LoopWindow {
    double start = 0.0;
    double length = 0.0;
};

inline LoopWindow loopWindow(double totalLen, double pos01, double span01) noexcept HBA_NONBLOCKING {
    const double length =
        std::min(totalLen, std::max(std::min(256.0, totalLen), totalLen * std::clamp(span01, 0.05, 1.0)));
    return {std::clamp(pos01, 0.0, 1.0) * std::max(0.0, totalLen - length), length};
}

// The part of a print Freeze reads its grains from, in samples.
struct FreezeWindow {
    double maxPos = 1.0;
    double refFootprint = 1.0;
    double maxOrigin = 0.0;
    double originBase = 0.0;
    double scanLo = 0.0;
    double scanLen = 0.0;
};

inline FreezeWindow freezeWindow(double totalLen, double slotSr, double pos01, double span01,
                                 double durationSec) noexcept HBA_NONBLOCKING {
    FreezeWindow fw;
    fw.maxPos = std::max(1.0, totalLen - 2.0);
    fw.refFootprint = std::min(fw.maxPos * 0.85, durationSec * slotSr);
    fw.maxOrigin = std::max(0.0, fw.maxPos - fw.refFootprint);
    fw.originBase = std::clamp(pos01, 0.0, 1.0) * fw.maxOrigin;
    const double traverseLen =
        std::max(64.0, std::min(std::max(64.0, fw.maxPos), totalLen * std::clamp(span01, 0.05, 1.0)));
    fw.scanLen = std::min(fw.maxOrigin, traverseLen);
    fw.scanLo = (fw.originBase + fw.scanLen <= fw.maxOrigin) ? fw.originBase : std::max(0.0, fw.maxOrigin - fw.scanLen);
    return fw;
}

// What of a print the Strata plays, as shares of its length: the loop, the stretch a scanning Freeze crosses, or one
// grain at `origin` where it stands still.
struct StrataRegion {
    float start = 0.0f;
    float end = 1.0f;
};

inline StrataRegion strataRegion(const LoopWindow& loop, double totalLen) noexcept HBA_NONBLOCKING {
    return {static_cast<float>(loop.start / totalLen),
            static_cast<float>(std::min(1.0, (loop.start + loop.length) / totalLen))};
}

inline StrataRegion strataRegion(const FreezeWindow& fw, double totalLen, double stretch,
                                 double origin) noexcept HBA_NONBLOCKING {
    const bool scans = std::abs(stretch) > 1.0e-4;
    const double start = scans ? fw.scanLo : origin;
    return {static_cast<float>(start / totalLen),
            static_cast<float>(std::min(1.0, (start + (scans ? fw.scanLen : 0.0) + fw.refFootprint) / totalLen))};
}

inline StrataRegion strataRegion(const Params& p, double totalLen, double slotSr, double bpm) noexcept {
    const double pos = p[ParamId::strataPos], span = p[ParamId::strataSpan];
    if (p.choice(ParamId::strataDir) != static_cast<int>(StrataDir::freeze))
        return strataRegion(loopWindow(totalLen, pos, span), totalLen);
    const auto fw = freezeWindow(totalLen, slotSr, pos, span,
                                 grainDurationSec(p[ParamId::grainLen], p.on(ParamId::grainSync), bpm));
    return strataRegion(fw, totalLen, p[ParamId::grainStretch], fw.originBase);
}

// Click-free C1-continuous grain window:
//   shape = 0.0: Pluck / Glitch spike (10% quarter-sine attack, punchy curved decay, peak = 1.0)
//   shape = 0.5: Exact equal-power Sine window sin(pi * u) (zero AM ripple at 2x overlap)
//   shape = 1.0: Flat-top Tukey plate (12% quarter-sine ramps, 76% unity body for punchy stretch)
// Strictly w(0) = w(1) = 0, peak = 1.0 for every shape in [0, 1].
inline double grainWindow(double u, double shape01) noexcept HBA_NONBLOCKING {
    const double x = std::clamp(u, 0.0, 1.0);
    if (x <= 0.0 || x >= 1.0)
        return 0.0;
    const double s = std::clamp(shape01, 0.0, 1.0);
    if (s >= 0.5) {
        const double t = (s - 0.5) * 2.0;
        const double alpha = 0.5 - 0.38 * t; // 0.50 (Sine) -> 0.12 (Tukey)
        if (x < alpha)
            return std::sin((kPi * 0.5) * (x / alpha));
        if (x > 1.0 - alpha)
            return std::sin((kPi * 0.5) * ((1.0 - x) / alpha));
        return 1.0;
    }
    const double t = s * 2.0;
    const double a = 0.10 + 0.40 * t; // 0.10 (Pluck) -> 0.50 (Sine)
    if (x < a)
        return std::sin((kPi * 0.5) * (x / a));
    const double d = (x - a) / (1.0 - a);
    const double p = 1.35 * (1.0 - t); // 1.35 -> 0.0
    const double cosPart = std::cos((kPi * 0.5) * d);
    return p > 1.0e-5 ? (cosPart * std::pow(std::max(0.0, 1.0 - d), p)) : cosPart;
}

inline double toDb(double gain) noexcept { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

} // namespace ln::law
