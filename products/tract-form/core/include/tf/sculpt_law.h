// SPDX-License-Identifier: AGPL-3.0-or-later
// Sculpt as one law with two readers: the engine runs it (engine/src/harmonic.h, SculptChannel, and its
// targets in engine_control.cpp) and the Sculpt page draws it (ui/src/graph_curves.cpp);
// tests/engine/PictureTruthTests.cpp holds the two together.
//
// A pitch-tracked bank after Reach and Weight, at the oversampled rate fo. Band i sits at first x spread^i
// harmonics of f0 (first is Sculpt), `count` bands, every one with k = 1 / sculptQ(res) (tf/feel.h), each a
// TPT filter (bilinear at fo, its centre pre-warped):
//   Bell    per band H = 1 + (G - 1) k s / (s^2 + k s + 1), G = 10^(sculptGainDb(depth) / 20); the bands
//           multiply, each sounding only while its centre is below 0.45 fo.
//   Phaser  `count` all-passes (s^2 - k s + 1) / (s^2 + k s + 1) at the band centres (held at 0.45 fo), their
//           output S fed back one sample late through tanh with fb = 0.80 res sign(depth). Small-signal
//           S = AP X / (1 - fb AP z^-1); out = (1 - w/2) x + (w/2) sign(depth) S, w = |depth|.
//   Comb    a delay of D = fo / combHz samples, linearly interpolated (z^-floor(D) ((1 - frac) + frac z^-1)),
//           combHz = clamp(first x f0, 25 Hz, 0.40 fo), in a loop with a one-pole low-pass LP(z) (tau
//           0.18 ms) through tanh, fb = sign(depth) (0.20 + 0.68 res) w. Small-signal
//           L = X / (1 - fb LP(z) z^-D); out = ((1 - w/2) x + (w/2) L) / (1 + 0.45 w res).
// Phaser and Comb move the two channels apart by 2^(+-0.035 Width): on channel A the even bands and the
// comb's pitch up, the odd bands down; channel B the other way. Bell keeps both on the harmonics.
#pragma once

#include "tf/feel.h"
#include "tf/filter_law.h"
#include "tf/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace tf {

inline constexpr int kSculptMaxBands = 6;
// Phaser and Comb: each channel's centres move this many octaves per unit of Width.
inline constexpr double kSculptStereoOctaves = 0.035;
inline constexpr double kPhaserFeedback = 0.80;
inline constexpr double kCombFeedbackFloor = 0.20;
inline constexpr double kCombFeedbackRes = 0.68;
// The comb's loop: tanh(kCombLoopDrive u) / kCombLoopDrive, unit slope at rest.
inline constexpr double kCombLoopDrive = 0.65;
// The comb's level: 1 / (1 + kCombLevelRes x wet x res).
inline constexpr double kCombLevelRes = 0.45;
// The comb loop's one-pole low-pass time constant (about 884 Hz).
inline constexpr double kCombDampSeconds = 0.00018;
inline constexpr double kCombMinHz = 25.0;
inline constexpr double kCombMaxRatio = 0.40;

