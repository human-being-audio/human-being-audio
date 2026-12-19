// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Single source of truth for Remanence's tape head physics, 4-head tap patterns,
// equal-power mix law, and analytical tone/B-H curves shared by the engine, GPU UI, and truth tests.
#pragma once

#include "rm/params.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/scattering.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>
#include <hba/dsp/wdf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <utility>

namespace rm {

inline constexpr double kMaxDelayMs = 4200.0;
inline constexpr double kHeadMinMs = 10.0;
inline constexpr double kHeadMaxMs = kMaxDelayMs - 60.0;
// A reverse head reads up to twice its time back, so its window stays inside the ring.
inline constexpr double kReverseMaxWindowMs = 0.5 * (kMaxDelayMs - 100.0);

inline constexpr hba::dsp::wdf::TapeFormulation wdfFormulation(TapeFormulation f) noexcept HBA_NONBLOCKING {
    return static_cast<hba::dsp::wdf::TapeFormulation>(static_cast<int>(f));
}

// Physical head-bump peak frequency (Hz) and gap-loss baseline cutoff (Hz) by tape transport speed.
inline constexpr double headBumpHz(TapeSpeed speed) noexcept HBA_NONBLOCKING {
    switch (speed) {
    case TapeSpeed::ips375:
        return 55.0;
    case TapeSpeed::ips75:
        return 76.0;
    case TapeSpeed::ips15:
        return 108.0;
    case TapeSpeed::ips30:
        return 148.0;
    }
    return 108.0;
}

inline constexpr double gapLossMinHz(TapeSpeed speed) noexcept HBA_NONBLOCKING {
    switch (speed) {
    case TapeSpeed::ips375:
        return 1800.0;
    case TapeSpeed::ips75:
        return 3200.0;
    case TapeSpeed::ips15:
        return 5200.0;
    case TapeSpeed::ips30:
        return 7600.0;
    }
    return 5200.0;
}

// Effective gap-loss lowpass cutoff (Hz) from speed, gapLoss [0..1], and wear [0..1].
inline double effectiveGapCutoffHz(TapeSpeed speed, double gapLoss01, double wear01) noexcept HBA_NONBLOCKING {
    const double g = std::clamp(std::isfinite(gapLoss01) ? gapLoss01 : 0.0, 0.0, 1.0);
    const double w = std::clamp(std::isfinite(wear01) ? wear01 : 0.0, 0.0, 1.0);
    const double eff = std::clamp(g + 0.35 * w, 0.0, 1.0);
    const double lo = gapLossMinHz(speed);
    const double hi = 19500.0;
    return hi * std::pow(lo / hi, eff);
}

// Head-bump peaking bell gain (dB) from headBump [0..1].
inline double headBumpGainDb(double headBump01) noexcept HBA_NONBLOCKING {
    const double b = std::clamp(std::isfinite(headBump01) ? headBump01 : 0.0, 0.0, 1.0);
    return 7.5 * b;
}

// 4-head tap spacing ratios relative to base head1Time for each musical HeadPattern.
inline constexpr std::array<std::array<double, kHeadCount>, 6> kHeadPatternRatios{{
    {1.000, 2.000, 3.000, 4.000},             // 1/4 (even quarter cascade)
    {0.750, 1.500, 2.250, 3.000},             // Dotted
    {2.0 / 3.0, 4.0 / 3.0, 2.000, 8.0 / 3.0}, // Triplet (exact 2:3 ratio)
    {0.382, 0.618, 1.000, 1.618},             // Golden (phi spacing — zero comb clustering)
    {0.250, 0.500, 1.000, 1.500},             // Cascade (doubling dub throw)
    {0.500, 0.875, 1.250, 1.750},             // Wide rhythmic polyrhythm
}};

// Each pattern's heads as whole multiples of one step, which makes the loop's response repeat in frequency; Golden's
// spacing never repeats, so its heads line up at some frequency whatever their signs (all zero).
inline constexpr std::array<std::array<int, kHeadCount>, 6> kHeadPatternSteps{{
    {1, 2, 3, 4},
    {1, 2, 3, 4},
    {1, 2, 3, 4},
    {0, 0, 0, 0},
    {1, 2, 4, 6},
    {4, 7, 10, 14},
}};

// Stereo pan offsets [-1..+1] for the 4 playback heads (scaled by `width`).
inline constexpr std::array<double, kHeadCount> kHeadBasePans{-0.75, 0.65, -0.45, 0.85};

inline const std::array<double, kHeadCount>& headRatios(HeadPattern pat) noexcept HBA_NONBLOCKING {
    const auto idx = static_cast<std::size_t>(std::clamp(static_cast<int>(pat), 0, 5));
    return kHeadPatternRatios[idx];
}

// Effective base tap time (ms), honoring Tempo Sync (`headSync`/`headBeats`) and clamping to [20, 2000] ms.
inline double effectiveBaseTapMs(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
    if (!p.flag(ParamId::headSync))
        return std::clamp(static_cast<double>(p[ParamId::head1Time]), 20.0, 2000.0);
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 20.0, 400.0) : 120.0;
    const auto idx = static_cast<std::size_t>(p.choice(ParamId::headBeats));
    const double ms = choices::headBeatQuarters[idx] * (60000.0 / safeBpm);
    return std::clamp(ms, 20.0, 2000.0);
}

