// SPDX-License-Identifier: AGPL-3.0-or-later
// Exact analytical DSP transfer & curve laws shared by Lineage's engine, studio kit graphs,
// and empirical probe truth tests (precision.md: one formula, two readers).
#pragma once

#include "ln/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace ln::law {

inline constexpr double kPi = hba::dsp::kPi;
inline constexpr double kTwoPi = hba::dsp::kTwoPi;

inline constexpr int kDisperseStages = 6;
inline constexpr int kPhaserStages = 6; // Upgraded to 12-pole (6 x 2nd-order allpass pairs)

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

inline double bilinearRatio(double hz, double cutoff, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double nyq = 0.499999 * sr;
    const double fc = std::clamp(cutoff, 1.0e-3, 0.49 * sr);
    return std::tan(kPi * std::min(hz, nyq) / sr) / std::tan(kPi * fc / sr);
}

inline std::complex<double> svfLp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return 1.0 / (s * s + k * s + 1.0);
}

inline std::complex<double> svfHp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfBp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (k * s) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfNotch(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s + 1.0) / (s * s + k * s + 1.0);
}

// Single 1st-order allpass matching hba::dsp::AllpassPair: (-c + z^-1) / (1 - c z^-1), c = clamp((1 - t)/(1 + t))
inline std::complex<double> allpass1(double hz, double cutoff, double sr) noexcept {
    const double maxHz = 0.46 * sr;
    const double safeFc = std::clamp(cutoff, std::min(20.0, maxHz), maxHz);
    const double t = std::tan(kPi * safeFc / sr);
    const double c = std::clamp((1.0 - t) / (1.0 + t), -0.985, 0.995);
    const double w = kTwoPi * hz / sr;
    const std::complex<double> zInv = std::polar(1.0, -w);
    return (-c + zInv) / (1.0 - c * zInv);
}

inline std::complex<double> allpassPair(double hz, double cutoff, double sr) noexcept {
    const auto h = allpass1(hz, cutoff, sr);
    return h * h;
}

// Filter 1 parameters shared between engine and plots.
inline double filt1Q(double res01) noexcept HBA_NONBLOCKING {
    return 0.65 + std::pow(std::clamp(res01, 0.0, 1.0), 1.55) * 9.5;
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
    return 1.0 + 0.14 * std::clamp(width01, 0.0, 1.0);
}

inline double disperseBaseHz(double filt1Hz) noexcept HBA_NONBLOCKING {
    return std::clamp(filt1Hz * 0.65, 90.0, 2800.0);
}

inline double disperseStageHz(double baseHz, int stage, bool right, double width01) noexcept HBA_NONBLOCKING {
    const double hz = baseHz * (0.75 + 0.12 * static_cast<double>(stage));
    return right ? hz * (1.0 + 0.04 * std::clamp(width01, 0.0, 1.0)) : hz;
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
        const auto h = svfLp(hz, fc, q, sr);
        return (1.15 * 0.92) * h * h;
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
        const double safeHz = std::clamp(cutoffHz, 24.0, std::min(8000.0, 0.35 * sr));
        const double d = std::max(2.0, sr / safeHz);
        const double w = kTwoPi * hz / sr;
        const std::complex<double> zInv = std::polar(1.0, -w);
        const double dFloor = std::floor(d);
        const double frac = d - dFloor;
        const std::complex<double> zDel = std::polar(1.0 - frac, -w * dFloor) + std::polar(frac, -w * (dFloor + 1.0));
        const std::complex<double> hLp = 0.35 / (1.0 - 0.65 * zInv);
        const double fb = std::clamp(0.15 + 0.78 * r, 0.0, 0.93);
        const auto loop = 1.0 / (1.0 - fb * hLp * zDel);
        return ((1.0 + 0.85 * zDel * loop) / (1.0 + 0.75 * fb));
    }
    case Filt1Mode::freqShift:
        return {1.0, 0.0};
    }
    return {1.0, 0.0};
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
        return 0.55 + 0.55 * wet;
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

