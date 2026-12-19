// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The engine's formulas the editor draws: one table, two readers. The engine calls these (and the filter
// steps below) to make its sound; the editor calls the same functions, and the *Response functions give
// the exact digital response of the filters at the rate they run, so a picture is what plays. The truth
// tests probe the engine's own filter objects against them.
#pragma once

#include "sb/params.h"
#include "sb/performance.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/svf_response.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace sb {

// The body's waveform at phase `theta` (radians), before its envelope: a sine, or one of three shapes
// built on it.
inline double bodyShape(BodyWave wave, double theta) noexcept HBA_NONBLOCKING {
    const double s1 = std::sin(theta);
    switch (wave) {
    case BodyWave::pureSine:
        return s1;
    case BodyWave::warm909:
        return (s1 + 0.24 * std::sin(2.0 * theta) + 0.08 * std::sin(3.0 * theta)) * 0.84;
    case BodyWave::triPunch:
        return (s1 + 0.19 * std::sin(3.0 * theta) - 0.06 * std::sin(5.0 * theta)) * 0.90;
    case BodyWave::subSquare:
        return std::tanh(2.35 * s1) * 1.018;
    }
    return s1;
}

// The share of the drop left `u` Drop Times after the hit, for the curve's shape exponent `p`
// (sb/performance.h: dropShapeExponent): 1000^-(u^p), a fall in dB that goes as the p-th power of time. Every shape
// starts at the whole drop and is at 1/1000 of it (-60 dB) at u = 1. p = 1 falls in dB at one rate (an
// exponential); above 1 it holds the pitch up and falls late, below 1 it snaps down early and settles slowly.
inline double dropShape(double u, double p) noexcept HBA_NONBLOCKING {
    return u > 0.0 ? std::exp(-kLn1000 * std::pow(u, p)) : 1.0;
}

// The body's pitch offset in semitones `seconds` after the hit: a drop of `dropSt` that falls to -60 dB of it in
// `dropSeconds` (Drop Time as played), shaped by its curve's exponent.
inline double pitchOffsetSt(double seconds, double dropSt, double dropSeconds, double shapeExponent) noexcept {
    return dropSt * dropShape(std::max(0.0, seconds) / std::max(1.0e-6, dropSeconds), shapeExponent);
}

// How each articulation scales the layers. Main is the parameters as set.
struct ArtProfile {
    double bodyGain = 1.0;
    double bodyDecayMult = 1.0;
    double shellGain = 1.0;
    double shellPitchSt = 0.0;
    double strikeShift = 0.0;
    double wireGain = 1.0;
    double wireDecayMult = 1.0;
    double clickGain = 1.0;
};

inline ArtProfile profileFor(Articulation art) noexcept HBA_NONBLOCKING {
    switch (art) {
    case Articulation::main:
        return {1.00, 1.00, 1.00, 0.0, 0.00, 1.00, 1.00, 1.00};
    case Articulation::ghost:
        return {0.50, 0.56, 0.64, 1.4, 0.14, 0.72, 0.60, 0.42};
    case Articulation::rim:
        return {0.26, 0.44, 1.30, 4.5, 0.48, 0.42, 0.50, 1.38};
    case Articulation::roll:
        return {0.78, 0.60, 0.90, 1.0, 0.18, 0.84, 0.54, 1.16};
    }
    return {};
}

// A hit's Force (its velocity, through the default route) as a gain on every layer.
inline double forceGain(double force) noexcept HBA_NONBLOCKING { return 0.25 + 0.75 * force; }