// The tape's speed against the speed it was recorded at: 2^(varispeed / 12). Faster tape shortens every echo.
inline double tapeSpeedRatio(const Params& p) noexcept HBA_NONBLOCKING {
    const double st = static_cast<double>(p[ParamId::varispeed]);
    return std::exp2(std::clamp(std::isfinite(st) ? st : 0.0, -12.0, 12.0) / 12.0);
}

// Exact 4 head delay times (ms) at the tape's speed, clamped cleanly inside the ring buffer.
inline std::array<double, kHeadCount> headDelayTimesMs(const Params& p, double bpm) noexcept HBA_NONBLOCKING {
    const double baseMs = effectiveBaseTapMs(p, bpm) / tapeSpeedRatio(p);
    const auto& ratios = headRatios(static_cast<HeadPattern>(p.choice(ParamId::headPattern)));
    std::array<double, kHeadCount> out{};
    for (std::size_t i = 0; i < kHeadCount; ++i)
        out[i] = std::clamp(baseMs * ratios[i], kHeadMinMs, kHeadMaxMs);
    return out;
}

// Seconds for a repeat every loopMs at loop gain `feedback` to fall 60 dB; infinite at and above unity.
inline double echoT60Seconds(double loopMs, double feedback) noexcept HBA_NONBLOCKING {
    const double fb = std::isfinite(feedback) ? feedback : 0.0;
    if (fb >= 1.0)
        return std::numeric_limits<double>::infinity();
    if (fb <= 1.0e-6)
        return std::max(loopMs, 0.0) * 0.001;
    return std::max(loopMs, 0.0) * 0.001 * 3.0 / -std::log10(fb);
}

// The feedback at which a repeat every loopMs rings for t60 seconds: the inverse of echoT60Seconds.
inline double feedbackForT60(double loopMs, double t60Seconds) noexcept HBA_NONBLOCKING {
    if (!(t60Seconds > 0.0))
        return 0.0;
    return std::pow(10.0, -3.0 * std::max(loopMs, 0.0) * 0.001 / t60Seconds);
}

// The dub loop's strongest mode: the stereo mode (centred or side-only) and frequency at which the heads' repeats
// add most in what the loop writes back. `gain` is that sum at feedback 1, and the engine divides the loop by it,
// so the strongest mode returns at exactly Feedback in every routing, times the dub filter's peak (dubPeakGain).
// `taps` are each head's part of that mode, summing to 1: the ring times drawn are computed from them.
struct LoopMode {
    std::array<double, kHeadCount> taps{1.0, 0.0, 0.0, 0.0};
    double gain = 1.0;
};

