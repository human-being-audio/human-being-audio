// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One source of truth shared by Lumenverb's DSP engine, editor pictures, and sine-probe truth tests:
// played-parameter application, Dark Velvet Noise contour and boxcar pulse width, tempo-synced window/pre-delay,
// four 8-line Kronecker FDN geometries, Jot exact 1st-order multiband absorption shelf, equal-power mix law,
// decorrelated shimmer ratios, nonlinear drive transfer, and exact bilinear wet Tone response.
#pragma once

#include "ap/modulation.h"
#include "ap/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/scattering.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

namespace ap {

inline constexpr int kFdnLines = 8;
inline constexpr std::size_t kDvnPulseCount = 128;

// Four calibrated 8-line FDN delay geometries in ms:
//   Chamber   : mutually coprime natural room/hall (29..91 ms)
//   Plate     : dense tight studio EMT-style build (13..43 ms)
//   Cathedral : cavernous wide spacing for majestic bloom (47..149 ms)
//   Harmonic  : just-intonation chord ratios (1 : 9/8 : 5/4 : 3/2 : 2 : 9/4 : 5/2 : 3) for pitched resonance
inline constexpr std::array<std::array<double, kFdnLines>, 4> kFdnGeometriesMs{{
    {29.31, 34.73, 41.17, 48.89, 57.41, 67.33, 78.79, 91.61},
    {13.07, 15.83, 19.13, 22.97, 27.11, 31.81, 37.27, 43.39},
    {47.21, 56.47, 67.33, 79.93, 94.19, 110.57, 128.93, 149.23},
    {24.00, 27.00, 30.00, 36.00, 48.00, 54.00, 60.00, 72.00},
}};

inline constexpr std::array<double, kFdnLines> kFdnBaseMs = kFdnGeometriesMs[0];

constexpr const std::array<double, kFdnLines>& fdnGeometryMs(FdnGeometry g) noexcept HBA_NONBLOCKING {
    return kFdnGeometriesMs[std::min<std::size_t>(static_cast<std::size_t>(g), kFdnGeometriesMs.size() - 1u)];
}

inline constexpr std::array<double, 9> kDvnBeatQuarters{0.25, 0.375, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0, 8.0};
inline constexpr std::array<double, 8> kPreDelayBeatQuarters{0.0625, 0.125, 0.1875, 0.25, 0.375, 0.5, 0.75, 1.0};

// Golden-ratio prefix-stratified stereo-decorrelated Dark Velvet Noise pulse table.
inline constexpr auto kDvnTable = hba::dsp::makeDvnTable<kDvnPulseCount>(0x517cc1b7u);

// Apply all modulation sums to `set` and hold every parameter to its valid range.
inline Params playedParams(const Params& set, const Matrix::Sums& sums) noexcept HBA_NONBLOCKING {
    return Matrix::apply(set, sums);
}

// Effective DVN suction window in ms (honors Window Sync to host BPM when enabled).
inline double effectiveDvnLengthMs(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
    if (!p.flag(ParamId::dvnSync))
        return static_cast<double>(p[ParamId::dvnLength]);
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 20.0, 400.0) : 172.0;
    const auto idx = static_cast<std::size_t>(std::clamp(p.choice(ParamId::dvnBeats), 0, 8));
    return std::clamp(kDvnBeatQuarters[idx] * (60000.0 / safeBpm), 40.0, 2000.0);
}

// Effective Pre-Delay in ms (honors Pre-Delay Sync to host BPM when enabled).
inline double effectivePreDelayMs(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
    if (!p.flag(ParamId::preDelaySync))
        return static_cast<double>(p[ParamId::preDelay]);
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 20.0, 400.0) : 172.0;
    const auto idx = static_cast<std::size_t>(std::clamp(p.choice(ParamId::preDelayBeats), 0, 7));
    return std::clamp(kPreDelayBeatQuarters[idx] * (60000.0 / safeBpm), 0.0, 250.0);
}

// DVN boxcar width in samples: 1.0 at darkness=0 (flat spectrum) to 22*(sr/48k) at darkness=1
// (~1.09 kHz first spectral null, rate-independent across 44.1..192 kHz).
inline double dvnPulseWidthSamples(double darkness, double sampleRate) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(darkness) ? std::clamp(darkness, 0.0, 1.0) : 0.0;
    const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
    const double maxWidth = 22.0 * (sr / 48000.0);
    return 1.0 + (maxWidth - 1.0) * d * d;
}

// Number of active DVN pulses smoothly mapped from density [0..1] across [8..kDvnPulseCount].
inline double dvnActivePulses(double density) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(density) ? std::clamp(density, 0.0, 1.0) : 0.65;
    return 8.0 + d * static_cast<double>(kDvnPulseCount - 8u);
}

// DVN temporal envelope gain at normalized position u in [0, 1] for `shape` in [-1, 1].
inline double dvnContour(double u, double shape) noexcept HBA_NONBLOCKING {
    return hba::dsp::nonExponentialContour(u, shape);
}