// Dispersion 6-stage allpass phase response in degrees (unwrapped-friendly) & group delay in ms.
inline std::complex<double> disperseResponse(double hz, double filt1Hz, double disperse01, double width01, bool right,
                                             double sampleRate) noexcept {
    const double base = disperseBaseHz(filt1Hz);
    std::complex<double> ap{1.0, 0.0};
    for (int s = 0; s < kDisperseStages; ++s)
        ap *= allpassPair(hz, disperseStageHz(base, s, right, width01), sampleRate);
    const double wet = std::clamp(disperse01, 0.0, 1.0);
    return (1.0 - wet) + wet * ap;
}

inline double dispersePhaseRad(double hz, double filt1Hz, double width01, bool right, double sampleRate) noexcept {
    const double base = disperseBaseHz(filt1Hz);
    const double sr = std::max(sampleRate, 8000.0);
    const double w = kTwoPi * hz / sr;
    double total = 0.0;
    for (int s = 0; s < kDisperseStages; ++s) {
        const double maxHz = 0.46 * sr;
        const double fc = std::clamp(disperseStageHz(base, s, right, width01), std::min(20.0, maxHz), maxHz);
        const double t = std::tan(kPi * fc / sr);
        const double c = std::clamp((1.0 - t) / (1.0 + t), -0.985, 0.995);
        const std::complex<double> zInv = std::polar(1.0, -w);
        double ph = std::arg((-c + zInv) / (1.0 - c * zInv));
        if (ph > 0.0)
            ph -= kTwoPi;
        total += 2.0 * ph;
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
        // Matches hba::dsp::SpiceOverdrive::process(SpiceModel::curry) * 1.12 (no asym input)
        const double inGain = 1.0 + 7.5 * d * d + 1.5 * d;
        const double makeup = 1.0 / (1.0 + 0.55 * d);
        const double sat = hba::dsp::AsymMiddleShaper::eval(x * inGain * 0.85) * 1.45;
        const double dc0 = hba::dsp::AsymMiddleShaper::eval(0.0) * 1.45;
        wet = hba::dsp::softS1Limit((sat - dc0) * makeup, 1.8) * 1.12;
    } else if (dt == DriveType::chili) {
        // Matches hba::dsp::SpiceOverdrive::process(SpiceModel::chili) * 1.12 (2-stage cascade, no asym)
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
    const double tri = 1.0 - 4.0 * std::abs(p - 0.5);
    switch (mode) {
    case CoreMode::analogReese: {
        const double octSaw = 2.0 * hba::dsp::frac(p * 2.0) - 1.0;
        return (1.0 - 0.45 * t) * (0.72 * saw + 0.28 * tri) + 0.45 * t * (0.75 * saw + 0.25 * octSaw);
    }
    case CoreMode::hyperSaw: {
        const double pw = std::clamp(0.50 - 0.34 * t, 0.10, 0.90);
        const double pulse = (p < pw) ? 1.0 : -1.0;
        return saw * (1.0 - 0.45 * t) + pulse * (0.45 * t);
    }
    case CoreMode::pulseReese: {
        const double pw = std::clamp(0.50 - 0.38 * t, 0.07, 0.93);
        const double pulse = (p < pw) ? 1.0 : -1.0;
        return 0.70 * pulse + 0.30 * saw;
    }
    case CoreMode::softSync: {
        const double syncRatio = 1.0 + 6.8 * std::pow(t, 1.35);
        const double sp = p * syncRatio;
        const double foldIdx = std::floor(sp);
        const double f = sp - foldIdx;
        const double triS = (static_cast<int>(foldIdx) & 1) ? (1.0 - 2.0 * f) : (2.0 * f - 1.0);
        return 0.74 * std::tanh(triS * (2.1 + 1.6 * t)) + 0.26 * std::sin(kPi * triS * (1.0 + 0.85 * t));
    }
    case CoreMode::hardSync: {
        const double syncRatio = 1.0 + 6.8 * std::pow(t, 1.35);
        return 2.0 * hba::dsp::frac(p * syncRatio) - 1.0;
    }
    case CoreMode::tzfm: {
        const double fmIndex = t * 4.5;
        const double w1 = std::clamp(1.0 - t * 2.0, 0.0, 1.0);
        const double w2 = 1.0 - std::abs(t * 2.0 - 1.0);
        const double w3 = std::clamp(t * 2.0 - 1.0, 0.0, 1.0);
        const double mod =
            w1 * std::sin(kTwoPi * p) + w2 * std::sin(kTwoPi * 2.0 * p) + w3 * std::sin(kTwoPi * 3.0 * p);
        return std::sin(kTwoPi * p + fmIndex * mod);
    }
    case CoreMode::subFold: {
        const double foldDrive = 1.0 + t * 5.2;
        const double baseWave = 0.72 * std::sin(kTwoPi * p) + 0.28 * tri;
        return 0.65 * hba::dsp::Buchla259Shaper::eval(baseWave * foldDrive) +
               0.35 * std::sin(baseWave * foldDrive * 1.4);
    }
    case CoreMode::virusGrain: {
        // Virus TI Grain Complex: Hann-windowed formant pulsar wave (harmonic carrier inside master phase window)
        const double formantRatio = 1.5 + 9.5 * std::pow(t, 1.35);
        const double win = 0.5 - 0.5 * std::cos(kTwoPi * p);
        const double carrier = std::sin(kTwoPi * p * formantRatio);
        const double fund = std::sin(kTwoPi * p);
        return std::tanh((0.38 * fund + 0.88 * win * carrier) * (1.1 + 0.65 * t));
    }
    }
    return saw;
}

// Exponential glide progress (0..1) matching Engine's one-pole pitch smoother smNoteMidi.
inline float glideProgress(float seconds, float glideSec) noexcept {
    if (glideSec <= 1.0e-4f)
        return 1.0f;
    return 1.0f - std::exp(-std::max(0.0f, seconds) / glideSec);
}

// ---- Granular Freeze laws (shared by engine, UI waveform/window inset, and truth tests) ----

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
    const double safeBpm = std::clamp(bpm, 20.0, 400.0);
    const int idx = grainSyncIndex(lenMs);
    const double sec = kGrainSyncDivs[static_cast<std::size_t>(idx)].quarters * (60.0 / safeBpm);
    return std::clamp(sec, 0.006, 1.2);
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

// Analytical RMS energy E_w = integral_0^1 w(u)^2 du for level-stable overlap normalization (< 0.01 dB error).
inline double grainWindowEnergy(double shape01) noexcept HBA_NONBLOCKING {
    const double s = std::clamp(shape01, 0.0, 1.0);
    if (s >= 0.5) {
        const double alpha = 0.5 - 0.38 * ((s - 0.5) * 2.0);
        return 1.0 - alpha; // Exact integral for symmetric quarter-sine Tukey window
    }
    const double t = s * 2.0;
    return 0.25608 + 0.22300 * t + 0.02092 * t * t;
}

// Analytical mean M_w = integral_0^1 w(u) du for coherent WSOLA overlap normalization (< 0.01 dB error).
inline double grainWindowMean(double shape01) noexcept HBA_NONBLOCKING {
    const double s = std::clamp(shape01, 0.0, 1.0);
    if (s >= 0.5) {
        const double alpha = 0.5 - 0.38 * ((s - 0.5) * 2.0);
        return 1.0 - 2.0 * alpha * (1.0 - 2.0 / kPi);
    }
    const double t = s * 2.0;
    return 0.38632 + 0.25640 * t - 0.00610 * t * t;
}

inline double toDb(double gain) noexcept { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

} // namespace ln::law