// Kronecker's stereo projection, as the engine mixes it: what head i adds for a centred sound and for a side one.
inline std::array<std::array<double, kHeadCount>, 2> kroneckerTaps(double crossFeed) noexcept HBA_NONBLOCKING {
    const auto scatter = hba::dsp::KroneckerScattering4::make(crossFeed);
    std::array<std::array<double, kHeadCount>, 2> taps{};
    for (std::size_t i = 0; i < kHeadCount; ++i) {
        std::array<double, 4> e{};
        e[i] = 1.0;
        scatter.apply(e);
        taps[0][i] = 0.5 * (e[0] + e[2] + e[1] - e[3]);
        taps[1][i] = 0.5 * (e[0] + e[2] - e[1] + e[3]);
    }
    return taps;
}

// The Kronecker loop's strongest mode whatever the head times: every head adding in phase, which some frequency
// comes close to whenever the heads' spacing never repeats (Golden's, or heads pressed against the tape's ends).
inline LoopMode kroneckerBoundMode(double crossFeed) noexcept HBA_NONBLOCKING {
    LoopMode best{{}, 0.0};
    for (const auto& t : kroneckerTaps(std::isfinite(crossFeed) ? std::clamp(crossFeed, 0.0, 1.0) : 0.35)) {
        double sum = 0.0;
        for (double v : t)
            sum += std::abs(v);
        if (sum > best.gain) {
            best.gain = sum;
            for (std::size_t i = 0; i < kHeadCount; ++i)
                best.taps[i] = std::abs(t[i]) / sum;
        }
    }
    return best.gain > 0.0 ? best : LoopMode{};
}

inline LoopMode loopMode(DubRouting routing, double crossFeed, HeadPattern pattern) noexcept HBA_NONBLOCKING {
    switch (routing) {
    case DubRouting::single:
    case DubRouting::pingPong:
        return {};
    case DubRouting::multiTap:
        return {{0.45, 0.30, 0.15, 0.10}, 1.0};
    case DubRouting::kronecker:
        break;
    }
    const auto& steps = kHeadPatternSteps[static_cast<std::size_t>(std::clamp(static_cast<int>(pattern), 0, 5))];
    if (steps[0] == 0)
        return kroneckerBoundMode(crossFeed);
    LoopMode best{{}, 0.0};
    for (const auto& t : kroneckerTaps(std::isfinite(crossFeed) ? std::clamp(crossFeed, 0.0, 1.0) : 0.35)) {
        // One period of the response, each head's phase turned by its own step (rotated, not recomputed).
        constexpr int kScan = 4096;
        const double dphi = hba::dsp::kTwoPi / kScan;
        std::array<double, kHeadCount> re{}, im{}, rotRe{}, rotIm{};
        for (std::size_t i = 0; i < kHeadCount; ++i) {
            re[i] = 1.0;
            rotRe[i] = std::cos(dphi * steps[i]);
            rotIm[i] = -std::sin(dphi * steps[i]);
        }
        for (int k = 0; k < kScan; ++k) {
            double sRe = 0.0, sIm = 0.0;
            for (std::size_t i = 0; i < kHeadCount; ++i) {
                sRe += t[i] * re[i];
                sIm += t[i] * im[i];
            }
            const double mag = std::hypot(sRe, sIm);
            if (mag > best.gain) {
                best.gain = mag;
                // Each head's part along the mode's own phase.
                for (std::size_t i = 0; i < kHeadCount; ++i)
                    best.taps[i] = t[i] * (re[i] * sRe + im[i] * sIm) / (mag * mag);
            }
            for (std::size_t i = 0; i < kHeadCount; ++i) {
                const double r = re[i] * rotRe[i] - im[i] * rotIm[i];
                im[i] = re[i] * rotIm[i] + im[i] * rotRe[i];
                re[i] = r;
            }
        }
    }
    if (!(best.gain > 0.0))
        return {};
    return best;
}