// Equal-power chamber balance: -1 = pure DVN, 0 = balanced DVN + FDN, +1 = pure FDN.
inline std::pair<double, double> chamberGains(double balance) noexcept HBA_NONBLOCKING {
    const double b = std::isfinite(balance) ? std::clamp(balance, -1.0, 1.0) : 0.0;
    const double angle = 0.25 * hba::dsp::kPi * (b + 1.0); // 0..pi/2
    return {std::cos(angle), std::sin(angle)};
}

// Equal-power dry/wet mix law: exact 1/0 at mix=0, exact 0/1 at mix=1, zero mid-mix level dip.
inline std::pair<double, double> mixGains(double mix) noexcept HBA_NONBLOCKING {
    const double m = std::isfinite(mix) ? std::clamp(mix, 0.0, 1.0) : 0.38;
    const double angle = 0.5 * hba::dsp::kPi * m;
    return {std::cos(angle), std::sin(angle)};
}

// Exact RT60 amplitude decay at `seconds` for a decay time `decaySec` (-60 dB at t == decaySec).
inline double fdnEnvelopeAt(double seconds, double decaySec, bool freeze) noexcept HBA_NONBLOCKING {
    if (seconds < 0.0)
        return 0.0;
    if (freeze)
        return 1.0;
    const double rt60 = std::max(decaySec, 0.05);
    return std::pow(10.0, -3.0 * seconds / rt60);
}

// Per-round-trip feedback gain g_i = 10^(-3 * T_i / RT60) for line delay `delaySeconds`.
inline double fdnLineFeedbackGain(double delaySeconds, double decaySec, bool freeze) noexcept HBA_NONBLOCKING {
    if (freeze)
        return 1.0;
    const double rt60 = std::max(decaySec, 0.05);
    const double g = std::pow(10.0, -3.0 * std::max(delaySeconds, 1.0e-5) / rt60);
    return std::clamp(g, 0.0, 0.9999);
}

// Band RT60 endpoints (low RT60 at DC, high RT60 at Nyquist) around 1 kHz pivot for Jot Decay Tilt in [-1, +1].
//   decayTilt < 0 : warm hall/plate (highs decay up to 3.5x faster, lows bloom gently)
//   decayTilt > 0 : tight club air (lows decay up to 3.5x faster, top end stays airy)
inline std::pair<double, double> fdnBandRt60(double decaySec, double decayTilt) noexcept HBA_NONBLOCKING {
    const double base = std::max(decaySec, 0.05);
    const double t = std::isfinite(decayTilt) ? std::clamp(decayTilt, -1.0, 1.0) : 0.0;
    if (std::abs(t) <= 1.0e-6)
        return {base, base};
    if (t < 0.0) {
        const double a = -t;
        return {base * std::pow(1.35, a), std::max(0.05, base * std::pow(3.5, -a))};
    }
    return {std::max(0.05, base * std::pow(3.5, -t)), base * std::pow(1.25, t)};
}

// Exact 1st-order bilinear Jot absorption shelf per FDN line: H(z) = (b0 + b1*z^-1) / (1 + a1*z^-1).
// Guarantees |H(DC)| == gLo, |H(Nyquist)| == gHi, |H(1 kHz)| == sqrt(gLo * gHi), strictly passive (|H| <=
// max(gLo,gHi)).
struct JotShelfCoefs {
    double b0 = 1.0;
    double b1 = 0.0;
    double a1 = 0.0;

    static JotShelfCoefs make(double delaySeconds, double decaySec, double decayTilt, bool freeze,
                              double sampleRate) noexcept HBA_NONBLOCKING {
        if (freeze)
            return {1.0, 0.0, 0.0};
        const auto [rtLo, rtHi] = fdnBandRt60(decaySec, decayTilt);
        const double gLo = fdnLineFeedbackGain(delaySeconds, rtLo, false);
        const double gHi = fdnLineFeedbackGain(delaySeconds, rtHi, false);
        if (std::abs(gLo - gHi) <= 1.0e-7)
            return {gLo, 0.0, 0.0};
        const double sr = std::max(sampleRate, 8000.0);
        const double k = std::tan(hba::dsp::kPi * std::min(1000.0, 0.42 * sr) / sr);
        const double r = std::sqrt(std::max(gHi, 1.0e-6) / std::max(gLo, 1.0e-6));
        const double invR = 1.0 / r;
        const double d0 = k + invR;
        return {gLo * (k + r) / d0, gLo * (k - r) / d0, (k - invR) / d0};
    }

    double magnitudeAt(double hz, double sampleRate) const noexcept {
        const double w = hba::dsp::kTwoPi * std::clamp(hz, 0.0, 0.499999 * sampleRate) / std::max(sampleRate, 8000.0);
        const std::complex<double> zInv(std::cos(w), -std::sin(w));
        return std::abs((b0 + b1 * zInv) / (1.0 + a1 * zInv));
    }
};

