// SPDX-License-Identifier: AGPL-3.0-or-later
// The kick's formulas: what the engine computes and what the editor's pictures draw, from one definition
// ("one table, two readers"). The engine calls these on the audio thread; the truth tests probe the engine's
// own objects against them.
#pragma once

#include "dt/nonblocking.h"
#include "dt/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/envelope_curve.h>
#include <hba/dsp/limiter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

namespace dt::kick {

using hba::dsp::kPi;
using hba::dsp::kTwoPi;

// ---- The pitch and amplitude envelopes ---------------------------------------------------------------

// The pitch sweep's depth in octaves at the top of the pitch curve: Pitch depth sets its range, Punch how far
// up it starts, Force (velocity's default route) scales it.
constexpr double sweepOctaves(double pitchDepth, double punch, double force) noexcept {
    return (2.2 + 5.6 * pitchDepth) * (0.55 + 0.65 * punch) * force;
}

// The pitch at normalised time u (0..1 over the hit): the pitch curve's height above its last node, in units of
// the sweep, above the base pitch; never below half a sweep under it, and kept within 18 Hz..14 kHz.
inline double pitchHz(const hba::dsp::PreparedEnvelope& curve, double u, double baseHz, double endY,
                      double sweep) noexcept DT_NONBLOCKING {
    const double y = curve.evaluate(u);
    const double rel = std::max(-0.5, y - endY);
    const double oct = rel * sweep;
    return std::clamp(baseHz * std::pow(2.0, oct), 18.0, 14000.0);
}

// The cycles the oscillator turns through over [u0, u1] per second of hit length (4-point Gauss-Legendre over
// the pitch): multiply by the length in seconds for cycles.
inline double pitchCycles(const hba::dsp::PreparedEnvelope& curve, double u0, double u1, double baseHz, double endY,
                          double sweep) noexcept DT_NONBLOCKING {
    if (!(u1 > u0))
        return 0.0;
    constexpr std::array<double, 4> kX{-0.8611363115940526, -0.3399810435848563, 0.3399810435848563,
                                       0.8611363115940526};
    constexpr std::array<double, 4> kW{0.3478548451374538, 0.6521451548625461, 0.6521451548625461, 0.3478548451374538};
    const double mid = 0.5 * (u0 + u1);
    const double half = 0.5 * (u1 - u0);
    double sum = 0.0;
    for (std::size_t q = 0; q < 4; ++q)
        sum += kW[q] * pitchHz(curve, mid + half * kX[q], baseHz, endY, sweep);
    return half * sum;
}

// The phase the whole hit turns through (32 panels of pitchCycles), in radians.
inline double totalPhaseRad(const hba::dsp::PreparedEnvelope& curve, double lengthSec, double baseHz, double endY,
                            double sweep) noexcept DT_NONBLOCKING {
    constexpr int kPanels = 32;
    double cycles = 0.0;
    for (int i = 0; i < kPanels; ++i) {
        const double u0 = static_cast<double>(i) / static_cast<double>(kPanels);
        const double u1 = static_cast<double>(i + 1) / static_cast<double>(kPanels);
        cycles += pitchCycles(curve, u0, u1, baseHz, endY, sweep);
    }
    return kTwoPi * cycles * lengthSec;
}

// Shape attack / body / tail: a gain over the envelope's Attack (Gaussian, sigma 5.5 ms), Body (centred at
// 24 ms, sigma 18 ms) and Tail (logistic from 58 ms) regions; -1..+1 is -6.5..+6.5, -5.5..+5.5 and -7..+7 dB at
// each region's centre. The regions overlap and do not sum to one.
inline double regionGainDb(double timeMs, double attack, double body, double tail) noexcept DT_NONBLOCKING {
    const double wAttack = std::exp(-0.5 * (timeMs / 5.5) * (timeMs / 5.5));
    const double wPunch = std::exp(-0.5 * ((timeMs - 24.0) / 18.0) * ((timeMs - 24.0) / 18.0));
    const double wTail = 1.0 / (1.0 + std::exp(-(timeMs - 58.0) / 14.0));
    return 6.5 * attack * wAttack + 5.5 * body * wPunch + 7.0 * tail * wTail;
}
inline double regionGain(double timeMs, double attack, double body, double tail) noexcept DT_NONBLOCKING {
    return std::pow(10.0, regionGainDb(timeMs, attack, body, tail) / 20.0);
}

// The 0.15 ms rise a hit gets when it starts off a zero crossing (a start phase whose sine is above 0.05).
inline constexpr double kAntiClickSec = 0.00015;
inline double antiClickGain(double timeSec, double startPhaseRad) noexcept DT_NONBLOCKING {
    if (timeSec < kAntiClickSec && std::abs(std::sin(startPhaseRad)) > 0.05)
        return timeSec / kAntiClickSec;
    return 1.0;
}

// The raised-cosine closure over the hit's last 8 ms (or 12% of it, if shorter): the tail ends on zero.
inline double closureGain(double timeSec, double lengthSec) noexcept DT_NONBLOCKING {
    const double remSec = lengthSec - timeSec;
    const double closeSec = std::min(0.008, lengthSec * 0.12);
    if (remSec < closeSec) {
        const double w = std::clamp(remSec / closeSec, 0.0, 1.0);
        return 0.5 - 0.5 * std::cos(kPi * w);
    }
    return 1.0;
}

// The amplitude envelope at `timeSec` into a hit of `lengthSec`, before velocity, the kit slot's level and a
// choke: the amp curve, the anti-click rise, the closure and the regions, held at most 1.8.
inline double envelope(const hba::dsp::PreparedEnvelope& ampCurve, double timeSec, double lengthSec,
                       double startPhaseRad, double attack, double body, double tail) noexcept DT_NONBLOCKING {
    double amp = ampCurve.evaluate(timeSec / lengthSec);
    if (timeSec < kAntiClickSec && std::abs(std::sin(startPhaseRad)) > 0.05)
        amp *= (timeSec / kAntiClickSec);
    const double remSec = lengthSec - timeSec;
    const double closeSec = std::min(0.008, lengthSec * 0.12);
    if (remSec < closeSec) {
        const double w = std::clamp(remSec / closeSec, 0.0, 1.0);
        amp *= 0.5 - 0.5 * std::cos(kPi * w);
    }
    return std::min(1.8, amp * regionGain(timeSec * 1000.0, attack, body, tail));
}

// ---- The hit ------------------------------------------------------------------------------------------

// The hit's length: Length x the kit slot's length x Humanize's spread x (1 - 0.42 Tight), kept within
// 38 ms..1.4 s (before Zero-X).
constexpr double hitLengthSec(double lengthMs, double slotLength, double humanizeScale, double tight) noexcept {
    return std::clamp(lengthMs * 0.001 * slotLength * humanizeScale * (1.0 - 0.42 * tight), 0.038, 1.40);
}

// Zero-X: the length moved (by at most 15 ms, never below 36 ms) so the oscillator ends on a whole number of
// cycles (at least two) after the start phase: the tail closes on a positive-going zero crossing.
inline double zeroCrossLengthSec(const hba::dsp::PreparedEnvelope& pitchCurve, double lengthSec, double baseHz,
                                 double endY, double sweep, double startPhaseRad) noexcept DT_NONBLOCKING {
    const double totalPhi = startPhaseRad + totalPhaseRad(pitchCurve, lengthSec, baseHz, endY, sweep);
    const double cycles = totalPhi / kTwoPi;
    const double targetCycles = std::max(2.0, std::round(cycles));
    const double deltaCycles = targetCycles - cycles;
    const double endHz = std::max(22.0, pitchHz(pitchCurve, 1.0, baseHz, endY, sweep));
    const double deltaSec = std::clamp(deltaCycles / endHz, -0.015, 0.015);
    return std::max(0.036, lengthSec + deltaSec);
}

// The impact's closure: the beater, FM, noise and click sample fall to nothing over the hit's last kImpactCloseSec on
// a raised cosine, so a hit that ends before their decays do ends without a step. 1 until then.
inline constexpr double kImpactCloseSec = 0.004;
inline double impactClosure(double remainingSec) noexcept DT_NONBLOCKING {
    if (remainingSec >= kImpactCloseSec)
        return 1.0;
    const double w = std::max(0.0, remainingSec) / kImpactCloseSec;
    return 0.5 - 0.5 * std::cos(kPi * w);
}

// The base pitch: Tune moved by the kit slot's offset (and in Chromatic mode the note's distance from C1)
// and Humanize's spread, kept within 22..260 Hz.
inline double baseHz(double tuneHz, double semitones, double humanizePitch) noexcept DT_NONBLOCKING {
    return std::clamp(tuneHz * std::pow(2.0, semitones / 12.0) * (1.0 + humanizePitch), 22.0, 260.0);
}

// The box cut's depth as played: Box cut plus 2.5 dB x Tight.
constexpr double boxCutDepthDb(double boxCutDb, double tight) noexcept { return boxCutDb + 2.5 * tight; }

// ---- The core's three bands ---------------------------------------------------------------------------

// How much of the fundamental's sweep goes to Body rather than the pure Sub: 0 at or below 1.15 x the base
// pitch, 1 from 2.55 x up.
inline double sweepWeight(double instHz, double baseHz) noexcept DT_NONBLOCKING {
    return std::clamp((instHz / std::max(24.0, baseHz) - 1.15) / 1.4, 0.0, 1.0);
}

// The fundamental's share in the Sub and the Body bands (the Sine core; the Harmonic and Membrane cores keep
// the whole fundamental in Sub and add `bodyFundamental` of it to Body; Twin-T mixes its resonator in).
struct BandSplit {
    double sub = 1.0;
    double body = 0.0;
};
inline BandSplit fundamentalSplit(CoreTopology core, double instHz, double baseHz) noexcept DT_NONBLOCKING {
    const double w = sweepWeight(instHz, baseHz);
    switch (core) {
    case CoreTopology::sine:
        return {1.0 - 0.45 * w, 0.45 * w};
    case CoreTopology::twinT:
        return {0.70, 0.0};
    case CoreTopology::harmonic:
    case CoreTopology::membrane:
        break;
    }
    return {1.0, 0.35 * w};
}

// The Berger tension glide: the pitch rises with level (Membrane strongly, the other cores slightly).
inline double bergerGlide(CoreTopology core, double tension, double amp) noexcept DT_NONBLOCKING {
    return core == CoreTopology::membrane ? (1.0 + 0.42 * tension * std::pow(std::min(1.0, amp), 1.5))
                                          : (1.0 + 0.08 * tension * amp);
}

// The fundamental's frequency as it plays at normalised time u: the sweep's pitch times the Berger glide for the
// voice's level `amp` (the envelope x velocity x the kit slot's level), as Voice::renderSample turns its phase.
// The Harmonic core's partials and Twin-T's second harmonic ride this phase; Membrane's modes follow the unglided
// pitch.
inline double glidedPitchHz(const hba::dsp::PreparedEnvelope& curve, double u, double baseHz, double endY, double sweep,
                            CoreTopology core, double tension, double amp) noexcept DT_NONBLOCKING {
    return pitchHz(curve, u, baseHz, endY, sweep) * bergerGlide(core, tension, amp);
}

// The Harmonic core's partials H2..H6: partial k (2..6) at k x the fundamental, its level times its decay
// exp(-u (1.2 + 5.8 Tilt (k - 1))) at normalised time u. Partials at or above 0.44 x the sample rate are not
// played.
inline constexpr int kHarmonicPartials = 6;
inline double harmonicDecay(int k, double u, double tilt) noexcept DT_NONBLOCKING {
    return std::exp(-u * (1.2 + 5.8 * tilt * (static_cast<double>(k) - 1.0)));
}
inline constexpr double kPartialLimit = 0.44; // x the sample rate

// The Membrane core's modes 1..5 above the fundamental: Bessel ratios stretched by stiffness, each at
// 0.28 / m x (0.35 + 0.65 Tension), decaying with time constant 12 ms + 55 ms / m.
inline constexpr int kMembraneModes = 6;
inline constexpr std::array<double, kMembraneModes> kBesselRatios{1.0, 1.5933, 2.1355, 2.2954, 2.6531, 2.9173};
inline double membraneStiffness(double tension) noexcept DT_NONBLOCKING { return 0.008 + 0.045 * tension; }
inline double membraneRatio(int m, double tension) noexcept DT_NONBLOCKING {
    return kBesselRatios[static_cast<std::size_t>(m)] *
           std::sqrt(1.0 + membraneStiffness(tension) * static_cast<double>(m * m));
}
inline double membraneLevel(int m, double tension) noexcept DT_NONBLOCKING {
    return (0.28 / static_cast<double>(m)) * (0.35 + 0.65 * tension);
}
inline double membraneDecaySec(int m) noexcept DT_NONBLOCKING { return 0.012 + 0.055 / static_cast<double>(m); }

// The Twin-T core: its resonator decays with time constant 0.55 x the hit's length, its diode drive
// 0.35 + 0.5 Tension, struck at 0.95 x Force.
constexpr double twinTDecaySec(double lengthSec) noexcept { return lengthSec * 0.55; }
constexpr double twinTDrive(double tension) noexcept { return 0.35 + 0.5 * tension; }
constexpr double twinTStrike(double force) noexcept { return 0.95 * force; }

// The Helmholtz cavity: a band-pass at Cavity tune with Q 1.4 + 7.5 Cavity, fed back through half a period of
// delay at 0.25 Cavity, mixed into Body at 0.42 Cavity. Off below 1% Cavity.
constexpr double cavityQ(double cavity) noexcept { return 1.4 + 7.5 * cavity; }
constexpr double cavityMix(double cavity) noexcept { return 0.42 * cavity; }
constexpr double cavityFeedback(double cavity) noexcept { return 0.25 * cavity; }

// ---- Filters (TPT state-variable, exact at the rate they run) --------------------------------------------

// A TPT SVF's response at `hz` for a filter at `fc` (Q `q`) running at `fs`: its analogue prototype read at the
// bilinear ratio tan(pi f / fs) / tan(pi fc / fs).
inline std::complex<double> svfS(double hz, double fc, double fs) noexcept {
    const double fcClamped = std::clamp(fc, 1.0e-3, 0.49 * fs);
    return {0.0, std::tan(kPi * std::min(hz, 0.4999 * fs) / fs) / std::tan(kPi * fcClamped / fs)};
}
inline std::complex<double> svfLowpass(double hz, double fc, double q, double fs) noexcept {
    const auto s = svfS(hz, fc, fs);
    return 1.0 / (s * s + s / q + 1.0);
}
// Band-pass at unity gain at the centre (the engine's bandpass(): k x the band output).
inline std::complex<double> svfBandpass(double hz, double fc, double q, double fs) noexcept {
    const auto s = svfS(hz, fc, fs);
    return (s / q) / (s * s + s / q + 1.0);
}
inline std::complex<double> svfHighpass(double hz, double fc, double q, double fs) noexcept {
    const auto s = svfS(hz, fc, fs);
    return (s * s) / (s * s + s / q + 1.0);
}
inline double gainDb(std::complex<double> h) noexcept { return 20.0 * std::log10(std::max(1.0e-12, std::abs(h))); }

// ---- The impact layer -------------------------------------------------------------------------------

// The click sample plays for a hit's first 140 ms.
inline constexpr double kImpactWindowSec = 0.140;
// Decay times are times to -60 dB; the engine plays exp(-t / tau) with tau = time / ln(1000), and stops at the
// time (where the layer is 60 dB down) or at the hit's end, whichever comes first.
inline constexpr double kLn1000 = 6.907755278982137;
constexpr double decayTau(double timeTo60Ms) noexcept { return timeTo60Ms / kLn1000; }

// One beater's partials: frequency, level and decay time constant (ms). Leather adds noise at 0.4 x its level
// (`noise`); Dirac is one sine cycle `diracWidthMs` long. All pass a low-pass (Q 0.75) at the beater tone.
struct BeaterPartial {
    double hz = 0.0;
    double level = 0.0;
    double tauMs = 1.0;
};
struct BeaterSpectrum {
    std::array<BeaterPartial, 3> partials{};
    int count = 0;
    double noise = 0.0;
    double diracWidthMs = 0.0;
    // The beater sounds for 5 x this time constant (ms).
    double gateTauMs = 1.0;
};
constexpr double beaterTauMs(double hardness) noexcept { return 1.2 + (1.0 - hardness) * 7.5; }
inline BeaterSpectrum beaterSpectrum(BeaterType type, double hardness) noexcept DT_NONBLOCKING {
    BeaterSpectrum b;
    const double tau = beaterTauMs(hardness);
    b.gateTauMs = tau;
    switch (type) {
    case BeaterType::felt:
        b.partials[0] = {140.0 + 420.0 * hardness, 0.9, tau};
        b.count = 1;
        break;
    case BeaterType::wood:
        b.partials[0] = {720.0, 0.72, tau};
        b.partials[1] = {1680.0, 0.55 * 0.72, tau};
        b.count = 2;
        break;
    case BeaterType::plastic: {
        const double t = 0.8 + (1.0 - hardness) * 3.0;
        b.partials[0] = {1950.0, 0.75, t};
        b.partials[1] = {4200.0, 0.6 * 0.75, t};
        b.count = 2;
        break;
    }
    case BeaterType::leather:
        b.partials[0] = {360.0, 0.85, tau};
        b.count = 1;
        b.noise = 0.4 * 0.85;
        break;
    case BeaterType::metal: {
        const double t = 1.8 + (1.0 - hardness) * 8.0;
        b.partials[0] = {2650.0, 0.55, t};
        b.partials[1] = {4370.0, 0.65 * 0.55, t};
        b.partials[2] = {6890.0, 0.4 * 0.55, t};
        b.count = 3;
        break;
    }
    case BeaterType::dirac:
        b.diracWidthMs = 0.45 + (1.0 - hardness) * 1.4;
        b.partials[0] = {1000.0 / b.diracWidthMs, 1.15, b.diracWidthMs};
        b.count = 1;
        break;
    }
    return b;
}
// The Dirac beater's spectrum: the magnitude of one sine cycle `widthMs` long (sin(2 pi t / T) for 0 <= t < T)
// at `hz`: |2 sin(w T / 2)| w0 / |w0^2 - w^2|, which is T / 2 at its own frequency w0 = 2 pi / T.
inline double oneCycleMagnitude(double hz, double widthMs) noexcept DT_NONBLOCKING {
    const double period = widthMs * 0.001, w0 = kTwoPi / period, w = kTwoPi * hz;
    const double den = std::abs(w0 * w0 - w * w);
    if (den < 1.0e-6 * w0 * w0)
        return period * 0.5;
    return 2.0 * std::abs(std::sin(w * period * 0.5)) * w0 / den;
}
// The beater's low-pass: Beater tone (as played), kept within 220 Hz..0.44 x the rate.
inline double beaterFilterHz(double tone, double fs) noexcept DT_NONBLOCKING {
    return std::clamp(tone, 220.0, 0.44 * fs);
}
inline constexpr double kBeaterQ = 0.75;
// The noise filter: Noise tone (as played) within 220 Hz..0.44 x the rate, Q 0.65 + 4.5 Noise Q.
inline double noiseFilterHz(double tone, double fs) noexcept DT_NONBLOCKING {
    return std::clamp(tone, 220.0, 0.44 * fs);
}
constexpr double noiseFilterQ(double noiseQ) noexcept { return 0.65 + 4.5 * noiseQ; }
// White noise's level is set at 48 kHz: at another rate it is scaled by sqrt(fs / 48 kHz), so a filtered band
// keeps its level whatever the host rate.
inline double noiseRateScale(double fs) noexcept DT_NONBLOCKING { return std::sqrt(fs / 48000.0); }

// The two-operator FM knock: a carrier from 1.8 to 5 x the pitch as it decays, its modulator at FM ratio x the
// carrier, index 4.8 x depth x the decay, level 0.72 x depth.
constexpr double fmCarrierRatio(double fmEnv) noexcept { return 1.8 + 3.2 * fmEnv; }

// ---- The box cut ----------------------------------------------------------------------------------

// Zero-phase box: each partial is turned down by a bell 0.42 octave wide (sigma) around Box tune, by `depthDb`
// at its centre, as its frequency passes through: a gain on the partials, with no phase shift. The factor at
// `freqHz`.
inline double zeroPhaseDip(double freqHz, double boxHz, double depthDb) noexcept DT_NONBLOCKING {
    if (depthDb <= 0.05)
        return 1.0;
    const double ratio = std::log2(std::max(20.0, freqHz) / std::max(80.0, boxHz));
    const double bell = std::exp(-0.5 * (ratio / 0.42) * (ratio / 0.42));
    return std::pow(10.0, (-depthDb * bell) / 20.0);
}
// The minimum-phase box (Zero-phase box off): the body plus (gain - 1) x a band-pass (Q 1.35) at Box tune.
inline constexpr double kBoxQ = 1.35;
inline std::complex<double> minPhaseBox(double hz, double boxHz, double depthDb, double fs) noexcept {
    if (depthDb <= 0.05)
        return 1.0;
    return 1.0 + (hba::dsp::dbToGain(-depthDb) - 1.0) * svfBandpass(hz, boxHz, kBoxQ, fs);
}
// The box cut's gain (dB) at `hz` as the picture draws it.
inline double boxCutGainDb(double hz, double boxHz, double depthDb, bool zeroPhase, double fs) noexcept {
    return zeroPhase ? hba::dsp::gainToDb(zeroPhaseDip(hz, boxHz, depthDb))
                     : gainDb(minPhaseBox(hz, boxHz, depthDb, fs));
}

// ---- Master ---------------------------------------------------------------------------------------

// The phase rotator: two chains of four first-order all-passes (poles in Hz below); the output is
// cos(a) x I + sin(a) x Q, where the Q chain lags the I chain by about 90 degrees. So the rotation is relative
// to the I chain, which has its own phase: at 0 degrees (within 0.25 of 0 or 360) the rotator is bypassed.
inline constexpr std::array<double, 4> kRotatorPolesI{5.329948, 36.696142, 125.916857, 483.671421};
inline constexpr std::array<double, 4> kRotatorPolesQ{17.863367, 68.616706, 235.447093, 1621.028894};
inline bool rotatorActive(double degrees) noexcept {
    return std::abs(degrees) > 0.25 && std::abs(degrees - 360.0) > 0.25;
}
inline std::complex<double> firstOrderChain(const std::array<double, 4>& poles, double hz, double fs) noexcept {
    const std::complex<double> z1 = std::polar(1.0, -kTwoPi * hz / fs);
    std::complex<double> h = 1.0;
    for (const double pole : poles) {
        const double g = std::tan(kPi * std::min(pole, 0.45 * fs) / fs);
        const double c = (g - 1.0) / (g + 1.0);
        h *= (c + z1) / (1.0 + c * z1);
    }
    return h;
}
// The rotator's response at `hz` for `degrees` (1 when bypassed).
inline std::complex<double> rotatorResponse(double hz, double degrees, double fs) noexcept {
    if (!rotatorActive(degrees))
        return 1.0;
    const double rad = degrees * (kPi / 180.0);
    return std::cos(rad) * firstOrderChain(kRotatorPolesI, hz, fs) +
           std::sin(rad) * firstOrderChain(kRotatorPolesQ, hz, fs);
}
inline double rotatorPhaseDeg(double hz, double degrees, double fs) noexcept {
    return std::arg(rotatorResponse(hz, degrees, fs)) * (180.0 / kPi);
}

// The disperser: four matched pairs of first-order all-passes at Disperser tune x (1 + 0.14 k), mixed with the
// dry signal at Disperser: (1 - a) + a x A(f). The all-pass chain is flat, the mix is not (it dips where the
// chain's phase nears 180 degrees).
inline constexpr int kDisperserPairs = 4;
constexpr double disperserStageHz(double hz, int pair) noexcept {
    return hz * (1.0 + 0.14 * static_cast<double>(pair));
}
inline std::complex<double> disperserChain(double hz, double tuneHz, double fs) noexcept {
    const std::complex<double> z1 = std::polar(1.0, -kTwoPi * hz / fs);
    std::complex<double> h = 1.0;
    for (int k = 0; k < kDisperserPairs; ++k) {
        const double maxHz = 0.46 * fs;
        const double f = std::clamp(disperserStageHz(tuneHz, k), std::min(20.0, maxHz), maxHz);
        const double t = std::tan(kPi * f / fs);
        const double c = std::clamp((1.0 - t) / (1.0 + t), -0.985, 0.995);
        const std::complex<double> stage = (-c + z1) / (1.0 - c * z1);
        h *= stage * stage;
    }
    return h;
}
inline std::complex<double> disperserResponse(double hz, double amount, double tuneHz, double fs) noexcept {
    if (!(amount > 1.0e-4))
        return 1.0;
    return (1.0 - amount) + amount * disperserChain(hz, tuneHz, fs);
}
// Group delay (ms) at `hz`: minus the phase's slope, measured over +-0.5 Hz.
inline double disperserGroupDelayMs(double hz, double amount, double tuneHz, double fs) noexcept {
    const double d = 0.5;
    const double a = std::arg(disperserResponse(hz + d, amount, tuneHz, fs) /
                              disperserResponse(std::max(0.0, hz - d), amount, tuneHz, fs));
    return -a / (kTwoPi * (hz + d - std::max(0.0, hz - d))) * 1000.0;
}

// The safety ceiling: a C^2 tanh soft clip from 0.85 x the ceiling to the ceiling, linked across the channels
// (one gain from the louder), memoryless (no look-ahead: it adds no latency) and at the host rate (a sample-peak
// ceiling: inter-sample peaks can pass it). With Limit off a safety clip from 0.92 to 1.15 (+1.2 dBFS) stays.
struct Ceiling {
    double knee = 0.85;
    double bound = 1.0;
};
inline Ceiling ceiling(double ceilingDb, bool limitOn) noexcept DT_NONBLOCKING {
    if (!limitOn)
        return {0.92, 1.15};
    const double c = hba::dsp::dbToGain(ceilingDb);
    return {0.85 * c, c};
}
inline double ceilingTransfer(double x, double ceilingDb, bool limitOn) noexcept DT_NONBLOCKING {
    const auto c = ceiling(ceilingDb, limitOn);
    return hba::dsp::softClip(x, c.knee, c.bound);
}

// ---- The hit picture's lines (when each part of the hit ends) ---------------------------------------------

inline constexpr double kMinus60 = 1.0e-3; // -60 dB as an amplitude ratio

// When the amplitude envelope (as the hit plays it: its curve, the anti-click rise, the closure and the regions)
// last stands within -60 dB of its peak: where the core (sub and body, which it shapes) falls that far for good.
// Scanned every 0.25 ms.
inline double envelopeEndSeconds(const hba::dsp::PreparedEnvelope& ampCurve, double lengthSec, double startPhaseRad,
                                 double attack, double body, double tail) noexcept {
    constexpr double kStep = 0.00025;
    const int steps = static_cast<int>(std::ceil(lengthSec / kStep));
    double peak = 0.0;
    for (int i = 0; i <= steps; ++i)
        peak = std::max(
            peak, envelope(ampCurve, std::min(lengthSec, i * kStep), lengthSec, startPhaseRad, attack, body, tail));
    double end = 0.0;
    for (int i = 0; i <= steps; ++i) {
        const double t = std::min(lengthSec, i * kStep);
        if (envelope(ampCurve, t, lengthSec, startPhaseRad, attack, body, tail) >= peak * kMinus60)
            end = t;
    }
    return std::min(lengthSec, end + kStep);
}

// How long the beater sounds (s): its partials decay with their own time constants and the engine stops it after
// five of its gate's (where it is 43 dB down), whichever falls 60 dB first; Dirac is its one cycle.
inline double beaterSeconds(const BeaterSpectrum& b) noexcept {
    if (b.diracWidthMs > 0.0)
        return b.diracWidthMs * 0.001;
    double ownTau = 0.0;
    for (int i = 0; i < b.count; ++i)
        ownTau = std::max(ownTau, b.partials[static_cast<std::size_t>(i)].tauMs);
    return std::min(5.0 * b.gateTauMs, kLn1000 * ownTau) * 0.001;
}

// The impact's parts: when each has fallen 60 dB (or stopped), from the hit; 0 for a part that does not play.
// Each also stops at the hit's end. `clickAmount` is Click x the kit slot's click x Force as played; `sampleMix` the
// click sample's level (it plays for kImpactWindowSec when one is loaded).
struct ImpactEnds {
    double beater = 0.0, fm = 0.0, noise = 0.0, sample = 0.0;
    double latest() const noexcept { return std::max({beater, fm, noise, sample}); }
};
inline ImpactEnds impactEnds(BeaterType type, double hardness, double fmDepth, double fmDecayMs, double noiseLevel,
                             double noiseDecayMs, double sampleMix, bool hasSample, double clickAmount,
                             double lengthSec) noexcept {
    ImpactEnds e;
    if (clickAmount <= 1.0e-4)
        return e;
    e.beater = std::min(lengthSec, beaterSeconds(beaterSpectrum(type, hardness)));
    if (fmDepth > 1.0e-4)
        e.fm = std::min(lengthSec, fmDecayMs * 0.001);
    if (noiseLevel > 1.0e-4)
        e.noise = std::min(lengthSec, noiseDecayMs * 0.001);
    if (hasSample && sampleMix > 1.0e-4)
        e.sample = std::min(lengthSec, kImpactWindowSec);
    return e;
}

// The noise's RMS through its filter, at its start and at full level: white noise drawn uniformly from -1..1
// (variance 1/3), held to its 48 kHz level by noiseRateScale, through the filter's power gain over 0..Nyquist.
inline double noiseBandRms(NoiseMode mode, double fc, double q, double fs) noexcept {
    constexpr int kSteps = 2048;
    double power = 0.0;
    for (int i = 0; i < kSteps; ++i) {
        const double f = (static_cast<double>(i) + 0.5) / kSteps * 0.5 * fs;
        std::complex<double> h;
        switch (mode) {
        case NoiseMode::lp:
            h = svfLowpass(f, fc, q, fs);
            break;
        case NoiseMode::hp:
            h = svfHighpass(f, fc, q, fs);
            break;
        case NoiseMode::bp:
            h = svfBandpass(f, fc, q, fs);
            break;
        }
        power += std::norm(h);
    }
    return std::sqrt(power / kSteps / 3.0) * noiseRateScale(fs);
}

// What the impact plays, for its level over time: the beater (its partials through its low-pass, or Dirac's cycle,
// and Leather's noise), the FM knock and the noise, each with its envelope and where it stops. Levels are before
// Click x the slot's click x Force x velocity x the slot's level, which scale them all alike.
struct ImpactSpec {
    BeaterSpectrum beater{};
    std::array<double, 3> beaterLp{1.0, 1.0, 1.0}; // the low-pass's gain at each partial
    double leatherNoiseRms = 0.0;                  // Leather's noise through the low-pass, at full level
    double fmAmp = 0.0, fmTauSec = 1.0, fmEndSec = 0.0;
    double noiseRms = 0.0, noiseTauSec = 1.0, noiseEndSec = 0.0;
    double lengthSec = 1.0;
};
inline ImpactSpec impactSpec(BeaterType type, double hardness, double beaterTone, double fmDepth, double fmDecayMs,
                             NoiseMode noiseMode, double noiseLevel, double noiseTone, double noiseQ,
                             double noiseDecayMs, double lengthSec, double fs) noexcept {
    ImpactSpec s;
    s.lengthSec = lengthSec;
    s.beater = beaterSpectrum(type, hardness);
    const double fc = beaterFilterHz(beaterTone, fs);
    for (int i = 0; i < s.beater.count; ++i)
        s.beaterLp[static_cast<std::size_t>(i)] =
            std::abs(svfLowpass(s.beater.partials[static_cast<std::size_t>(i)].hz, fc, kBeaterQ, fs));
    if (s.beater.noise > 0.0) {
        double power = 0.0;
        constexpr int kSteps = 1024;
        for (int i = 0; i < kSteps; ++i)
            power += std::norm(svfLowpass((static_cast<double>(i) + 0.5) / kSteps * 0.5 * fs, fc, kBeaterQ, fs));
        s.leatherNoiseRms = s.beater.noise * std::sqrt(power / kSteps / 3.0) * noiseRateScale(fs);
    }
    if (fmDepth > 1.0e-4) {
        s.fmAmp = 0.72 * fmDepth;
        s.fmTauSec = decayTau(fmDecayMs) * 0.001;
        s.fmEndSec = fmDecayMs * 0.001;
    }
    if (noiseLevel > 1.0e-4) {
        s.noiseRms =
            noiseLevel * 0.85 * noiseBandRms(noiseMode, noiseFilterHz(noiseTone, fs), noiseFilterQ(noiseQ), fs);
        s.noiseTauSec = decayTau(noiseDecayMs) * 0.001;
        s.noiseEndSec = noiseDecayMs * 0.001;
    }
    return s;
}

// The impact's RMS `seconds` into the hit: its parts' powers added (they are uncorrelated).
inline double impactRms(const ImpactSpec& s, double seconds) noexcept {
    if (seconds >= s.lengthSec || seconds < 0.0)
        return 0.0;
    const double ms = seconds * 1000.0;
    double power = 0.0;
    const auto& b = s.beater;
    if (b.diracWidthMs > 0.0) {
        if (ms < b.diracWidthMs)
            power += 0.5 * b.partials[0].level * b.partials[0].level * s.beaterLp[0] * s.beaterLp[0];
    } else if (ms < 5.0 * b.gateTauMs) {
        for (int i = 0; i < b.count; ++i) {
            const auto& part = b.partials[static_cast<std::size_t>(i)];
            const double a = part.level * s.beaterLp[static_cast<std::size_t>(i)] * std::exp(-ms / part.tauMs);
            power += 0.5 * a * a;
        }
        const double n = s.leatherNoiseRms * std::exp(-ms / b.gateTauMs);
        power += n * n;
    }
    if (seconds < s.fmEndSec) {
        const double a = s.fmAmp * std::exp(-seconds / s.fmTauSec);
        power += 0.5 * a * a;
    }
    if (seconds < s.noiseEndSec) {
        const double n = s.noiseRms * std::exp(-seconds / s.noiseTauSec);
        power += n * n;
    }
    return std::sqrt(power);
}

// When the impact last stands within -60 dB of its loudest (s), scanned every 0.05 ms.
inline double impactEndSeconds(const ImpactSpec& s) noexcept {
    constexpr double kStep = 0.00005;
    const int steps = static_cast<int>(std::ceil(s.lengthSec / kStep));
    double peak = 0.0, end = 0.0;
    for (int i = 0; i <= steps; ++i)
        peak = std::max(peak, impactRms(s, i * kStep));
    for (int i = 0; i <= steps; ++i)
        if (impactRms(s, i * kStep) >= peak * kMinus60 && peak > 0.0)
            end = i * kStep;
    return std::min(s.lengthSec, end + kStep);
}

// The FM knock's carrier (Hz) `seconds` into a hit whose fundamental is at `pitchHz` then: from 5 x the pitch down
// to 1.8 x as it decays, kept within 60 Hz..0.42 x the rate.
inline double fmCarrierHz(double pitchHz, double seconds, double fmDecayMs, double fs) noexcept {
    const double env = std::exp(-seconds * 1000.0 / decayTau(fmDecayMs));
    return std::clamp(pitchHz * fmCarrierRatio(env), 60.0, 0.42 * fs);
}

// The noise band's edges (Hz): where its filter (LP, BP or HP at `fc`, `q`, at the rate `fs`) is 6 dB under its
// peak, scanned from 20 Hz to just under Nyquist; an edge it never falls to is that end.
inline std::pair<double, double> noiseBandHz(NoiseMode mode, double fc, double q, double fs) noexcept {
    constexpr int kSteps = 480;
    const double lo = 20.0, hi = 0.49 * fs;
    const auto gain = [&](double f) {
        switch (mode) {
        case NoiseMode::lp:
            return std::abs(svfLowpass(f, fc, q, fs));
        case NoiseMode::hp:
            return std::abs(svfHighpass(f, fc, q, fs));
        case NoiseMode::bp:
            break;
        }
        return std::abs(svfBandpass(f, fc, q, fs));
    };
    double peak = 0.0;
    for (int i = 0; i <= kSteps; ++i)
        peak = std::max(peak, gain(lo * std::pow(hi / lo, static_cast<double>(i) / kSteps)));
    double from = hi, to = lo;
    for (int i = 0; i <= kSteps; ++i) {
        const double f = lo * std::pow(hi / lo, static_cast<double>(i) / kSteps);
        if (gain(f) >= peak * 0.5) {
            from = std::min(from, f);
            to = std::max(to, f);
        }
    }
    return {from, to};
}

} // namespace dt::kick