// Whether the heads still sit at their pattern's spacing. Clamped against the tape's ends they do not, and loopMode's
// scan no longer describes the loop.
inline bool headsKeepPattern(const std::array<double, kHeadCount>& headMs,
                             HeadPattern pattern) noexcept HBA_NONBLOCKING {
    const auto& r = headRatios(pattern);
    for (std::size_t i = 1; i < kHeadCount; ++i)
        if (!(std::abs(headMs[i] * r[0] - headMs[0] * r[i]) <= 1.0e-3 * headMs[0] * r[i]))
            return false;
    return true;
}

// Whether the loop is held by kroneckerBoundMode rather than its pattern's scan: Kronecker heads off their spacing.
// The engine normalises by the same choice, the scan read from KroneckerGains.
inline bool loopPressed(DubRouting routing, HeadPattern pattern,
                        const std::array<double, kHeadCount>& headMs) noexcept HBA_NONBLOCKING {
    return routing == DubRouting::kronecker && !headsKeepPattern(headMs, pattern);
}

// The loop's strongest mode with the heads where they are.
inline LoopMode loopModeAt(DubRouting routing, double crossFeed, HeadPattern pattern,
                           const std::array<double, kHeadCount>& headMs) noexcept HBA_NONBLOCKING {
    return loopPressed(routing, pattern, headMs) ? kroneckerBoundMode(crossFeed)
                                                 : loopMode(routing, crossFeed, pattern);
}

// loopMode's Kronecker gain over Cross-Feed for every Pattern, worked out once: its scan is too much for the audio
// thread, where a modulated Cross-Feed would want it every block. Between its points it reads a straight line, never
// more than 0.01% under the scan, and over it by up to 0.2% only where the strongest mode turns from mid to side
// (the core tests): over is a loop a little quieter, never one that blooms.
class KroneckerGains {
  public:
    static constexpr int kPoints = 129;

    KroneckerGains() {
        for (std::size_t p = 0; p < gains_.size(); ++p) {
            std::size_t same = p;
            for (std::size_t q = 0; q < p && same == p; ++q)
                if (kHeadPatternSteps[q] == kHeadPatternSteps[p])
                    same = q;
            for (int k = 0; k < kPoints; ++k)
                gains_[p][static_cast<std::size_t>(k)] =
                    same != p ? gains_[same][static_cast<std::size_t>(k)]
                              : loopMode(DubRouting::kronecker, static_cast<double>(k) / (kPoints - 1),
                                         static_cast<HeadPattern>(p))
                                    .gain;
        }
    }

    double at(double crossFeed, HeadPattern pattern) const noexcept HBA_NONBLOCKING {
        const double cf = std::isfinite(crossFeed) ? std::clamp(crossFeed, 0.0, 1.0) : 0.35;
        const double x = cf * (kPoints - 1);
        const auto i = static_cast<std::size_t>(std::min(x, kPoints - 2.0));
        const auto& row = gains_[static_cast<std::size_t>(std::clamp(static_cast<int>(pattern), 0, 5))];
        return row[i] + (x - static_cast<double>(i)) * (row[i + 1] - row[i]);
    }

  private:
    std::array<std::array<double, kPoints>, 6> gains_{};
};

// The one table, built the first time it is asked for: when an engine is made, off the audio thread.
inline const KroneckerGains& kroneckerGains() {
    static const KroneckerGains table;
    return table;
}

// The feedback at which a loop with these taps at these head times rings for t60 seconds: its slowest mode, the
// real root r of feedback * sum(tap_i * r^-delay_i) = 1, falls 60 dB in t60.
inline double loopFeedbackForT60(const std::array<double, kHeadCount>& headMs,
                                 const std::array<double, kHeadCount>& taps,
                                 double t60Seconds) noexcept HBA_NONBLOCKING {
    if (!(t60Seconds > 0.0))
        return 0.0;
    double sum = 0.0;
    for (std::size_t i = 0; i < kHeadCount; ++i)
        sum += taps[i] * std::pow(10.0, 3.0 * std::max(headMs[i], 0.0) * 0.001 / t60Seconds);
    return sum > 0.0 ? 1.0 / sum : 0.0;
}