// Analytical effective RT60 (seconds) as a function of frequency from Jot's absorption shelf.
inline double fdnRt60AtHz(double hz, double decaySec, double decayTilt, bool freeze, double sampleRate) noexcept {
    if (freeze)
        return 24.0;
    constexpr double kRefDelay = 0.05; // 50 ms reference line
    const auto c = JotShelfCoefs::make(kRefDelay, decaySec, decayTilt, false, sampleRate);
    const double mag = std::clamp(c.magnitudeAt(hz, sampleRate), 1.0e-5, 0.99999);
    return std::clamp(-3.0 * kRefDelay / std::log10(mag), 0.04, 30.0);
}

// Left/right pitch-shift ratios for the DAFx-26 in-loop shimmer branches, with optional stereo micro-detune spread.
inline std::pair<double, double> shimmerRatios(ShimmerShift shift, double spread01 = 0.0) noexcept HBA_NONBLOCKING {
    constexpr double kFifth = 1.4983070768766815; // 2^(7/12)
    double rL = 2.0, rR = 2.0;
    switch (shift) {
    case ShimmerShift::octUp:
        rL = 2.0;
        rR = 2.0;
        break;
    case ShimmerShift::fifthUp:
        rL = kFifth;
        rR = kFifth;
        break;
    case ShimmerShift::octDown:
        rL = 0.5;
        rR = 0.5;
        break;
    case ShimmerShift::octFifth:
        rL = 2.0;
        rR = kFifth;
        break;
    case ShimmerShift::subOct:
        rL = 0.5;
        rR = 2.0;
        break;
    }
    const double sp = std::isfinite(spread01) ? std::clamp(spread01, 0.0, 1.0) : 0.0;
    if (sp > 1.0e-5) {
        // ±10 cents stereo spread turns shimmer into a wide, phase-decorrelated cloud without audible pitch drift.
        const double detune = std::pow(2.0, (sp * 10.0) / 1200.0);
        rL *= detune;
        rR /= detune;
    }
    return {rL, rR};
}

// C2-smooth Pade [3/2] rational tanh: exact zero derivative at +-3, unity slope at 0, strictly |y| <= |u|.
inline double fastTanh(double u) noexcept HBA_NONBLOCKING {
    if (u <= -3.0)
        return -1.0;
    if (u >= 3.0)
        return 1.0;
    const double u2 = u * u;
    return u * (27.0 + u2) / (27.0 + 9.0 * u2);
}

// Strictly passive in-loop saturator (|y| <= |x|, unity small-signal slope) so RT60 never drifts.
inline double evalLoopDrive(double x, double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(drive01) ? std::clamp(drive01, 0.0, 1.0) : 0.0;
    if (d <= 1.0e-6)
        return hba::dsp::softClip(x, 0.92, 1.25);
    const double pre = 1.0 + 7.5 * d;
    return fastTanh(pre * x) / pre;
}

// Post-FDN warm asymmetric harmonic saturation (exact identity at drive=0, level-matched across drive=0..1).
// Shared by Lumenverb's DSP engine and Shimmer/Drive transfer curve display.
inline double evalBusDrive(double x, double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(drive01) ? std::clamp(drive01, 0.0, 1.0) : 0.0;
    if (d <= 1.0e-6)
        return x;
    const double pre = 1.0 + 10.0 * d + 8.0 * d * d;
    const double u = pre * x;
    const double s = fastTanh(u);
    const double asym = 0.30 * d;
    const double shaped = fastTanh(u + asym * s * s);
    const double norm = 1.0 + 0.74 * (pre - 1.0);
    return shaped / norm;
}

// Exact digital complex transfer function of Lumenverb's wet Tone stage (LR4 High-Pass at lowCut,
// 12 dB/oct Butterworth SVF Low-Pass at highCut, and 1 kHz bilinear Tilt EQ).
// Measured against the engine's actual filters in TruthTests.cpp within 0.05 dB.
inline std::complex<double> wetToneResponse(double hz, double lowCutHz, double highCutHz, double tiltDb,
                                            double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double lo = std::clamp(lowCutHz, 20.0, 0.45 * sr);
    const double hi = std::clamp(highCutHz, 200.0, 0.45 * sr);
    const auto hLo = hba::dsp::response::lr4Hp(hz, lo, sr);
    const auto hHi = hba::dsp::response::svfLp(hz, hi, hba::dsp::kButterworthQ, sr);
    const auto hTilt = hba::dsp::response::tiltResponse(hz, tiltDb, sr);
    return hLo * hHi * hTilt;
}

inline double wetToneDb(double hz, const Params& p, double sampleRate) noexcept {
    const double mag =
        std::abs(wetToneResponse(hz, static_cast<double>(p[ParamId::lowCut]), static_cast<double>(p[ParamId::highCut]),
                                 static_cast<double>(p[ParamId::tilt]), sampleRate));
    return 20.0 * std::log10(std::max(mag, 1.0e-6));
}

} // namespace ap
