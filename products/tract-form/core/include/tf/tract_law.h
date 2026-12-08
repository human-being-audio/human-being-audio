// SPDX-License-Identifier: AGPL-3.0-or-later
// The tract as one law with two readers: the engine runs it (engine/src/tract.h) and the Tract page draws it
// (ui/src/graph_curves.cpp); tests/engine/PictureTruthTests.cpp holds the two together.
//
// Five parallel band-passes with alternating sign, one bank per channel, at the oversampled rate fo. Formant
// frequency, bandwidth and gain come from tf::kVowels and are interpolated in the log domain between two
// vowels. Each vowel has a loudness constant `comp` chosen so that broadband noise has the same RMS through
// every vowel; it is computed from the actual digital response (computeVowelCompDb). At Tract amount t the
// channel plays
//   (1 - t) x + t comp sum_i sign_i gain_i k_i s / (s^2 + k_i s + 1),  k_i = bandwidth_i / Hz_i,
// each band a TPT state-variable band-pass, bilinear at fo with its centre pre-warped.
#pragma once

#include "tf/fseq_data.h"
#include "tf/params.h"
#include "tf/vowels.h"

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace tf {

inline constexpr int kVowelCount = static_cast<int>(kVowels.size());
inline constexpr std::array<double, kFormantCount> kFormantSign{1.0, -1.0, 1.0, -1.0, 1.0};

// RMS gain of the tract at tract = 1 for white noise band-limited to 20 kHz.
// Calibrated at -5.5 dB alongside the re-voiced present upper-formant vowel gains so engaging Tract
// preserves crisp mid/high energy without over-driving the growl clipper on hot patches.
inline constexpr double kTractNoiseGainDb = -5.5;

// Highest formant frequency, relative to the (oversampled) sample rate.
inline constexpr double kMaxFormantRatio = 0.45;

struct FormantTargets {
    std::array<double, kFormantCount> logHz{};
    std::array<double, kFormantCount> logBandwidth{};
    std::array<double, kFormantCount> gainDb{};
    double compDb = 0.0;
};

inline double clampFormantHz(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::min(hz, kMaxFormantRatio * sampleRate);
}

inline FormantTargets vowelTargets(int vowel) {
    const auto& v = kVowels[static_cast<std::size_t>(std::clamp(vowel, 0, kVowelCount - 1))];
    FormantTargets t;
    for (std::size_t i = 0; i < kFormantCount; ++i) {
        t.logHz[i] = std::log(static_cast<double>(v.hz[i]));
        t.logBandwidth[i] = std::log(static_cast<double>(v.bandwidthHz[i]));
        t.gainDb[i] = v.gainDb[i];
    }
    return t;
}

// Per-vowel loudness constants in dB for a bank running at `sampleRate`.
// Allocation-free; precomputes per-formant digital response constants once per vowel. It sums 20 000
// frequencies per vowel: work it out once per rate.
inline std::array<double, kVowelCount> computeVowelCompDb(double sampleRate) {
    std::array<double, kVowelCount> comp{};
    for (int v = 0; v < kVowelCount; ++v) {
        const auto t = vowelTargets(v);
        std::array<double, kFormantCount> g{};
        std::array<double, kFormantCount> k{};
        std::array<double, kFormantCount> signedGain{};
        for (std::size_t i = 0; i < kFormantCount; ++i) {
            const double f = clampFormantHz(std::exp(t.logHz[i]), sampleRate);
            const double bw = std::exp(t.logBandwidth[i]);
            g[i] = std::tan(hba::dsp::kPi * f / sampleRate);
            k[i] = bw / f;
            signedGain[i] = kFormantSign[i] * hba::dsp::dbToGain(t.gainDb[i]);
        }
        double power = 0.0;
        int count = 0;
        const double hiHz = std::min(20000.0, 0.45 * sampleRate);
        for (double hz = 20.0; hz <= hiHz; hz += 1.0, ++count) {
            std::complex<double> sum{0.0, 0.0};
            const double w = std::tan(hba::dsp::kPi * hz / sampleRate);
            for (std::size_t i = 0; i < kFormantCount; ++i) {
                const double omega = w / g[i];
                const std::complex<double> s{0.0, omega};
                const std::complex<double> h = k[i] * s / (s * s + k[i] * s + 1.0);
                sum += signedGain[i] * h;
            }
            power += std::norm(sum);
        }
        power /= count;
        comp[static_cast<std::size_t>(v)] = kTractNoiseGainDb - 10.0 * std::log10(power);
    }
    return comp;
}

inline double fseqBandwidthHz(double hz) noexcept HBA_NONBLOCKING {
    return std::clamp(0.085 * hz + 25.0, 45.0, 260.0);
}

// Per-FSeq-track loudness constants in dB at `sampleRate`, averaged across eight representative
// keyframes per track so every FSeq track matches Vowel mode's calibrated loudness.
inline std::array<double, kFseqCount> computeFseqCompDb(double sampleRate) {
    std::array<double, kFseqCount> comp{};
    constexpr std::array<int, 8> kSampleFrames{0, 4, 9, 13, 18, 22, 27, 31};
    for (int t = 0; t < kFseqCount; ++t) {
        const auto& track = kFseqTracks[static_cast<std::size_t>(t)];
        double trackPower = 0.0;
        for (const int idx : kSampleFrames) {
            const auto& fr = track[static_cast<std::size_t>(idx)];
            std::array<double, kFormantCount> g{};
            std::array<double, kFormantCount> k{};
            std::array<double, kFormantCount> signedGain{};
            for (std::size_t i = 0; i < kFormantCount; ++i) {
                const double f = clampFormantHz(static_cast<double>(fr.hz[i]), sampleRate);
                const double bw = fseqBandwidthHz(f);
                g[i] = std::tan(hba::dsp::kPi * f / sampleRate);
                k[i] = bw / f;
                signedGain[i] = kFormantSign[i] * hba::dsp::dbToGain(fr.gainDb[i]);
            }
            double power = 0.0;
            int count = 0;
            const double hiHz = std::min(20000.0, 0.45 * sampleRate);
            for (double hz = 20.0; hz <= hiHz; hz += 2.0, ++count) {
                std::complex<double> sum{0.0, 0.0};
                const double w = std::tan(hba::dsp::kPi * hz / sampleRate);
                for (std::size_t i = 0; i < kFormantCount; ++i) {
                    const double omega = w / g[i];
                    const std::complex<double> s{0.0, omega};
                    const std::complex<double> h = k[i] * s / (s * s + k[i] * s + 1.0);
                    sum += signedGain[i] * h;
                }
                power += std::norm(sum);
            }
            trackPower += power / static_cast<double>(count);
        }
        trackPower /= static_cast<double>(kSampleFrames.size());
        comp[static_cast<std::size_t>(t)] = kTractNoiseGainDb - 10.0 * std::log10(std::max(trackPower, 1.0e-12));
    }
    return comp;
}

// Formants between vowel a (morph 0) and vowel b (morph 1), log-domain interpolation,
// with optional formant pitch shift (semitones) and Q focus (0 = broad, 0.5 = natural, 1 = focused).
inline FormantTargets mixVowels(int a, int b, double morph, double shiftSt, double qAmt,
                                const std::array<double, kVowelCount>& compDb) noexcept HBA_NONBLOCKING {
    const auto& va = kVowels[static_cast<std::size_t>(std::clamp(a, 0, kVowelCount - 1))];
    const auto& vb = kVowels[static_cast<std::size_t>(std::clamp(b, 0, kVowelCount - 1))];
    const double m = std::clamp(morph, 0.0, 1.0);
    const double logShift = std::clamp(shiftSt, -24.0, 24.0) * (0.6931471805599453 / 12.0);
    const double qNorm = std::clamp(qAmt, 0.0, 1.0);
    // qNorm = 0.5 -> 1.0x natural bandwidth; 0.0 -> 2.38x broad; 1.0 -> 0.42x razor-focused.
    const double logBwScale = std::log(0.42) * (qNorm - 0.5) * 2.0;
    // Slight level trim as formants sharpen so loudness stays calibrated across Q.
    const double qCompDb = -3.0 * (qNorm - 0.5);
    FormantTargets t;
    for (std::size_t i = 0; i < kFormantCount; ++i) {
        const double baseLogHz =
            (1.0 - m) * std::log(static_cast<double>(va.hz[i])) + m * std::log(static_cast<double>(vb.hz[i]));
        const double shiftedLogHz = std::clamp(baseLogHz + logShift, std::log(60.0), std::log(18000.0));
        const double baseLogBw = (1.0 - m) * std::log(static_cast<double>(va.bandwidthHz[i])) +
                                 m * std::log(static_cast<double>(vb.bandwidthHz[i]));
        // Bandwidth scales proportionally with formant frequency shift (constant Q under shift)
        // and then by qAmt focus.
        const double minLogBw = shiftedLogHz + std::log(0.03);
        const double maxLogBw = shiftedLogHz + std::log(1.2);
        t.logHz[i] = shiftedLogHz;
        t.logBandwidth[i] = std::clamp(baseLogBw + logShift + logBwScale, minLogBw, maxLogBw);
        t.gainDb[i] = (1.0 - m) * va.gainDb[i] + m * vb.gainDb[i];
    }
    t.compDb = (1.0 - m) * compDb[static_cast<std::size_t>(std::clamp(a, 0, kVowelCount - 1))] +
               m * compDb[static_cast<std::size_t>(std::clamp(b, 0, kVowelCount - 1))] + qCompDb;
    return t;
}

// Formants for either classic two-vowel morphing or one of the seven FSeq trajectories scrubbed
// by `morph` (0..1), with formant pitch shift, Q focus, and optional unvoiced breath target.
inline FormantTargets mixFormants(TractMode mode, int vowelA, int vowelB, double morph, double shiftSt, double qAmt,
                                  const std::array<double, kVowelCount>& vowelComp,
                                  const std::array<double, kFseqCount>& fseqComp, double* outUnvHz = nullptr,
                                  double* outUnvAmt = nullptr) noexcept HBA_NONBLOCKING {
    if (mode == TractMode::vowel) {
        const auto t = mixVowels(vowelA, vowelB, morph, shiftSt, qAmt, vowelComp);
        if (outUnvHz != nullptr)
            *outUnvHz = std::clamp(std::exp(t.logHz[2]) * 1.15, 1000.0, 9000.0);
        if (outUnvAmt != nullptr)
            *outUnvAmt = 0.35;
        return t;
    }

    const int trackIdx = std::clamp(static_cast<int>(mode) - 1, 0, kFseqCount - 1);
    const auto& track = kFseqTracks[static_cast<std::size_t>(trackIdx)];
    const double m = std::clamp(morph, 0.0, 1.0);
    const double pos = m * static_cast<double>(kFseqFrames - 1);
    const int i0 = std::min(static_cast<int>(std::floor(pos)), kFseqFrames - 2);
    const int i1 = i0 + 1;
    const double frac = pos - static_cast<double>(i0);
    const auto& f0 = track[static_cast<std::size_t>(i0)];
    const auto& f1 = track[static_cast<std::size_t>(i1)];

    const double logShift = std::clamp(shiftSt, -24.0, 24.0) * (0.6931471805599453 / 12.0);
    const double qNorm = std::clamp(qAmt, 0.0, 1.0);
    const double logBwScale = std::log(0.42) * (qNorm - 0.5) * 2.0;
    const double qCompDb = -3.0 * (qNorm - 0.5);

    FormantTargets t;
    for (std::size_t i = 0; i < kFormantCount; ++i) {
        const double hz0 = static_cast<double>(f0.hz[i]);
        const double hz1 = static_cast<double>(f1.hz[i]);
        const double baseLogHz = (1.0 - frac) * std::log(hz0) + frac * std::log(hz1);
        const double shiftedLogHz = std::clamp(baseLogHz + logShift, std::log(60.0), std::log(18000.0));
        const double baseLogBw =
            (1.0 - frac) * std::log(fseqBandwidthHz(hz0)) + frac * std::log(fseqBandwidthHz(hz1));
        const double minLogBw = shiftedLogHz + std::log(0.03);
        const double maxLogBw = shiftedLogHz + std::log(1.2);
        t.logHz[i] = shiftedLogHz;
        t.logBandwidth[i] = std::clamp(baseLogBw + logShift + logBwScale, minLogBw, maxLogBw);
        t.gainDb[i] = (1.0 - frac) * f0.gainDb[i] + frac * f1.gainDb[i];
    }
    t.compDb = fseqComp[static_cast<std::size_t>(trackIdx)] + qCompDb;
    if (outUnvHz != nullptr) {
        const double logU =
            (1.0 - frac) * std::log(static_cast<double>(f0.unvoicedHz)) + frac * std::log(static_cast<double>(f1.unvoicedHz));
        *outUnvHz = std::clamp(std::exp(logU + logShift), 800.0, 12000.0);
    }
    if (outUnvAmt != nullptr) {
        const double rawU = (1.0 - frac) * f0.unvoicedAmt + frac * f1.unvoicedAmt;
        *outUnvAmt = std::clamp(0.22 + 1.6 * rawU, 0.22, 1.0);
    }
    return t;
}

// One band's coefficients at `sampleRate`: its pre-warped centre g, its damping k = bandwidth / Hz and
// its signed gain.
struct FormantBand {
    double g = 0.0, k = 1.0, gain = 0.0;
};
inline FormantBand formantBand(const FormantTargets& t, std::size_t i, double sampleRate) noexcept HBA_NONBLOCKING {
    const double f = clampFormantHz(std::exp(t.logHz[i]), sampleRate);
    const double bw = std::exp(t.logBandwidth[i]);
    return {hba::dsp::SvfCoefs::prewarp(f, sampleRate), bw / f, kFormantSign[i] * hba::dsp::dbToGain(t.gainDb[i])};
}

// The tract as played at Tract amount `amount`, and what it does at a frequency.
struct TractLaw {
    std::array<FormantBand, kFormantCount> band{};
    double comp = 1.0, amount = 0.0, osRate = 192000.0;

    std::complex<double> responseAt(double f) const noexcept {
        const double t = std::tan(hba::dsp::kPi * std::min(f, 0.4999 * osRate) / osRate);
        std::complex<double> sum{};
        for (const auto& b : band) {
            const std::complex<double> s{0.0, t / b.g};
            sum += b.gain * (b.k * s / (s * s + b.k * s + 1.0));
        }
        return (1.0 - amount) + amount * comp * sum;
    }
    double responseDbAt(double f) const noexcept {
        return 20.0 * std::log10(std::max(std::abs(responseAt(f)), 1.0e-12));
    }
};

inline TractLaw tractLaw(const FormantTargets& t, double amount, double osRate) noexcept {
    TractLaw law;
    for (std::size_t i = 0; i < kFormantCount; ++i)
        law.band[i] = formantBand(t, i, osRate);
    law.comp = hba::dsp::dbToGain(t.compDb);
    law.amount = amount;
    law.osRate = osRate;
    return law;
}

} // namespace tf