// Seconds a quiet repeat in that loop takes to fall 60 dB at `feedback`; infinite where it never falls.
inline double loopT60Seconds(const std::array<double, kHeadCount>& headMs, const std::array<double, kHeadCount>& taps,
                             double feedback) noexcept HBA_NONBLOCKING {
    const double fb = std::isfinite(feedback) ? std::max(feedback, 0.0) : 0.0;
    double reach = 0.0;
    for (double t : taps)
        reach += t;
    if (fb * reach >= 1.0)
        return std::numeric_limits<double>::infinity();
    double lo = 1.0e-4, hi = 1.0e5;
    for (int i = 0; i < 60; ++i) {
        const double mid = std::sqrt(lo * hi);
        (loopFeedbackForT60(headMs, taps, mid) < fb ? lo : hi) = mid;
    }
    return std::sqrt(lo * hi);
}

// The dub filter's Q at a Dub Resonance: Butterworth at 0, where it never lifts the loop.
inline double dubFilterQ(double resonance) noexcept HBA_NONBLOCKING {
    const double r = std::isfinite(resonance) ? std::clamp(resonance, 0.0, 0.90) : 0.0;
    return hba::dsp::kButterworthQ + 5.8 * r * r;
}

// What the dub loop's filters pass at hz, as the engine plays them: the resonant low-pass, the Loop HPF and, with
// the Sub Anchor's lock on, its LR4 high side.
inline double dubFilterMagnitude(double hz, double cutoffHz, double resonance, double hpfHz, bool subLock, double subHz,
                                 double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double cut = std::clamp(cutoffHz, 120.0, 0.45 * sr);
    const double hpf = std::clamp(hpfHz, 20.0, 1200.0);
    double mag = std::abs(hba::dsp::response::svfLp(hz, cut, dubFilterQ(resonance), sr)) *
                 std::abs(hba::dsp::response::svfHp(hz, hpf, hba::dsp::kButterworthQ, sr));
    if (subLock)
        mag *= std::abs(hba::dsp::response::lr4Hp(hz, std::clamp(subHz, 40.0, 320.0), sr));
    return mag;
}

// The dub filter's most gain at any frequency: at most 1 with Dub Resonance at 0, the resonance's peak above it.
// Feedback is the loop's gain where the filter passes at unity, so the loop's strongest mode returns at Feedback
// times this, and the loop grows wherever that passes 1: with Dub Resonance up, below 100% Feedback.
inline double dubPeakGain(double cutoffHz, double resonance, double hpfHz, bool subLock, double subHz,
                          double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const auto at = [&](double logHz) {
        return dubFilterMagnitude(std::exp(logHz), cutoffHz, resonance, hpfHz, subLock, subHz, sr);
    };
    // A grid fine enough to land beside the narrowest peak, then a golden-section search between its neighbours.
    constexpr int kGrid = 240;
    const double lo = std::log(10.0), hi = std::log(0.4999 * sr);
    const double step = (hi - lo) / kGrid;
    int best = 0;
    double most = 0.0;
    for (int i = 0; i <= kGrid; ++i) {
        const double m = at(lo + step * i);
        if (m > most) {
            most = m;
            best = i;
        }
    }
    double a = lo + step * std::max(best - 1, 0), b = lo + step * std::min(best + 1, kGrid);
    constexpr double kInvPhi = 0.6180339887498949;
    double c = b - kInvPhi * (b - a), d = a + kInvPhi * (b - a);
    double fc = at(c), fd = at(d);
    for (int i = 0; i < 48; ++i) {
        if (fc > fd) {
            b = d, d = c, fd = fc;
            c = b - kInvPhi * (b - a);
            fc = at(c);
        } else {
            a = c, c = d, fc = fd;
            d = a + kInvPhi * (b - a);
            fd = at(d);
        }
    }
    return std::max({most, fc, fd});
}