inline double smoothRise(double u) noexcept HBA_NONBLOCKING {
    const double t = std::clamp(u, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

struct StrikeWidth {
    double attack = 0.0, timeMs = 0.0;

    double at(double ms, double tail) const noexcept HBA_NONBLOCKING {
        if (ms >= timeMs)
            return tail;
        return attack + (tail - attack) * smoothRise(ms / timeMs);
    }
};

// The early contacts gate fresh wire noise. The last opens into the full wire decay.
// The middle hands move in opposite directions around the grid, keeping the overall duration fixed.
struct ClapExciter {
    int gaps = 0;
    double gapMs = 11.0, texture = 0.4;

    double onset(int i) const noexcept HBA_NONBLOCKING {
        if (i == 0 || i == gaps)
            return gapMs * i;
        return gapMs * (i + (i == 1 ? -0.17 : 0.12) * texture);
    }

    double tailMs() const noexcept HBA_NONBLOCKING { return gaps == 0 ? 0.0 : onset(gaps) + 0.2 + 0.65 * texture; }

    double gain(double ms) const noexcept HBA_NONBLOCKING {
        if (ms >= tailMs())
            return 1.0;
        int hand = gaps;
        while (hand > 0 && ms < onset(hand))
            --hand;
        const double start = onset(hand);
        const double attack = 0.2 + 0.65 * texture;
        const double rise = smoothRise((ms - start) / attack);
        if (hand == gaps)
            return rise;
        const double span = (onset(hand + 1) - start - attack) * (0.48 + 0.52 * texture);
        const double fall = 1.0 - smoothRise((ms - start - attack) / span);
        return (hand == 1 ? 0.78 : 0.96) * rise * fall * fall;
    }
};

inline ClapExciter clapOf(const Params& p) noexcept HBA_NONBLOCKING {
    return {p.choice(ParamId::clapHands), p[ParamId::clapGap], p[ParamId::clapTexture]};
}

// The body's anti-click attack: a half-cosine over 0.2 ms (at least 6 samples).
inline constexpr double kBodyAttackSeconds = 0.00020;
inline double bodyAttackSamples(double sampleRate) noexcept HBA_NONBLOCKING {
    return std::max(6.0, kBodyAttackSeconds * sampleRate);
}
// The body's envelope time constant never falls below this (Ghost, Rim and Roll shorten it).
inline constexpr double kBodyTauFloorSeconds = 0.016;

// The shell's root (Hz) for a body pitch and a tuning (semitones), as the engine holds it.
inline constexpr double kShellRootMinHz = 45.0;
inline constexpr double kShellRootMaxHz = 4400.0;
inline double shellRoot(double bodyHz, double tuneSt) noexcept HBA_NONBLOCKING {
    return std::clamp(bodyHz * std::pow(2.0, tuneSt / 12.0), kShellRootMinHz, kShellRootMaxHz);
}
// No mode rings shorter than this time constant.
inline constexpr double kModeTauFloorSeconds = 0.004;
// The strike's energy bends the modes sharp: by Tension x 0.22 x the energy (x (1 + 0.03 k) for mode k), the
// energy falling with this time constant.
inline constexpr double kTensionBend = 0.22;
inline constexpr double kTensionSeconds = 0.016;

// How much faster than the fundamental a mode at `ratio` decays, for Hi Damp (0..1).
inline double modeDecayDivisor(double ratio, double hiDamp) noexcept HBA_NONBLOCKING {
    return std::pow(std::max(1.0, ratio), 0.30 + 0.96 * hiDamp);
}
// Where mode `k` sits in the stereo field (-1..1) for Spread (0..1): the first two in the middle.
inline double modePan(int k, double spread) noexcept HBA_NONBLOCKING {
    if (k < 2)
        return 0.0;
    return ((k & 1) ? 1.0 : -1.0) * spread * std::min(1.0, 0.35 + 0.05 * k);
}
// Modes are played below this frequency at every rate; they are balanced (their excitation normalised)
// over the modes below kShellBalanceHz whatever the rate, so the shell's level does not change with it.
inline double shellModeCeilingHz(double sampleRate) noexcept HBA_NONBLOCKING {
    return std::min(0.43 * sampleRate, 20640.0);
}
inline constexpr double kShellBalanceHz = 20640.0; // 0.43 x 48 kHz

// The shaper each Shaper choice runs (hba::dsp's ADAA2 models).
inline hba::dsp::ShaperModel shaperModelFor(int choice) noexcept HBA_NONBLOCKING {
    switch (std::clamp(choice, 0, 10)) {
    case 0:
        return hba::dsp::ShaperModel::clip;
    case 1:
        return hba::dsp::ShaperModel::tube;
    case 2:
        return hba::dsp::ShaperModel::buchla;
    case 3:
        return hba::dsp::ShaperModel::fold;
    case 4:
        return hba::dsp::ShaperModel::sine;
    case 5:
        return hba::dsp::ShaperModel::parabolic;
    case 6:
        return hba::dsp::ShaperModel::asymSoft;
    case 7:
        return hba::dsp::ShaperModel::asymTube;
    case 8:
        return hba::dsp::ShaperModel::wrap;
    case 9:
        return hba::dsp::ShaperModel::rectifier;
    default:
        return hba::dsp::ShaperModel::bounce;
    }
}

// The drive stage's gain staging for Drive (0..1, Punch and Smack applied): the gain into the shaper, the
// share of the shaped signal in the mix, and the trim on it. Below kDriveOn the stage passes the signal
// through (one sample late, as the shaper does).
inline constexpr double kDriveOn = 0.005;
inline constexpr double kDriveTrim = 0.92;
inline double driveGain(double drive) noexcept HBA_NONBLOCKING { return 1.0 + drive * 7.5; }
inline double driveWetMix(double drive) noexcept HBA_NONBLOCKING { return std::clamp(drive * 1.35, 0.0, 1.0); }

// The drive stage's static transfer: what a steady input `x` comes out as (the ADAA2 shaper's smoothing
// and the oversampling filters aside).
inline double driveTransfer(hba::dsp::ShaperModel model, double drive, double x) noexcept HBA_NONBLOCKING {
    if (!(drive > kDriveOn))
        return x;
    const double shaped = hba::dsp::evalShaper(model, driveGain(drive) * x) - hba::dsp::evalShaper(model, 0.0);
    return x + driveWetMix(drive) * (shaped * kDriveTrim - x);
}

inline constexpr double kScoopBellHz = 380.0;
inline constexpr double kScoopBellQ = 1.05;
inline constexpr double kScoopShelfHz = 6200.0;
inline constexpr double kScoopShelfSlope = 0.72;
// Scoop (-1..1, Punch and Smack applied): at +100% the bell cuts 5.5 dB and the shelf lifts 4.2 dB; at
// -100% the bell lifts 3.5 dB and the shelf cuts 4 dB. Within 1% of zero it is off.
inline bool scoopActive(double scoop) noexcept HBA_NONBLOCKING { return std::abs(scoop) > 0.01; }
inline double scoopBellDb(double scoop) noexcept HBA_NONBLOCKING { return scoop >= 0.0 ? -5.5 * scoop : 3.5 * -scoop; }
inline double scoopShelfDb(double scoop) noexcept HBA_NONBLOCKING { return scoop >= 0.0 ? 4.2 * scoop : -4.0 * -scoop; }
inline hba::dsp::BiquadCoefs scoopBellCoefs(double scoop, double sampleRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::BiquadCoefs::peak(kScoopBellHz, kScoopBellQ, scoopBellDb(scoop), sampleRate);
}
inline hba::dsp::BiquadCoefs scoopShelfCoefs(double scoop, double sampleRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::BiquadCoefs::highShelf(kScoopShelfHz, kScoopShelfSlope, scoopShelfDb(scoop), sampleRate);
}

// A biquad's exact response at `hz`.
inline std::complex<double> biquadResponse(const hba::dsp::BiquadCoefs& c, double hz, double sampleRate) {
    const std::complex<double> z1 = std::polar(1.0, -hba::dsp::kTwoPi * hz / sampleRate);
    const std::complex<double> z2 = z1 * z1;
    return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
}
inline std::complex<double> scoopResponse(double hz, double scoop, double sampleRate) {
    if (!scoopActive(scoop))
        return 1.0;
    return biquadResponse(scoopBellCoefs(scoop, sampleRate), hz, sampleRate) *
           biquadResponse(scoopShelfCoefs(scoop, sampleRate), hz, sampleRate);
}

inline constexpr int kDisperserPairs = 8;
// Pair `p`'s corner for Disperser Hz: spread upwards from 0.82x, kept under 0.44x the rate.
inline double disperserCornerHz(int pair, double disperserHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::min(0.44 * sampleRate, disperserHz * (0.82 + 0.052 * static_cast<double>(pair)));
}
// The coefficient a pair runs at its corner (hba::dsp::AllpassPair, which keeps it within 20 Hz..0.46x).
inline double disperserTargetCoef(double cornerHz, double sampleRate) noexcept HBA_NONBLOCKING {
    hba::dsp::AllpassPair pair;
    pair.setFreq(cornerHz, sampleRate);
    return pair.c;
}
// The pairs in play for an amount (0..1, Smack applied): 0..8, pair p fully in at p + 1. Below 0.3% none.
inline double disperserBudget(double amount) noexcept HBA_NONBLOCKING {
    return amount > 0.003 ? amount * static_cast<double>(kDisperserPairs) : 0.0;
}
// Pair p's coefficient for a budget: from the identity (c = -1) to its corner's, eased in over (p, p + 1).
// Nothing when the pair is out (`active` false).
inline double disperserPairCoef(int pair, double budget, double targetCoef, bool& active) noexcept HBA_NONBLOCKING {
    const double frac = std::clamp(budget - static_cast<double>(pair), 0.0, 1.0);
    active = frac > 0.0;
    const double ease = frac * frac * (3.0 - 2.0 * frac);
    return -1.0 + (targetCoef + 1.0) * ease;
}
// One pair's exact response at `hz`: [(-c + z^-1) / (1 - c z^-1)]^2, magnitude 1.
inline std::complex<double> allpassPairResponse(double c, double hz, double sampleRate) {
    const std::complex<double> z1 = std::polar(1.0, -hba::dsp::kTwoPi * hz / sampleRate);
    const std::complex<double> h = (-c + z1) / (1.0 - c * z1);
    return h * h;
}
// The disperser's response at rest for an amount and Disperser Hz (flat magnitude; its phase is the
// picture), and its group delay in milliseconds.
inline std::complex<double> disperserResponse(double hz, double amount, double disperserHz, double sampleRate) {
    std::complex<double> h = 1.0;
    const double budget = disperserBudget(amount);
    for (int p = 0; p < kDisperserPairs; ++p) {
        bool active = false;
        const double c = disperserPairCoef(
            p, budget, disperserTargetCoef(disperserCornerHz(p, disperserHz, sampleRate), sampleRate), active);
        if (active)
            h *= allpassPairResponse(c, hz, sampleRate);
    }
    return h;
}
inline double disperserGroupDelayMs(double hz, double amount, double disperserHz, double sampleRate) {
    const double w = hba::dsp::kTwoPi * hz / sampleRate;
    const double budget = disperserBudget(amount);
    double samples = 0.0;
    for (int p = 0; p < kDisperserPairs; ++p) {
        bool active = false;
        const double c = disperserPairCoef(
            p, budget, disperserTargetCoef(disperserCornerHz(p, disperserHz, sampleRate), sampleRate), active);
        if (active) // a first-order section (-c + z^-1)/(1 - c z^-1) delays (1 - c^2)/(1 - 2c cos w + c^2)
            samples += 2.0 * (1.0 - c * c) / (1.0 - 2.0 * c * std::cos(w) + c * c);
    }
    return samples * 1000.0 / sampleRate;
}

// The click: a 5-sample (at 48 kHz) burst of 1, then noise at this gain, under an envelope with this time
// constant.
inline constexpr double kClickBurstSeconds = 5.0 / 48000.0;
inline constexpr double kClickNoiseGain = 0.90;
inline constexpr double kClickTauSeconds = 0.0022;
inline constexpr double kClickGain = 1.05;
// The wire's level: its envelope, its duck, the sympathetic buzz the head and body drive into it, and its trim.
inline constexpr double kWireGain = 1.18;
// The wire's envelope time constant never falls below this (Ghost, Rim and Roll shorten it).
inline constexpr double kWireTauFloorSeconds = 0.014;
inline double wireBuzzGain(double buzz, double headDrive) noexcept HBA_NONBLOCKING {
    return (1.0 - 0.52 * buzz) + 0.92 * buzz * headDrive;
}
inline double wireHeadDrive(double shellSum, double bodySample) noexcept HBA_NONBLOCKING {
    return std::clamp(std::abs(shellSum) * 1.15 + std::abs(bodySample) * 0.65, 0.0, 1.5);
}

// The click: a burst through a band-pass at Click Tone (Q 1.4), with some of the burst itself.
inline constexpr double kClickQ = 1.4;
inline hba::dsp::SvfCoefs clickCoefs(double toneHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::SvfCoefs::make(std::clamp(toneHz, 800.0, 12000.0), kClickQ, sampleRate);
}
// One sample of the click's filter (the engine's own step): 1.15 x the unity-peak band-pass plus 0.42 x
// the burst.
inline double clickFilterTick(hba::dsp::SvfState& bp, const hba::dsp::SvfCoefs& c, double x) noexcept HBA_NONBLOCKING {
    double v1 = 0.0, v2 = 0.0;
    bp.tick(c, x, v1, v2);
    return c.k * v1 * 1.15 + x * 0.42;
}

// The wire: noise through a band-pass at Wire Tone (Q 1.5 for Snare Wire, 0.85 otherwise) and a high-pass
// at 0.35 x Wire Tone (Butterworth, at least 280 Hz), mixed by colour.
inline double wireBandQ(WireColor color) noexcept HBA_NONBLOCKING { return color == WireColor::snareWire ? 1.5 : 0.85; }
inline double wireHighpassHz(double toneHz) noexcept HBA_NONBLOCKING { return std::max(280.0, toneHz * 0.35); }
inline hba::dsp::SvfCoefs wireBandCoefs(WireColor color, double toneHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::SvfCoefs::make(std::clamp(toneHz, 600.0, 14000.0), wireBandQ(color), sampleRate);
}
inline hba::dsp::SvfCoefs wireHighpassCoefs(double toneHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::SvfCoefs::make(wireHighpassHz(std::clamp(toneHz, 600.0, 14000.0)), 0.707, sampleRate);
}
inline double wireBandGain(WireColor color) noexcept HBA_NONBLOCKING {
    return color == WireColor::airSizzle ? 0.45 : 0.95;
}
inline double wireHighpassGain(WireColor color) noexcept HBA_NONBLOCKING {
    return color == WireColor::airSizzle ? 0.85 : 0.62;
}
// One sample of a wire channel's filters (the engine's own step; Crushed Metal holds its noise first).
inline double wireFilterTick(WireColor color, hba::dsp::SvfState& bp, hba::dsp::SvfState& hp,
                             const hba::dsp::SvfCoefs& bpc, const hba::dsp::SvfCoefs& hpc,
                             double x) noexcept HBA_NONBLOCKING {
    double v1 = 0.0, v2 = 0.0;
    bp.tick(bpc, x, v1, v2);
    const double band = bpc.k * v1;
    const double high = hp.highpass(hpc, x);
    return color == WireColor::airSizzle ? high * 0.85 + band * 0.45 : band * 0.95 + high * 0.62;
}
// Crushed Metal's sample-and-hold rate for Wire Tone: 1.4 x Wire Tone, at least 960 Hz, at most 0.48 x the
// rate. Its increment per sample of the hold's phase.
inline double crushIncrement(double toneHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(toneHz * 1.4, 960.0, 0.48 * sampleRate) / sampleRate;
}

// Keep the same noise bandwidth into the drive and the peak detector at every rate. The wire and click
// share this fourth-order Butterworth low-pass just before their alignment delay.
inline constexpr double kWireBandwidthHz = 18000.0;

struct WireLowpass {
    explicit WireLowpass(double sampleRate) noexcept HBA_NONBLOCKING
        : coefs(hba::dsp::Bw4Coefs::make(kWireBandwidthHz, sampleRate)) {}

    void reset() noexcept HBA_NONBLOCKING {
        first.reset();
        second.reset();
    }
    double process(double x) noexcept HBA_NONBLOCKING {
        return second.lowpass(coefs.second, first.lowpass(coefs.first, x));
    }

    hba::dsp::Bw4Coefs coefs;
    hba::dsp::SvfState first{}, second{};
};

inline std::complex<double> wireLowpassResponse(double hz, double sampleRate) {
    return hba::dsp::response::svfLp(hz, kWireBandwidthHz, 1.0 / hba::dsp::kButterworth4K1, sampleRate) *
           hba::dsp::response::svfLp(hz, kWireBandwidthHz, 1.0 / hba::dsp::kButterworth4K2, sampleRate);
}

// Frequency responses of the click and wire filters, via the shared TPT SVF response helpers.
inline std::complex<double> clickResponse(double hz, double toneHz, double sampleRate) {
    const double fc = std::min(std::clamp(toneHz, 800.0, 12000.0), 0.45 * sampleRate);
    return wireLowpassResponse(hz, sampleRate) * (1.15 * hba::dsp::response::svfBp(hz, fc, kClickQ, sampleRate) + 0.42);
}
inline std::complex<double> wireResponse(double hz, WireColor color, double toneHz, double sampleRate) {
    const double clampedTone = std::clamp(toneHz, 600.0, 14000.0);
    const double bpFc = std::min(clampedTone, 0.45 * sampleRate);
    const double hpFc = std::min(wireHighpassHz(clampedTone), 0.45 * sampleRate);
    return wireLowpassResponse(hz, sampleRate) *
           (wireBandGain(color) * hba::dsp::response::svfBp(hz, bpFc, wireBandQ(color), sampleRate) +
            wireHighpassGain(color) * hba::dsp::response::svfHp(hz, hpFc, 0.707, sampleRate));
}

// White noise of a fixed level per sample spreads its power to Nyquist, so it would get 3 dB quieter in the
// audible band each time the rate doubles. Scaled by this it keeps its level per hertz, as at 48 kHz.
inline double noiseRateScale(double sampleRate) noexcept HBA_NONBLOCKING { return std::sqrt(sampleRate / 48000.0); }
// That noise per sample at 48 kHz: uniform on [-1, 1), so its variance is 1/3.
inline constexpr double kNoiseVariance = 1.0 / 3.0;

// The lines' lengths, in samples at 48 kHz (8.3, 13.7, 21.1 and 31.9 ms).
inline constexpr std::array<int, 4> kRoomLines48k{397, 659, 1013, 1531};
inline constexpr std::array<int, 4> kRoomLineFloor{64, 96, 128, 160};
inline constexpr int kRoomLineSize = 8192; // > 42 ms even at 192 kHz
// Line k's length at `sampleRate`, in samples.
inline int roomLineSamples(int line, double sampleRate) noexcept HBA_NONBLOCKING {
    const auto k = static_cast<std::size_t>(std::clamp(line, 0, 3));
    return std::clamp(static_cast<int>(std::lround(static_cast<double>(kRoomLines48k[k]) * sampleRate / 48000.0)),
                      kRoomLineFloor[k], kRoomLineSize - 8);
}
inline double roomLineSeconds(int line, double sampleRate) noexcept HBA_NONBLOCKING {
    return static_cast<double>(roomLineSamples(line, sampleRate)) / sampleRate;
}
inline constexpr double kRoomHighpassHz = 220.0; // the room hears no sub
inline constexpr double kRoomDampHz = 7200.0;    // its lines lose their top
// How the room takes the hit in and gives it back (engine/include/sb/micro_room.h): each line is fed the input
// times kRoomInject, and each output channel mixes the lines' outputs by its row, times kRoomOut and the Room
// amount. So an impulse first reaches the left output through line 0 at kRoomInject * kRoomOut * amount,
// through line 2 at 0.72 of that and through line 1 at -0.35 of it (before the lines' damping), and every
// pass round the lines after that scales it by the feedback (perf::roomFeedback).
inline constexpr double kRoomInject = 0.52;
inline constexpr double kRoomOut = 0.58;
inline constexpr std::array<double, 4> kRoomMixLeft{1.0, -0.35, 0.72, 0.0};
inline constexpr std::array<double, 4> kRoomMixRight{-0.35, 1.0, 0.0, 0.72};

// Mono below 120 Hz (LR4); a 22 Hz DC blocker; the limiter's ceiling (sample peaks above it are caught by
// its 4x true-peak detector) and, with the limiter off, the soft guard's knee and bound.
inline constexpr double kMonoBelowHz = 120.0;
inline constexpr double kDcBlockHz = 22.0;
inline constexpr double kLimiterCeiling = 0.96;
inline constexpr double kGuardKnee = 0.96;
inline constexpr double kGuardBound = 1.25;
// The DC blocker's gain at `hz` (a first-order high-pass: far below the rate it is the analogue one).
inline double dcBlockGain(double hz) noexcept HBA_NONBLOCKING {
    return hz > 0.0 ? hz / std::sqrt(hz * hz + kDcBlockHz * kDcBlockHz) : 0.0;
}

} // namespace sb