// The two channels' spread for a mode at Width (1 for Bell).
inline double sculptStereoRatio(SculptMode mode, double width) noexcept HBA_NONBLOCKING {
    return mode == SculptMode::bell ? 1.0 : std::exp2(kSculptStereoOctaves * width);
}
// Band i's centre on channel A (or B) for its place on the harmonics, `bandHz`.
inline double sculptBandHz(double bandHz, int band, double stereoRatio, bool channelB) noexcept HBA_NONBLOCKING {
    const double sgn = (band & 1) == 0 ? 1.0 : -1.0;
    return channelB ? bandHz * (sgn > 0.0 ? 1.0 / stereoRatio : stereoRatio)
                    : bandHz * (sgn > 0.0 ? stereoRatio : 1.0 / stereoRatio);
}
// Whether Bell's band i sounds: one of the `count` and below 0.45 fo.
inline bool sculptBandOn(int band, int count, double bandHz, double osRate) noexcept HBA_NONBLOCKING {
    return band < count && bandHz < kMaxFilterRatio * osRate;
}
// A band's pre-warped centre, held at 0.45 fo.
inline double sculptBandG(double hz, double osRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::SvfCoefs::prewarp(std::min(hz, kMaxFilterRatio * osRate), osRate);
}
// Every band's damping, 1 / Q.
inline double sculptDamping(double res) noexcept HBA_NONBLOCKING {
    return 1.0 / feel::sculptQ(static_cast<float>(res));
}
// Disperse mode: 2nd-order allpass cascade (two stages per band, 2..12 total) with unity magnitude.
// Positive depth spreads bands by `spread`; negative depth piles them tightly around `first` for a laser chirp.
inline double disperseFade(double depth) noexcept HBA_NONBLOCKING {
    return std::clamp(std::abs(depth) / 0.05, 0.0, 1.0);
}
inline double disperseDamping(double res, double depth) noexcept HBA_NONBLOCKING {
    const double focus = std::clamp(0.15 + 0.85 * std::clamp(res, 0.0, 1.0) * std::abs(depth), 0.0, 1.0);
    return sculptDamping(focus);
}
inline double sculptBandHarmonic(SculptMode mode, double first, double spread, double depth,
                                 int band) noexcept HBA_NONBLOCKING {
    if (mode == SculptMode::disperse && depth < 0.0)
        return first * (1.0 + 0.06 * static_cast<double>(band));
    double h = first;
    for (int i = 0; i < band; ++i)
        h *= spread;
    return h;
}
// Bell's band gain in dB for Depth.
inline double sculptBellDb(double depth) noexcept HBA_NONBLOCKING {
    return feel::sculptGainDb(static_cast<float>(depth));
}
// Bell's band mix m = (G - 1) k for a gain in dB (exactly 0 at 0 dB: the band switches off).
inline double sculptBellMix(double db, double k) noexcept HBA_NONBLOCKING {
    return db == 0.0 ? 0.0 : (hba::dsp::dbToGain(db) - 1.0) * k;
}
// The comb's pitch in Hz for its place on the harmonics (first x f0, times the channel's ratio).
inline double combPitchHz(double hz, double osRate) noexcept HBA_NONBLOCKING {
    return std::clamp(hz, kCombMinHz, kCombMaxRatio * osRate);
}
// The comb loop's one-pole coefficient at the oversampled rate: y += c (x - y).
inline double combDampCoef(double osRate) noexcept HBA_NONBLOCKING {
    return hba::dsp::onePoleCoef(kCombDampSeconds, 1.0 / std::max(osRate, 1000.0));
}
inline double phaserFeedback(double res, double depth) noexcept HBA_NONBLOCKING {
    return kPhaserFeedback * std::clamp(res, 0.0, 1.0) * (depth >= 0.0 ? 1.0 : -1.0);
}
inline double combFeedback(double res, double depth) noexcept HBA_NONBLOCKING {
    const double wet = std::abs(depth);
    const double polarity = depth >= 0.0 ? 1.0 : -1.0;
    return polarity * (kCombFeedbackFloor + kCombFeedbackRes * std::clamp(res, 0.0, 1.0)) * wet;
}
inline double combLevel(double res, double depth) noexcept HBA_NONBLOCKING {
    return 1.0 / (1.0 + kCombLevelRes * std::abs(depth) * std::clamp(res, 0.0, 1.0));
}

// Channel A of the bank as the engine sets it up at a control point, and what it does at a frequency.
struct SculptLaw {
    SculptMode mode = SculptMode::bell;
    int count = 1;
    double depth = 0.0, res = 0.0, osRate = 192000.0;
    double k = 1.0, bellMix = 0.0;
    std::array<double, kSculptMaxBands> g{};  // pre-warped centres
    std::array<double, kSculptMaxBands> hz{}; // centres in Hz, held at 0.45 fo
    std::array<bool, kSculptMaxBands> on{};   // Bell: sounding
    double combDelay = 2.0, combFb = 0.0, combLevelGain = 1.0, combCoef = 1.0, phaserFb = 0.0;