// Smear's diffuser: six Schroeder allpasses per side in the dub loop. Smear lengthens them from two samples to these
// and raises their coefficient to kSmearMaxCoef over its first quarter, so it is an allpass at every setting and
// never lifts the loop at any frequency.
inline constexpr std::array<double, 6> kSmearStageMsL{3.3, 5.9, 8.7, 12.9, 18.1, 26.3};
inline constexpr std::array<double, 6> kSmearStageMsR{3.7, 6.3, 9.4, 13.7, 19.3, 27.9};
inline constexpr double kSmearMaxCoef = 0.65;
inline double smearCoef(double amount) noexcept HBA_NONBLOCKING {
    const double a = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 0.0;
    return kSmearMaxCoef * std::min(1.0, a * 4.0);
}
// The time a smeared repeat takes to pass the diffuser, at the median of the allpasses' group delay (an allpass
// with coefficient k delays M(1 - k^2) / (1 + k^2) samples there): what lengthens each pass of the loop.
inline double smearDelayMs(double amount) noexcept HBA_NONBLOCKING {
    const double a = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 0.0;
    const double k = smearCoef(a);
    double total = 0.0;
    for (std::size_t s = 0; s < kSmearStageMsL.size(); ++s)
        total += 0.5 * (kSmearStageMsL[s] + kSmearStageMsR[s]);
    return a * total * (1.0 - k * k) / (1.0 + k * k);
}
// The slowest band's delay through the diffuser, M(1 + k) / (1 - k) a stage: the longest a repeat can take.
inline double smearSlowestDelayMs(double amount) noexcept HBA_NONBLOCKING {
    const double a = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 0.0;
    const double k = smearCoef(a);
    double total = 0.0;
    for (std::size_t s = 0; s < kSmearStageMsR.size(); ++s)
        total += kSmearStageMsR[s];
    return a * total * (1.0 + k) / (1.0 - k);
}

// Equal-power dry/wet mix law: exact 1/0 at mix=0, exact 0/1 at mix=1, zero mid-mix dip.
inline std::pair<double, double> mixGains(double mix) noexcept HBA_NONBLOCKING {
    const double m = std::isfinite(mix) ? std::clamp(mix, 0.0, 1.0) : 0.36;
    const double angle = 0.5 * hba::dsp::kPi * m;
    return {std::cos(angle), std::sin(angle)};
}

// Map normalized Drive [0..1] to WDF tape excitation drive [0.35..3.8].
inline double tapeExcitationDrive(double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(drive01) ? std::clamp(drive01, 0.0, 1.0) : 0.38;
    return 0.35 + 3.45 * d * (0.65 + 0.35 * d);
}

// The record head circuit's gain from input to field at 1 kHz, at drive 1: hba::dsp::wdf::TapeHeadWdf's R-L-C
// network times its field scale. The engine measures it when it prepares, and a test holds this to that measure.
inline constexpr double kHeadFieldPerInput = 1.484;

// The Drive at which a full-scale sine reaches field `hAmp` on the B-H picture: the inverse of its loop's reach.
inline double driveForFieldReach(double hAmp) noexcept HBA_NONBLOCKING {
    const double exc = (std::isfinite(hAmp) ? hAmp : 0.0) / kHeadFieldPerInput;
    const double a = 3.45 * 0.35, b = 3.45 * 0.65, c = 0.35 - exc;
    if (c >= 0.0)
        return 0.0;
    return std::clamp((-b + std::sqrt(b * b - 4.0 * a * c)) / (2.0 * a), 0.0, 1.0);
}

// Exact analytical magnitude (linear) of Remanence's wet tone chain (Head-Bump peak + Gap-Loss 12 dB LP + 1 kHz Tilt)
// so the Tone/Tape EQ display matches the engine within 0.05 dB across 20 Hz..20 kHz.
inline double tapeToneMagnitude(double hz, TapeSpeed speed, double headBump01, double gapLoss01, double wear01,
                                double tiltDb, double sampleRate) noexcept {
    const double sr = std::max(sampleRate, 8000.0);
    const double f = std::clamp(hz, 5.0, 0.499 * sr);
    const double bumpDb = headBumpGainDb(headBump01);
    double mag = 1.0;
    if (bumpDb > 1.0e-4) {
        const auto peak = hba::dsp::BiquadCoefs::peak(headBumpHz(speed), 1.35, bumpDb, sr);
        const double w = hba::dsp::kTwoPi * f / sr;
        const std::complex<double> zInv(std::cos(w), -std::sin(w));
        const std::complex<double> zInv2 = zInv * zInv;
        const std::complex<double> H =
            (peak.b0 + peak.b1 * zInv + peak.b2 * zInv2) / (1.0 + peak.a1 * zInv + peak.a2 * zInv2);
        mag *= std::abs(H);
    }
    const double gapHz = effectiveGapCutoffHz(speed, gapLoss01, wear01);
    mag *= std::abs(hba::dsp::response::svfLp(f, gapHz, 0.7071067811865475, sr));
    mag *= std::abs(hba::dsp::response::tiltResponse(f, std::clamp(tiltDb, -12.0, 12.0), sr));
    return mag;
}

// The share of the anhysteretic, ideally AC-biased curve in what each formulation records; the rest is the raw
// hysteresis. Worn tape is badly biased.
inline constexpr double biasShare(TapeFormulation f) noexcept HBA_NONBLOCKING {
    switch (f) {
    case TapeFormulation::ferric:
        return 0.80;
    case TapeFormulation::chrome:
        return 0.85;
    case TapeFormulation::metal:
        return 0.90;
    case TapeFormulation::worn:
        return 0.60;
    }
    return 0.80;
}

// The DC offset of the field from Tape Bias, and the field a full-scale sine reaches at full Drive and Bias: the
// B-H picture's fixed H axis, so the loop grows and leans on a grid that never moves.
inline constexpr double kBiasFieldMax = 0.45;
inline double biasField(double bias01) noexcept HBA_NONBLOCKING {
    return std::clamp(std::isfinite(bias01) ? bias01 : 0.0, -1.0, 1.0) * kBiasFieldMax;
}
inline constexpr double kBhFieldMax = kHeadFieldPerInput * 3.8 + kBiasFieldMax;
// How far a full-scale 1 kHz sine drives the field at Drive: the B-H loop's reach either side of its bias.
inline double fieldReach(double drive01) noexcept HBA_NONBLOCKING {
    return tapeExcitationDrive(drive01) * kHeadFieldPerInput;
}

// The magnetisation a full-scale sine records at Drive and Bias, as the engine's biased head forms it: the
// hysteresis of hba::dsp::wdf::JilesAthertonCore blended with its anhysteretic curve by the formulation's bias
// share. H is divided by kBhFieldMax and M by Ms, both on fixed [-1, 1] axes.
template <std::size_t N>
inline void computeBhLoop(TapeFormulation formulation, double drive01, double biasNorm, std::array<float, N>& outH,
                          std::array<float, N>& outM) noexcept {
    hba::dsp::wdf::JilesAthertonCore core;
    const auto params = hba::dsp::wdf::formulationParams(wdfFormulation(formulation));
    core.setParams(params);
    core.reset();
    const double share = biasShare(formulation);
    const double hAmp = fieldReach(drive01);
    const double dcBias = biasField(biasNorm);
    // Settle 1 full cycle first so the plotted loop is the exact closed minor/major hysteresis loop.
    for (std::size_t i = 0; i < N; ++i) {
        const double ph = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(N);
        (void)core.step(hAmp * std::sin(ph) + dcBias);
    }
    for (std::size_t i = 0; i < N; ++i) {
        const double ph = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(N);
        const double h = hAmp * std::sin(ph) + dcBias;
        const double m = core.step(h);
        const double anhysteretic =
            hba::dsp::wdf::langevin((h + params.alpha * core.magnetizationM()) / std::max(params.a, 0.04));
        outH[i] = static_cast<float>(h / kBhFieldMax);
        outM[i] = static_cast<float>((1.0 - share) * m + share * anhysteretic);
    }
}

} // namespace rm