    // The response (gain and phase) at `hz`, small-signal.
    std::complex<double> responseAt(double f) const noexcept {
        using C = std::complex<double>;
        const C one{1.0, 0.0};
        if (mode != SculptMode::bell && std::abs(depth) <= 1.0e-5)
            return one;
        const double t = std::tan(hba::dsp::kPi * std::min(f, 0.4999 * osRate) / osRate);
        const double omega = hba::dsp::kTwoPi * f / osRate;
        const double wet = std::abs(depth);
        switch (mode) {
        case SculptMode::bell: {
            C h = one;
            for (int i = 0; i < kSculptMaxBands; ++i) {
                const auto b = static_cast<std::size_t>(i);
                if (!on[b] || bellMix == 0.0)
                    continue;
                const C s{0.0, t / g[b]};
                h *= one + bellMix * s / (s * s + k * s + one);
            }
            return h;
        }
        case SculptMode::phaser: {
            C ap = one;
            for (int i = 0; i < count; ++i) {
                const C s{0.0, t / g[static_cast<std::size_t>(i)]};
                ap *= (s * s - k * s + one) / (s * s + k * s + one);
            }
            const C late = std::polar(1.0, -omega);
            const C loop = ap / (one - phaserFb * ap * late);
            return (1.0 - 0.5 * wet) + 0.5 * wet * (depth >= 0.0 ? 1.0 : -1.0) * loop;
        }
        case SculptMode::comb: {
            const double delay = std::max(combDelay, 2.0);
            const double whole = std::floor(delay), frac = delay - whole;
            const C z1 = std::polar(1.0, -omega);
            const C tap = std::polar(1.0, -omega * whole) * ((1.0 - frac) + frac * z1);
            const C lp = combCoef / (one - (1.0 - combCoef) * z1);
            const C loop = one / (one - combFb * lp * tap);
            return ((1.0 - 0.5 * wet) + 0.5 * wet * loop) * combLevelGain;
        }
        case SculptMode::disperse: {
            C ap = one;
            for (int i = 0; i < count; ++i) {
                const C s{0.0, t / g[static_cast<std::size_t>(i)]};
                const C stage = (s * s - k * s + one) / (s * s + k * s + one);
                ap *= stage * stage;
            }
            const double fade = disperseFade(depth);
            return (1.0 - fade) + fade * ap;
        }
        }
        return one;
    }
    double responseDbAt(double f) const noexcept {
        return 20.0 * std::log10(std::max(std::abs(responseAt(f)), 1.0e-12));
    }
    // Exact closed-form analytic group delay (ms) for Disperse mode: each band cascades two 2nd-order
    // TPT allpass sections H(jW) = (1 - W^2 - j k W) / (1 - W^2 + j k W), W = tan(pi f / fs) / g.
    // tau_stage(f) = k (1 + W^2) (1 + g^2 W^2) / (fs * g * ((1 - W^2)^2 + (k W)^2)).
    double groupDelayMsAt(double f) const noexcept {
        if (mode != SculptMode::disperse || std::abs(depth) <= 1.0e-5)
            return 0.0;
        const double fade = disperseFade(depth);
        const double clampedF = std::clamp(f, 1.0, 0.495 * osRate);
        const double t = std::tan(hba::dsp::kPi * clampedF / osRate);
        const double sec2 = 1.0 + t * t;
        double seconds = 0.0;
        for (int i = 0; i < count; ++i) {
            const double gi = std::max(g[static_cast<std::size_t>(i)], 1.0e-7);
            const double w = t / gi;
            const double w2 = w * w;
            const double num = k * (1.0 + w2) * sec2;
            const double den = osRate * gi * ((1.0 - w2) * (1.0 - w2) + (k * w) * (k * w));
            if (den > 1.0e-18)
                seconds += 2.0 * (num / den); // two cascaded 2nd-order stages per band
        }
        return fade * seconds * 1000.0;
    }
};

// Channel A's bank for Sculpt mode, Sculpt (`first`, harmonics), bands, spread, depth, resonance and
// Width, as played, for a note at f0 with the engine at `osRate`.
inline SculptLaw sculptLaw(SculptMode mode, double first, int count, double spread, double depth, double res,
                           double width, double f0, double osRate) noexcept {
    SculptLaw law;
    law.mode = mode;
    law.count = std::clamp(count, 1, kSculptMaxBands);
    law.depth = std::clamp(depth, -1.0, 1.0);
    law.res = res;
    law.osRate = osRate;
    law.k = mode == SculptMode::disperse ? disperseDamping(res, law.depth) : sculptDamping(res);
    law.bellMix = sculptBellMix(sculptBellDb(depth), law.k);
    const double ratio = sculptStereoRatio(mode, width);
    for (int i = 0; i < kSculptMaxBands; ++i) {
        const auto b = static_cast<std::size_t>(i);
        const double harmonic = sculptBandHarmonic(mode, first, spread, law.depth, i);
        const double bandHz = harmonic * f0;
        const double centre = sculptBandHz(bandHz, i, ratio, false);
        law.on[b] = sculptBandOn(i, law.count, bandHz, osRate);
        law.hz[b] = std::min(centre, kMaxFilterRatio * osRate);
        law.g[b] = sculptBandG(centre, osRate);
    }
    law.combDelay = osRate / combPitchHz(first * f0 * ratio, osRate);
    law.combFb = combFeedback(res, law.depth);
    law.combLevelGain = combLevel(res, law.depth);
    law.combCoef = combDampCoef(osRate);
    law.phaserFb = phaserFeedback(res, law.depth);
    return law;
}

} // namespace tf
